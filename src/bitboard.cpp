#include "chess/bitboard.h"

namespace chess {
namespace bb {

Bitboard knightAttacks[SQUARE_NB];
Bitboard kingAttacks[SQUARE_NB];
Bitboard pawnAttacks[2][SQUARE_NB];

namespace {

bool g_initialized = false;

Bitboard rayAttacks(Square sq, Bitboard occupied, int dr, int df) {
    Bitboard attacks = 0ULL;
    int r = squareRank(sq) + dr;
    int f = squareFile(sq) + df;
    while (isInBounds(r, f)) {
        Square target = makeSquare(r, f);
        Bitboard mask = squareBB(target);
        attacks |= mask;
        if (occupied & mask) {
            break;
        }
        r += dr;
        f += df;
    }
    return attacks;
}

} // namespace

void init() {
    if (g_initialized) {
        return;
    }

    static const int kKnightDirs[8][2] = {
        {-2, -1}, {-2, 1}, {-1, -2}, {-1, 2},
        {1, -2},  {1, 2},  {2, -1},  {2, 1}
    };
    static const int kKingDirs[8][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1},           {0, 1},
        {1, -1},  {1, 0},  {1, 1}
    };

    for (Square sq = 0; sq < SQUARE_NB; ++sq) {
        int r = squareRank(sq);
        int f = squareFile(sq);

        Bitboard nAtk = 0ULL;
        for (int i = 0; i < 8; ++i) {
            int nr = r + kKnightDirs[i][0];
            int nf = f + kKnightDirs[i][1];
            if (isInBounds(nr, nf)) {
                nAtk |= squareBB(makeSquare(nr, nf));
            }
        }
        knightAttacks[sq] = nAtk;

        Bitboard kAtk = 0ULL;
        for (int i = 0; i < 8; ++i) {
            int nr = r + kKingDirs[i][0];
            int nf = f + kKingDirs[i][1];
            if (isInBounds(nr, nf)) {
                kAtk |= squareBB(makeSquare(nr, nf));
            }
        }
        kingAttacks[sq] = kAtk;

        Bitboard wpAtk = 0ULL;
        if (isInBounds(r + 1, f - 1)) wpAtk |= squareBB(makeSquare(r + 1, f - 1));
        if (isInBounds(r + 1, f + 1)) wpAtk |= squareBB(makeSquare(r + 1, f + 1));
        pawnAttacks[WHITE][sq] = wpAtk;

        Bitboard bpAtk = 0ULL;
        if (isInBounds(r - 1, f - 1)) bpAtk |= squareBB(makeSquare(r - 1, f - 1));
        if (isInBounds(r - 1, f + 1)) bpAtk |= squareBB(makeSquare(r - 1, f + 1));
        pawnAttacks[BLACK][sq] = bpAtk;
    }

    g_initialized = true;
}

Bitboard rookAttacks(Square sq, Bitboard occupied) {
    return rayAttacks(sq, occupied, 1, 0) |
           rayAttacks(sq, occupied, -1, 0) |
           rayAttacks(sq, occupied, 0, 1) |
           rayAttacks(sq, occupied, 0, -1);
}

Bitboard bishopAttacks(Square sq, Bitboard occupied) {
    return rayAttacks(sq, occupied, 1, 1) |
           rayAttacks(sq, occupied, 1, -1) |
           rayAttacks(sq, occupied, -1, 1) |
           rayAttacks(sq, occupied, -1, -1);
}

} // namespace bb
} // namespace chess
