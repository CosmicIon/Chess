#ifndef CHESS_BITBOARD_H
#define CHESS_BITBOARD_H

#include "chess/types.h"
#include <cstdint>

namespace chess {

using Bitboard = uint64_t;

namespace bb {

extern Bitboard knightAttacks[SQUARE_NB];
extern Bitboard kingAttacks[SQUARE_NB];
extern Bitboard pawnAttacks[2][SQUARE_NB];

// Initializes precomputed non-sliding attack tables (safe to call multiple times).
void init();

constexpr Bitboard squareBB(Square sq) {
    return 1ULL << sq;
}

inline int popCount(Bitboard b) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(b);
#else
    int count = 0;
    while (b) {
        b &= b - 1;
        ++count;
    }
    return count;
#endif
}

inline Square lsb(Bitboard b) {
#if defined(__GNUC__) || defined(__clang__)
    return static_cast<Square>(__builtin_ctzll(b));
#else
    Square idx = 0;
    while ((b & 1ULL) == 0) {
        b >>= 1;
        ++idx;
    }
    return idx;
#endif
}

inline Square popLsb(Bitboard &b) {
    Square sq = lsb(b);
    b &= b - 1;
    return sq;
}

// Sliding attack generators.
// Seam for Phase 14.1: drop Magic Bitboards or PEXT lookups right behind these
// signatures without changing Position or Search.
Bitboard rookAttacks(Square sq, Bitboard occupied);
Bitboard bishopAttacks(Square sq, Bitboard occupied);
inline Bitboard queenAttacks(Square sq, Bitboard occupied) {
    return rookAttacks(sq, occupied) | bishopAttacks(sq, occupied);
}

} // namespace bb
} // namespace chess

#endif
