#ifndef CHESS_ZOBRIST_H
#define CHESS_ZOBRIST_H

#include "chess/types.h"
#include <cstdint>

namespace chess {
namespace zobrist {

extern uint64_t pieceKeys[PIECE_NB][SQUARE_NB];
extern uint64_t castlingKeys[16];
extern uint64_t epFileKeys[8];
extern uint64_t sideKey;

// Initializes deterministic Zobrist keys (safe to call multiple times).
void init();

} // namespace zobrist
} // namespace chess

#endif
