#ifndef CHESS_CLI_H
#define CHESS_CLI_H

#include <iosfwd>

namespace chess {

// Runs the interactive terminal chess loop.
// Supports human-vs-human, human-vs-AI, FEN loading, SAN history, undo, eval, and perft.
// Typing "uci" cleanly switches into the UCI protocol loop.
void runCLI(std::istream &in, std::ostream &out);

} // namespace chess

#endif
