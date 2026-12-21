#ifndef CHESS_POSITION_H
#define CHESS_POSITION_H

#include "chess/bitboard.h"
#include "chess/types.h"
#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

namespace chess {

// Saved reversible metadata enabling O(1) bit-exact unmakeMove().
struct StateInfo {
    uint64_t hash;
    int castlingRights;
    Square epSquare;
    int halfmoveClock;
    Piece capturedPiece;
    Move lastMove;

    StateInfo()
        : hash(0),
          castlingRights(CR_NONE),
          epSquare(SQ_NONE),
          halfmoveClock(0),
          capturedPiece(EMPTY),
          lastMove() {}
};

class Position {
public:
    Position();

    // Board setup & serialization
    void setStartPos();
    bool loadFEN(const std::string &fen, std::string *error = nullptr);
    std::string toFEN() const;
    std::string toBoardString(bool includeCoords = true) const;

    // Accessors
    Piece pieceOn(Square sq) const { return board_[sq]; }
    Bitboard pieces(Piece p) const { return pieceBB_[p]; }
    Bitboard pieces(Color c) const { return colorBB_[c]; }
    Bitboard pieces(Color c, PieceType pt) const { return pieceBB_[makePiece(c, pt)]; }
    Bitboard occupied() const { return occupied_; }
    Square kingSquare(Color c) const { return kingSq_[c]; }
    Color sideToMove() const { return sideToMove_; }
    int castlingRights() const { return castlingRights_; }
    Square epSquare() const { return epSquare_; }
    int halfmoveClock() const { return halfmoveClock_; }
    int fullmoveNumber() const { return fullmoveNumber_; }
    uint64_t hash() const { return hash_; }
    const std::vector<StateInfo> &history() const { return history_; }

    // Attack & check queries
    bool isSquareAttacked(Square sq, Color by) const;
    bool inCheck(Color c) const;
    bool inCheck() const { return inCheck(sideToMove_); }

    // Move generation
    void generatePseudoLegalMoves(MoveList &list, bool capturesAndPromosOnly = false) const;
    void generateLegalMoves(MoveList &list);

    // Move execution & undo
    void makeMove(const Move &move);
    bool unmakeMove();

    // Parsing & notation
    // If allowImplicitQueen is true, a 4-char pawn move reaching the back rank
    // promotes to queen automatically (handy for interactive CLI; keep false for strict UCI).
    bool parseUCIMove(const std::string &uci, Move &outMove,
                      bool allowImplicitQueen = false, std::string *error = nullptr);
    std::string toSAN(const Move &move);

    // Draw & endgame detection
    bool isFiftyMoveDraw() const { return halfmoveClock_ >= 100; }
    bool isInsufficientMaterial() const;
    // repetitionThreshold = 3 for game-over threefold repetition, 2 inside search tree.
    bool isRepetition(int repetitionThreshold = 3) const;
    GameStatus gameStatus();

    // Verification & benchmarking
    uint64_t perft(int depth);
    uint64_t perftDivide(int depth, std::ostream &out);
    bool validateConsistency(std::string *error = nullptr) const;
    uint64_t computeHash() const;

private:
    void clear();
    void putPiece(Piece p, Square sq);
    void removePiece(Square sq);
    void movePiece(Square from, Square to);
    bool hasEnPassantCapturer(Square epSq, Color capturerColor) const;
    uint64_t activeEpHash() const;
    void addCastlingMoves(MoveList &list) const;

    Piece board_[SQUARE_NB];
    Bitboard pieceBB_[PIECE_NB];
    Bitboard colorBB_[2];
    Bitboard occupied_;
    Square kingSq_[2];
    Color sideToMove_;
    int castlingRights_;
    Square epSquare_;
    int halfmoveClock_;
    int fullmoveNumber_;
    uint64_t hash_;
    std::vector<StateInfo> history_;
};

} // namespace chess

#endif
