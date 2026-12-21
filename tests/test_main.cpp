#include "chess/eval.h"
#include "chess/position.h"
#include "chess/search.h"
#include "chess/uci.h"
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int g_testsRun = 0;
int g_suitesFailed = 0;
int g_checksFailed = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::cerr << "  FAIL [" << __FILE__ << ":" << __LINE__ << "]: " #cond "\n";            \
            ++g_checksFailed;                                                                      \
            return;                                                                                \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(actual, expected)                                                                 \
    do {                                                                                           \
        if ((actual) != (expected)) {                                                              \
            std::cerr << "  FAIL [" << __FILE__ << ":" << __LINE__ << "]: "                        \
                      << #actual " == " #expected "\n"                                             \
                      << "    actual:   " << (actual) << "\n"                                      \
                      << "    expected: " << (expected) << "\n";                                   \
            ++g_checksFailed;                                                                      \
            return;                                                                                \
        }                                                                                          \
    } while (0)

bool playMove(chess::Position &pos, const std::string &uci, bool allowImplicitQueen = false) {
    chess::Move m;
    if (!pos.parseUCIMove(uci, m, allowImplicitQueen, nullptr)) {
        return false;
    }
    pos.makeMove(m);
    return true;
}

void testTypesAndFEN() {
    chess::Position pos;
    pos.setStartPos();
    CHECK_EQ(pos.toFEN(), std::string(chess::START_FEN));
    CHECK(pos.validateConsistency());

    CHECK_EQ(chess::squareToString(chess::SQ_A1), std::string("a1"));
    CHECK_EQ(chess::squareToString(chess::SQ_H8), std::string("h8"));
    CHECK_EQ(chess::stringToSquare("E4"), chess::makeSquare(3, 4));
    CHECK_EQ(chess::stringToSquare("z9"), chess::SQ_NONE);

    const char *fens[] = {
        "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
        "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
        "rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w KQkq e6 0 2",
        "4k3/8/8/8/8/8/8/4K2R w K - 12 40"
    };
    for (size_t i = 0; i < sizeof(fens) / sizeof(fens[0]); ++i) {
        std::string err;
        CHECK(pos.loadFEN(fens[i], &err));
        CHECK_EQ(pos.toFEN(), std::string(fens[i]));
        CHECK(pos.validateConsistency());
    }

    // Reject invalid FENs cleanly without corrupting current position.
    std::string before = pos.toFEN();
    std::string err;
    CHECK(!pos.loadFEN("8/8/8/8/8/8/8/8 w - - 0 1", &err)); // missing kings
    CHECK_EQ(pos.toFEN(), before);
    CHECK(!pos.loadFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBN w KQkq - 0 1", &err)); // short rank
    CHECK(!pos.loadFEN("4k3/8/8/8/8/8/8/4K2R x - - 0 1", &err)); // bad side
    CHECK(!pos.loadFEN("4k3/8/8/8/8/8/8/4K2R w KQKx - 0 1", &err)); // bad castling
    CHECK(!pos.loadFEN("4k3/8/8/8/8/8/8/4K3 w - e3 0 1", &err)); // wrong EP rank for white
    CHECK(!pos.loadFEN("4k3/8/8/8/8/8/4R3/4K3 w - - 0 1", &err)); // black king already in check
}

void testCastlingRules() {
    chess::Position pos;
    std::string err;

    // Both white & black kingside and queenside legal.
    CHECK(pos.loadFEN("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", &err));
    chess::Move m;
    CHECK(pos.parseUCIMove("e1g1", m));
    CHECK(pos.parseUCIMove("e1c1", m));

    // Cannot castle through attacked square (f1 attacked by rook on f8).
    CHECK(pos.loadFEN("1k3r2/8/8/8/8/8/8/R3K2R w KQ - 0 1", &err));
    CHECK(!pos.parseUCIMove("e1g1", m));
    CHECK(pos.parseUCIMove("e1c1", m));

    // Cannot castle while in check (e8 rook attacks e1).
    CHECK(pos.loadFEN("1k2r3/8/8/8/8/8/8/R3K2R w KQ - 0 1", &err));
    CHECK(!pos.parseUCIMove("e1g1", m));
    CHECK(!pos.parseUCIMove("e1c1", m));

    // Capturing an unmoved rook revokes that side's castling right.
    CHECK(pos.loadFEN("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1", &err));
    CHECK(playMove(pos, "h1h8"));
    CHECK((pos.castlingRights() & chess::CR_WK) == 0);
    CHECK((pos.castlingRights() & chess::CR_BK) == 0);
    CHECK((pos.castlingRights() & chess::CR_WQ) != 0);
    CHECK((pos.castlingRights() & chess::CR_BQ) != 0);
    CHECK(pos.validateConsistency());
    CHECK(pos.unmakeMove());
    CHECK_EQ(pos.castlingRights(), chess::CR_ALL);
    CHECK(pos.validateConsistency());

    // Queenside castling allowed even when b1 is attacked.
    CHECK(pos.loadFEN("1r2k3/8/8/8/8/8/8/R3K3 w Q - 0 1", &err));
    CHECK(pos.parseUCIMove("e1c1", m));
}

void testEnPassantAndPins() {
    chess::Position pos;
    pos.setStartPos();

    CHECK(playMove(pos, "e2e4"));
    CHECK(playMove(pos, "a7a6"));
    CHECK(playMove(pos, "e4e5"));
    CHECK(playMove(pos, "d7d5"));
    CHECK_EQ(pos.epSquare(), chess::stringToSquare("d6"));

    chess::Move m;
    CHECK(pos.parseUCIMove("e5d6", m));
    CHECK(m.isEnPassant());
    pos.makeMove(m);
    CHECK_EQ(pos.pieceOn(chess::stringToSquare("d5")), chess::EMPTY);
    CHECK_EQ(pos.pieceOn(chess::stringToSquare("d6")), chess::W_PAWN);
    CHECK(pos.validateConsistency());
    CHECK(pos.unmakeMove());
    CHECK_EQ(pos.pieceOn(chess::stringToSquare("d5")), chess::B_PAWN);
    CHECK(pos.validateConsistency());

    // En passant expires after one ply.
    CHECK(playMove(pos, "g1f3"));
    CHECK(playMove(pos, "h7h6"));
    CHECK(!pos.parseUCIMove("e5d6", m));

    // Horizontal en passant pin: capturing e5xd6 removes BOTH pawns on rank 5, exposing king to rook!
    CHECK(pos.loadFEN("8/8/8/K2pP2r/8/8/8/4k3 w - d6 0 1"));
    CHECK(!pos.parseUCIMove("e5d6", m, false, nullptr));
    CHECK(pos.parseUCIMove("e5e6", m, false, nullptr));
}

void testPromotionAndInputEdgeCases() {
    chess::Position pos;
    CHECK(pos.loadFEN("4k2n/6P1/8/8/8/8/8/4K3 w - - 0 1"));

    chess::Move m;
    // Strict UCI requires suffix; interactive CLI can allow implicit queen.
    CHECK(!pos.parseUCIMove("g7g8", m, false));
    CHECK(pos.parseUCIMove("g7g8", m, true));
    CHECK_EQ(m.promotionType(), chess::QUEEN);

    // Case-insensitive & capture promotion.
    CHECK(pos.parseUCIMove("G7H8N", m, false));
    CHECK(m.isCapture());
    CHECK_EQ(m.promotionType(), chess::KNIGHT);
    pos.makeMove(m);
    CHECK_EQ(pos.pieceOn(chess::stringToSquare("h8")), chess::W_KNIGHT);
    CHECK(pos.validateConsistency());
    CHECK(pos.unmakeMove());
    CHECK_EQ(pos.pieceOn(chess::stringToSquare("h8")), chess::B_KNIGHT);
    CHECK_EQ(pos.pieceOn(chess::stringToSquare("g7")), chess::W_PAWN);

    // Promotion suffix rejected on non-promotion move.
    CHECK(pos.loadFEN(chess::START_FEN));
    std::string err;
    CHECK(!pos.parseUCIMove("e2e4q", m, true, &err));
    CHECK(!pos.parseUCIMove("e2e2", m, true, &err));
    CHECK(err.find("same") != std::string::npos);
}

void testEndgameAndDraws() {
    // Fool's Mate
    chess::Position pos;
    pos.setStartPos();
    CHECK(playMove(pos, "f2f3"));
    CHECK(playMove(pos, "e7e5"));
    CHECK(playMove(pos, "g2g4"));
    chess::Move mate;
    CHECK(pos.parseUCIMove("d8h4", mate));
    CHECK_EQ(pos.toSAN(mate), std::string("Qh4#"));
    pos.makeMove(mate);
    CHECK(pos.gameStatus() == chess::GameStatus::Checkmate);

    // Stalemate
    CHECK(pos.loadFEN("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"));
    CHECK(pos.gameStatus() == chess::GameStatus::Stalemate);

    // 50-move draw
    CHECK(pos.loadFEN("4k3/8/8/8/8/8/8/4K2R w - - 100 60"));
    CHECK(pos.gameStatus() == chess::GameStatus::DrawFiftyMove);

    // Checkmate overrides 50-move draw.
    CHECK(pos.loadFEN("7k/6Q1/6K1/8/8/8/8/8 b - - 100 60"));
    CHECK(pos.gameStatus() == chess::GameStatus::Checkmate);

    // Insufficient material cases
    CHECK(pos.loadFEN("4k3/8/8/8/8/8/8/4K3 w - - 0 1"));
    CHECK(pos.gameStatus() == chess::GameStatus::DrawInsufficientMaterial);
    CHECK(pos.loadFEN("4k3/8/8/8/8/8/8/4KB2 w - - 0 1"));
    CHECK(pos.gameStatus() == chess::GameStatus::DrawInsufficientMaterial);
    CHECK(pos.loadFEN("4k3/8/8/8/8/8/8/4KN2 w - - 0 1"));
    CHECK(pos.gameStatus() == chess::GameStatus::DrawInsufficientMaterial);
    // Same-colored bishops (c1 dark, f4 dark: (0+2)&1=0, (3+5)&1=0)
    CHECK(pos.loadFEN("4k3/8/8/8/5b2/8/8/2B1K3 w - - 0 1"));
    CHECK(pos.gameStatus() == chess::GameStatus::DrawInsufficientMaterial);
    // Opposite-colored bishops (c1 dark, e4 light: (0+2)&1=0, (3+4)&1=1)
    CHECK(pos.loadFEN("4k3/8/8/8/4b3/8/8/2B1K3 w - - 0 1"));
    CHECK(pos.gameStatus() == chess::GameStatus::Ongoing);

    // Threefold repetition
    pos.setStartPos();
    CHECK(playMove(pos, "g1f3"));
    CHECK(playMove(pos, "g8f6"));
    CHECK(playMove(pos, "f3g1"));
    CHECK(playMove(pos, "f6g8")); // 2nd occurrence
    CHECK(pos.gameStatus() == chess::GameStatus::Ongoing);
    CHECK(playMove(pos, "g1f3"));
    CHECK(playMove(pos, "g8f6"));
    CHECK(playMove(pos, "f3g1"));
    CHECK(playMove(pos, "f6g8")); // 3rd occurrence
    CHECK(pos.gameStatus() == chess::GameStatus::DrawThreefoldRepetition);
}

void testConsistencyAndZobristRoundTrip() {
    chess::Position pos;
    CHECK(pos.loadFEN("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"));
    uint64_t rootHash = pos.hash();
    std::string rootFEN = pos.toFEN();

    chess::MoveList legal;
    pos.generateLegalMoves(legal);
    for (int i = 0; i < legal.count; ++i) {
        pos.makeMove(legal.moves[i]);
        std::string err;
        CHECK(pos.validateConsistency(&err));

        chess::MoveList replies;
        pos.generateLegalMoves(replies);
        for (int j = 0; j < replies.count; ++j) {
            pos.makeMove(replies.moves[j]);
            CHECK(pos.validateConsistency(&err));
            CHECK(pos.unmakeMove());
        }
        CHECK(pos.unmakeMove());
    }
    CHECK_EQ(pos.hash(), rootHash);
    CHECK_EQ(pos.toFEN(), rootFEN);
}

void testSANFormatting() {
    chess::Position pos;
    // Knight file disambiguation (Nb1 and Nf3 can both jump to d2).
    CHECK(pos.loadFEN("4k3/8/8/8/8/5N2/8/1N2K3 w - - 0 1"));
    chess::Move m;
    CHECK(pos.parseUCIMove("b1d2", m));
    CHECK_EQ(pos.toSAN(m), std::string("Nbd2"));
    CHECK(pos.parseUCIMove("f3d2", m));
    CHECK_EQ(pos.toSAN(m), std::string("Nfd2"));

    // Castling notation
    CHECK(pos.loadFEN("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1"));
    CHECK(pos.parseUCIMove("e1g1", m));
    CHECK_EQ(pos.toSAN(m), std::string("O-O"));
    CHECK(pos.parseUCIMove("e1c1", m));
    CHECK_EQ(pos.toSAN(m), std::string("O-O-O"));
}

void testPerftSuite() {
    struct PerftCase {
        const char *name;
        const char *fen;
        int depth;
        uint64_t expected;
    };

    const PerftCase cases[] = {
        {"Startpos D1", chess::START_FEN, 1, 20ULL},
        {"Startpos D2", chess::START_FEN, 2, 400ULL},
        {"Startpos D3", chess::START_FEN, 3, 8902ULL},
        {"Startpos D4", chess::START_FEN, 4, 197281ULL},
        {"Kiwipete D1", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 1, 48ULL},
        {"Kiwipete D2", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 2, 2039ULL},
        {"Kiwipete D3", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862ULL},
        {"Position 3 D1", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 1, 14ULL},
        {"Position 3 D2", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 2, 191ULL},
        {"Position 3 D3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 3, 2812ULL},
        {"Position 3 D4", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 4, 43238ULL},
        {"Position 4 D1", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 1, 6ULL},
        {"Position 4 D2", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 2, 264ULL},
        {"Position 4 D3", "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 3, 9467ULL},
        {"Position 5 D1", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 1, 44ULL},
        {"Position 5 D2", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 2, 1486ULL},
        {"Position 5 D3", "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 3, 62379ULL}
    };

    chess::Position pos;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        CHECK(pos.loadFEN(cases[i].fen));
        uint64_t got = pos.perft(cases[i].depth);
        if (got != cases[i].expected) {
            std::cerr << "  FAIL Perft " << cases[i].name
                      << ": got " << got << ", expected " << cases[i].expected << "\n";
            ++g_checksFailed;
            return;
        }
    }
}

void testSearchAndEval() {
    chess::Position pos;
    chess::Searcher searcher(4);
    chess::SearchLimits limits;

    // Starting position should evaluate symmetrically to 0.
    pos.setStartPos();
    CHECK_EQ(chess::eval::evaluate(pos), 0);

    // Mate in 1: White Queen f7#
    CHECK(pos.loadFEN("6k1/5ppp/8/8/8/5Q2/6K1/7R w - - 0 1"));
    limits.maxDepth = 2;
    limits.moveTimeMs = 2000;
    chess::SearchResult r1 = searcher.search(pos, limits);
    CHECK(r1.score > chess::MATE_THRESHOLD);
    pos.makeMove(r1.bestMove);
    CHECK(pos.gameStatus() == chess::GameStatus::Checkmate);

    // Capture hanging queen
    CHECK(pos.loadFEN("4k3/8/8/4q3/8/8/8/4R2K w - - 0 1"));
    searcher.clear();
    limits.maxDepth = 3;
    chess::SearchResult r2 = searcher.search(pos, limits);
    CHECK_EQ(r2.bestMove.toUCI(), std::string("e1e5"));
}

void testUCIProtocol() {
    std::istringstream input(
        "uci\n"
        "isready\n"
        "setoption name Hash value 4\n"
        "position startpos moves e2e4 e7e5\n"
        "state\n"
        "move g1f3\n"
        "go depth 2\n"
        "quit\n");
    std::ostringstream output;
    chess::runUCI(input, output);
    std::string outStr = output.str();

    CHECK(outStr.find("uciok") != std::string::npos);
    CHECK(outStr.find("readyok") != std::string::npos);
    CHECK(outStr.find("\"side\":\"w\"") != std::string::npos);
    CHECK(outStr.find("\"legalMoves\":[") != std::string::npos);
    CHECK(outStr.find("\"ok\":true,\"uci\":\"g1f3\",\"san\":\"Nf3\"") != std::string::npos);
    CHECK(outStr.find("info depth 1") != std::string::npos);
    CHECK(outStr.find("bestmove ") != std::string::npos);
}

void runTest(const char *name, void (*fn)()) {
    int beforeFail = g_checksFailed;
    ++g_testsRun;
    fn();
    if (g_checksFailed == beforeFail) {
        std::cout << "[PASS] " << name << '\n';
    } else {
        ++g_suitesFailed;
        std::cout << "[FAIL] " << name << '\n';
    }
}

} // namespace

int main() {
    runTest("Types & FEN round-trip / validation", testTypesAndFEN);
    runTest("Castling rules & rook-capture revocation", testCastlingRules);
    runTest("En passant capture, expiry & horizontal pin", testEnPassantAndPins);
    runTest("Promotion & input edge cases", testPromotionAndInputEdgeCases);
    runTest("Endgame & draw detection (mate/stale/50/insufficient/3-fold)", testEndgameAndDraws);
    runTest("Consistency & Zobrist make/unmake round-trip", testConsistencyAndZobristRoundTrip);
    runTest("SAN formatting & disambiguation", testSANFormatting);
    runTest("Perft suite (Startpos, Kiwipete, Pos 3/4/5)", testPerftSuite);
    runTest("Evaluation & alpha-beta search sanity", testSearchAndEval);
    runTest("UCI protocol smoke test", testUCIProtocol);

    std::cout << "\nSummary: " << (g_testsRun - g_suitesFailed) << "/" << g_testsRun
              << " test suites passed.\n";
    return (g_suitesFailed == 0) ? 0 : 1;
}
