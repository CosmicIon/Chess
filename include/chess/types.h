#ifndef CHESS_TYPES_H
#define CHESS_TYPES_H

#include <cctype>
#include <cstdint>
#include <string>

namespace chess {

enum Color : int {
    WHITE = 0,
    BLACK = 1,
    NO_COLOR = 2
};

constexpr Color opposite(Color c) {
    return (c == WHITE) ? BLACK : WHITE;
}

enum PieceType : int {
    NO_PIECE_TYPE = 0,
    PAWN = 1,
    KNIGHT = 2,
    BISHOP = 3,
    ROOK = 4,
    QUEEN = 5,
    KING = 6,
    PIECE_TYPE_NB = 7
};

enum Piece : int {
    EMPTY = 0,
    W_PAWN = 1,
    W_KNIGHT = 2,
    W_BISHOP = 3,
    W_ROOK = 4,
    W_QUEEN = 5,
    W_KING = 6,
    B_PAWN = 7,
    B_KNIGHT = 8,
    B_BISHOP = 9,
    B_ROOK = 10,
    B_QUEEN = 11,
    B_KING = 12,
    PIECE_NB = 13
};

constexpr Piece makePiece(Color c, PieceType pt) {
    if (pt == NO_PIECE_TYPE || c == NO_COLOR) {
        return EMPTY;
    }
    return static_cast<Piece>((c == WHITE ? 0 : 6) + static_cast<int>(pt));
}

constexpr Color pieceColor(Piece p) {
    if (p >= W_PAWN && p <= W_KING) {
        return WHITE;
    }
    if (p >= B_PAWN && p <= B_KING) {
        return BLACK;
    }
    return NO_COLOR;
}

constexpr PieceType pieceType(Piece p) {
    if (p >= W_PAWN && p <= W_KING) {
        return static_cast<PieceType>(p);
    }
    if (p >= B_PAWN && p <= B_KING) {
        return static_cast<PieceType>(p - 6);
    }
    return NO_PIECE_TYPE;
}

inline char pieceToChar(Piece p) {
    static const char kChars[PIECE_NB] = {
        '-', 'P', 'N', 'B', 'R', 'Q', 'K', 'p', 'n', 'b', 'r', 'q', 'k'
    };
    if (p < EMPTY || p >= PIECE_NB) {
        return '?';
    }
    return kChars[p];
}

inline char pieceTypeToChar(PieceType pt) {
    static const char kChars[PIECE_TYPE_NB] = {
        '\0', 'P', 'N', 'B', 'R', 'Q', 'K'
    };
    if (pt < NO_PIECE_TYPE || pt >= PIECE_TYPE_NB) {
        return '\0';
    }
    return kChars[pt];
}

inline Piece charToPiece(char c) {
    switch (c) {
        case 'P': return W_PAWN;
        case 'N': return W_KNIGHT;
        case 'B': return W_BISHOP;
        case 'R': return W_ROOK;
        case 'Q': return W_QUEEN;
        case 'K': return W_KING;
        case 'p': return B_PAWN;
        case 'n': return B_KNIGHT;
        case 'b': return B_BISHOP;
        case 'r': return B_ROOK;
        case 'q': return B_QUEEN;
        case 'k': return B_KING;
        default:  return EMPTY;
    }
}

inline PieceType charToPromotionPieceType(char c) {
    switch (std::tolower(static_cast<unsigned char>(c))) {
        case 'q': return QUEEN;
        case 'r': return ROOK;
        case 'b': return BISHOP;
        case 'n': return KNIGHT;
        default:  return NO_PIECE_TYPE;
    }
}

// Square index: a1 = 0, b1 = 1, ..., h1 = 7, a2 = 8, ..., h8 = 63.
using Square = int;

const Square SQ_A1 = 0;
const Square SQ_B1 = 1;
const Square SQ_C1 = 2;
const Square SQ_D1 = 3;
const Square SQ_E1 = 4;
const Square SQ_F1 = 5;
const Square SQ_G1 = 6;
const Square SQ_H1 = 7;

const Square SQ_A8 = 56;
const Square SQ_B8 = 57;
const Square SQ_C8 = 58;
const Square SQ_D8 = 59;
const Square SQ_E8 = 60;
const Square SQ_F8 = 61;
const Square SQ_G8 = 62;
const Square SQ_H8 = 63;

const Square SQ_NONE = -1;
const int SQUARE_NB = 64;

constexpr bool isValidSquare(Square sq) {
    return sq >= 0 && sq < SQUARE_NB;
}

constexpr bool isInBounds(int rank, int file) {
    return rank >= 0 && rank < 8 && file >= 0 && file < 8;
}

constexpr Square makeSquare(int rank, int file) {
    return rank * 8 + file;
}

constexpr int squareRank(Square sq) {
    return sq >> 3;
}

constexpr int squareFile(Square sq) {
    return sq & 7;
}

inline std::string squareToString(Square sq) {
    if (!isValidSquare(sq)) {
        return "-";
    }
    std::string out(2, 'a');
    out[0] = static_cast<char>('a' + squareFile(sq));
    out[1] = static_cast<char>('1' + squareRank(sq));
    return out;
}

inline Square stringToSquare(const std::string &s) {
    if (s.size() != 2) {
        return SQ_NONE;
    }
    char f = static_cast<char>(std::tolower(static_cast<unsigned char>(s[0])));
    char r = s[1];
    if (f < 'a' || f > 'h' || r < '1' || r > '8') {
        return SQ_NONE;
    }
    return makeSquare(r - '1', f - 'a');
}

// Castling rights bitmask.
enum CastlingRight : int {
    CR_NONE = 0,
    CR_WK = 1 << 0,
    CR_WQ = 1 << 1,
    CR_BK = 1 << 2,
    CR_BQ = 1 << 3,
    CR_WHITE = CR_WK | CR_WQ,
    CR_BLACK = CR_BK | CR_BQ,
    CR_ALL = CR_WK | CR_WQ | CR_BK | CR_BQ
};

// Move flag bits (stored in uint8_t).
enum MoveFlag : uint8_t {
    MF_NONE = 0,
    MF_CAPTURE = 1 << 0,
    MF_DOUBLE_PUSH = 1 << 1,
    MF_EN_PASSANT = 1 << 2,
    MF_CASTLE_KING = 1 << 3,
    MF_CASTLE_QUEEN = 1 << 4
};

// Compact 4-byte move representation.
struct Move {
    uint8_t from;
    uint8_t to;
    uint8_t promotion; // PieceType value (NO_PIECE_TYPE if none)
    uint8_t flags;     // Bitwise OR of MoveFlag

