#ifndef CHESS_UCI_H
#define CHESS_UCI_H

#include <iosfwd>

namespace chess {

// Runs the Universal Chess Interface loop on the given streams.
// Returns cleanly on EOF or "quit".
void runUCI(std::istream &in, std::ostream &out);

} // namespace chess

#endif
