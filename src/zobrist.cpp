#include "chess/zobrist.h"

namespace chess {
namespace zobrist {

uint64_t pieceKeys[PIECE_NB][SQUARE_NB];
uint64_t castlingKeys[16];
uint64_t epFileKeys[8];
uint64_t sideKey = 0;

namespace {

bool g_initialized = false;

// Deterministic SplitMix64 PRNG so Zobrist hashes match across all platforms/compilers.
uint64_t splitmix64(uint64_t &state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

} // namespace

void init() {
    if (g_initialized) {
        return;
    }

    uint64_t seed = 0xC0DEC0FFEE123456ULL;
    for (int p = 0; p < PIECE_NB; ++p) {
        for (int sq = 0; sq < SQUARE_NB; ++sq) {
            pieceKeys[p][sq] = (p == EMPTY) ? 0ULL : splitmix64(seed);
        }
    }
    for (int cr = 0; cr < 16; ++cr) {
        castlingKeys[cr] = splitmix64(seed);
    }
    for (int f = 0; f < 8; ++f) {
        epFileKeys[f] = splitmix64(seed);
    }
    sideKey = splitmix64(seed);

    g_initialized = true;
}

} // namespace zobrist
} // namespace chess
