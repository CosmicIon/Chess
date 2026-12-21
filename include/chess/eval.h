#ifndef CHESS_EVAL_H
#define CHESS_EVAL_H

#include "chess/position.h"

namespace chess {
namespace eval {

// Tapered PeSTO evaluation (centipawns) from side-to-move perspective.
int evaluate(const Position &pos);

} // namespace eval
} // namespace chess

#endif