    Move() : from(0), to(0), promotion(NO_PIECE_TYPE), flags(MF_NONE) {}

    Move(Square f, Square t, PieceType promo = NO_PIECE_TYPE, uint8_t fl = MF_NONE)
        : from(static_cast<uint8_t>(f)),
          to(static_cast<uint8_t>(t)),
          promotion(static_cast<uint8_t>(promo)),
          flags(fl) {}

    bool isNull() const {
        return from == 0 && to == 0 && promotion == NO_PIECE_TYPE && flags == MF_NONE;
    }

    bool isCapture() const {
        return (flags & MF_CAPTURE) != 0;
    }

    bool isEnPassant() const {
        return (flags & MF_EN_PASSANT) != 0;
    }

    bool isDoublePush() const {
        return (flags & MF_DOUBLE_PUSH) != 0;
    }

    bool isCastle() const {
        return (flags & (MF_CASTLE_KING | MF_CASTLE_QUEEN)) != 0;
    }

    bool isPromotion() const {
        return promotion != NO_PIECE_TYPE;
    }

    PieceType promotionType() const {
        return static_cast<PieceType>(promotion);
    }

    bool operator==(const Move &other) const {
        return from == other.from &&
               to == other.to &&
               promotion == other.promotion &&
               flags == other.flags;
    }

    bool operator!=(const Move &other) const {
        return !(*this == other);
    }

    std::string toUCI() const {
        if (isNull()) {
            return "0000";
        }
        std::string out = squareToString(from) + squareToString(to);
        if (isPromotion()) {
            out.push_back(static_cast<char>(
                std::tolower(static_cast<unsigned char>(pieceTypeToChar(promotionType())))));
        }
        return out;
    }
};

// Fixed-capacity stack-allocated move list (zero heap allocation in search/perft).
struct MoveList {
    static const int MAX_MOVES = 256;
    Move moves[MAX_MOVES];
    int count;

    MoveList() : count(0) {}

    void clear() { count = 0; }

    void push(const Move &m) {
        if (count < MAX_MOVES) {
            moves[count++] = m;
        }
    }

    int size() const { return count; }
    bool empty() const { return count == 0; }

    Move &operator[](int i) { return moves[i]; }
    const Move &operator[](int i) const { return moves[i]; }
};

enum class GameStatus {
    Ongoing,
    Check,
    Checkmate,
    Stalemate,
    DrawFiftyMove,
    DrawInsufficientMaterial,
    DrawThreefoldRepetition
};

const char *const START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

} // namespace chess

#endif
