#include "chess/cli.h"
#include "chess/bitboard.h"
#include "chess/eval.h"
#include "chess/position.h"
#include "chess/search.h"
#include "chess/uci.h"
#include <algorithm>
#include <cctype>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

namespace chess {

namespace {

std::string trim(const std::string &s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string toLower(const std::string &s) {
    std::string out = s;
    for (size_t i = 0; i < out.size(); ++i) {
        out[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(out[i])));
    }
    return out;
}

void printHelp(std::ostream &out) {
    out << "Commands:\n"
        << "  <move>              Move in coordinate format (e.g. e2e4, e7e8q)\n"
        << "  ai [depth]          Ask the engine to play the current move\n"
        << "  play <mode>         human | white | black | both (AI plays chosen side)\n"
        << "  undo                Undo the last move\n"
        << "  history             Show numbered SAN move list\n"
        << "  eval                Show static tapered PeSTO evaluation\n"
        << "  fen                 Print current position FEN\n"
        << "  setfen <fen>        Load a custom position from FEN\n"
        << "  perft <depth>       Run perft divide from current position\n"
        << "  draw                Agree to a draw\n"
        << "  resign              Resign the current game\n"
        << "  new                 Start a new game\n"
        << "  uci                 Switch into UCI protocol mode\n"
        << "  quit / exit         Exit the program\n";
}

void printCapturedSummary(const Position &pos, std::ostream &out) {
    static const int kStartCount[PIECE_TYPE_NB] = {0, 8, 2, 2, 2, 1, 1};
    static const int kMatVal[PIECE_TYPE_NB] = {0, 1, 3, 3, 5, 9, 0};

    std::string capturedByWhite;
    std::string capturedByBlack;
    int whiteMat = 0;
    int blackMat = 0;

    for (int pt = QUEEN; pt >= PAWN; --pt) {
        PieceType type = static_cast<PieceType>(pt);
        int wOnBoard = bb::popCount(pos.pieces(WHITE, type));
        int bOnBoard = bb::popCount(pos.pieces(BLACK, type));
        whiteMat += wOnBoard * kMatVal[pt];
        blackMat += bOnBoard * kMatVal[pt];

        int missingBlack = kStartCount[pt] - bOnBoard;
        for (int i = 0; i < missingBlack; ++i) {
            capturedByWhite.push_back(pieceToChar(makePiece(BLACK, type)));
        }
        int missingWhite = kStartCount[pt] - wOnBoard;
        for (int i = 0; i < missingWhite; ++i) {
            capturedByBlack.push_back(pieceToChar(makePiece(WHITE, type)));
        }
    }

    int diff = whiteMat - blackMat;
    if (!capturedByWhite.empty() || !capturedByBlack.empty() || diff != 0) {
        out << "Captured W+: " << (capturedByWhite.empty() ? "-" : capturedByWhite)
            << " | B+: " << (capturedByBlack.empty() ? "-" : capturedByBlack);
        if (diff > 0) {
            out << "  (White +" << diff << ")";
        } else if (diff < 0) {
            out << "  (Black +" << -diff << ")";
        }
        out << '\n';
    }
}

void printHistory(const std::vector<std::string> &sanHistory, std::ostream &out) {
    if (sanHistory.empty()) {
        out << "No moves played yet.\n";
        return;
    }
    for (size_t i = 0; i < sanHistory.size(); i += 2) {
        out << (i / 2 + 1) << ". " << sanHistory[i];
        if (i + 1 < sanHistory.size()) {
            out << ' ' << sanHistory[i + 1];
        }
        out << '\n';
    }
}

void reportStatus(GameStatus status, Color sideToMove, std::ostream &out, bool &gameOver) {
    Color winner = opposite(sideToMove);
    switch (status) {
        case GameStatus::Ongoing:
            break;
        case GameStatus::Check:
            out << "Check!\n";
            break;
        case GameStatus::Checkmate:
            out << "Checkmate! " << (winner == WHITE ? "White" : "Black") << " wins!\n";
            gameOver = true;
            break;
        case GameStatus::Stalemate:
            out << "Stalemate! The game is a draw.\n";
            gameOver = true;
            break;
        case GameStatus::DrawFiftyMove:
            out << "Draw by fifty-move rule.\n";
            gameOver = true;
            break;
        case GameStatus::DrawInsufficientMaterial:
            out << "Draw by insufficient material.\n";
            gameOver = true;
            break;
        case GameStatus::DrawThreefoldRepetition:
            out << "Draw by threefold repetition.\n";
            gameOver = true;
            break;
    }
}

bool playAIMove(Position &pos, Searcher &searcher, int depth,
                std::vector<std::string> &sanHistory, std::ostream &out, bool &gameOver) {
    SearchLimits limits;
    limits.maxDepth = depth;
    limits.moveTimeMs = 2000;
    SearchResult res = searcher.search(pos, limits, nullptr);
    if (res.bestMove.isNull()) {
        return false;
    }
    std::string san = pos.toSAN(res.bestMove);
    out << "Engine (" << (pos.sideToMove() == WHITE ? "White" : "Black")
        << ") plays " << res.bestMove.toUCI() << " (" << san << ")"
        << " [depth " << res.depth << ", score " << res.score
        << ", nodes " << res.nodes << "]\n";
    pos.makeMove(res.bestMove);
    sanHistory.push_back(san);
    reportStatus(pos.gameStatus(), pos.sideToMove(), out, gameOver);
    return true;
}

} // namespace

void runCLI(std::istream &in, std::ostream &out) {
    Position pos;
    pos.setStartPos();
    Searcher searcher(16);
    std::vector<std::string> sanHistory;

    bool aiWhite = false;
    bool aiBlack = false;
    int aiDepth = 5;
    bool gameOver = false;

    out << "ChessCPP - CLI Chess & Engine (type 'help' for commands, 'quit' to exit)\n";

    while (true) {
        out << '\n' << pos.toBoardString();
        printCapturedSummary(pos, out);

        if (!gameOver && ((pos.sideToMove() == WHITE && aiWhite) ||
                          (pos.sideToMove() == BLACK && aiBlack))) {
            playAIMove(pos, searcher, aiDepth, sanHistory, out, gameOver);
            continue;
        }

        if (gameOver) {
            out << "Game over (new / undo / history / quit): ";
        } else {
            out << (pos.sideToMove() == WHITE ? "White" : "Black") << " to move: ";
        }
        out.flush();

        std::string rawLine;
        if (!std::getline(in, rawLine)) {
            out << '\n';
            break;
        }

        std::string line = trim(rawLine);
        if (line.empty()) {
            continue;
        }

        std::istringstream iss(line);
        std::string cmdRaw;
        iss >> cmdRaw;
        std::string cmd = toLower(cmdRaw);

        if (cmd == "quit" || cmd == "exit") {
            break;
        } else if (cmd == "uci") {
            out << "id name ChessCPP 1.0\n"
                << "id author CosmicIon\n"
                << "option name Hash type spin default 16 min 1 max 256\n"
                << "uciok\n";
            out.flush();
            runUCI(in, out);
            break;
        } else if (cmd == "help") {
            printHelp(out);
        } else if (cmd == "new") {
            pos.setStartPos();
            searcher.clear();
            sanHistory.clear();
            gameOver = false;
        } else if (cmd == "fen") {
            out << pos.toFEN() << '\n';
        } else if (cmd == "setfen") {
            std::string fen;
            std::getline(iss, fen);
            fen = trim(fen);
            std::string err;
            if (!pos.loadFEN(fen, &err)) {
                out << err << '\n';
            } else {
                sanHistory.clear();
                gameOver = false;
                reportStatus(pos.gameStatus(), pos.sideToMove(), out, gameOver);
            }
        } else if (cmd == "history") {
            printHistory(sanHistory, out);
        } else if (cmd == "eval") {
            int cp = eval::evaluate(pos);
            out << "Static eval (" << (pos.sideToMove() == WHITE ? "White" : "Black")
                << " POV): " << cp << " cp\n";
        } else if (cmd == "perft") {
            int depth = 1;
            if (!(iss >> depth) || depth < 0 || depth > 7) {
                out << "Usage: perft <depth 0-7>\n";
            } else {
                pos.perftDivide(depth, out);
            }
        } else if (cmd == "undo") {
            if (pos.unmakeMove()) {
                if (!sanHistory.empty()) {
                    sanHistory.pop_back();
                }
                gameOver = false;
                out << "Undid last move.\n";
            } else {
                out << "No moves to undo.\n";
            }
        } else if (cmd == "draw") {
            if (!gameOver) {
                out << "Game ended in a draw by agreement.\n";
                gameOver = true;
            }
        } else if (cmd == "resign") {
            if (!gameOver) {
                out << (pos.sideToMove() == WHITE ? "White" : "Black") << " resigns. "
                    << (pos.sideToMove() == WHITE ? "Black" : "White") << " wins!\n";
                gameOver = true;
            }
        } else if (cmd == "play") {
            std::string mode;
            iss >> mode;
            mode = toLower(mode);
            if (mode == "human") {
                aiWhite = false;
                aiBlack = false;
            } else if (mode == "white") {
                aiWhite = true;
                aiBlack = false;
            } else if (mode == "black") {
                aiWhite = false;
                aiBlack = true;
            } else if (mode == "both") {
                aiWhite = true;
                aiBlack = true;
            } else {
                out << "Usage: play human|white|black|both\n";
            }
        } else if (cmd == "ai") {
            if (gameOver) {
                out << "Game is already over. Type 'new' or 'undo'.\n";
            } else {
                int depth = aiDepth;
                if (iss >> depth) {
                    if (depth < 1) depth = 1;
                    if (depth > 10) depth = 10;
                    aiDepth = depth;
                }
                playAIMove(pos, searcher, depth, sanHistory, out, gameOver);
            }
        } else {
            if (gameOver) {
                out << "Game is over. Type 'new', 'undo', 'history', or 'quit'.\n";
                continue;
            }
            Move move;
            std::string err;
            if (!pos.parseUCIMove(cmdRaw, move, true, &err)) {
                out << err << '\n';
                continue;
            }
            std::string san = pos.toSAN(move);
            pos.makeMove(move);
            sanHistory.push_back(san);
            reportStatus(pos.gameStatus(), pos.sideToMove(), out, gameOver);
        }
    }
}

} // namespace chess
