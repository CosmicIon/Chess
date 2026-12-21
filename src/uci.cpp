#include "chess/uci.h"
#include "chess/position.h"
#include "chess/search.h"
#include <iomanip>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>

namespace chess {

namespace {

void handlePosition(Position &pos, std::istringstream &iss) {
    std::string token;
    if (!(iss >> token)) {
        return;
    }

    if (token == "startpos") {
        pos.setStartPos();
        if (iss >> token && token != "moves") {
            return;
        }
    } else if (token == "fen") {
        std::string fen;
        while (iss >> token && token != "moves") {
            if (!fen.empty()) {
                fen.push_back(' ');
            }
            fen += token;
        }
        std::string err;
        if (!pos.loadFEN(fen, &err)) {
            return;
        }
    } else {
        return;
    }

    if (token == "moves") {
        std::string uci;
        while (iss >> uci) {
            Move m;
            if (pos.parseUCIMove(uci, m, false, nullptr)) {
                pos.makeMove(m);
            } else {
                break;
            }
        }
    }
}

void handleGo(Position &pos, Searcher &searcher, std::istringstream &iss, std::ostream &out) {
    SearchLimits limits;
    limits.maxDepth = 6;
    limits.moveTimeMs = 0;
    limits.maxNodes = 0;

    bool hasExplicitDepth = false;
    std::string token;
    while (iss >> token) {
        if (token == "depth") {
            if (iss >> limits.maxDepth) {
                hasExplicitDepth = true;
            }
        } else if (token == "movetime") {
            if (iss >> limits.moveTimeMs) {
                if (!hasExplicitDepth) {
                    limits.maxDepth = 64;
                }
            }
        } else if (token == "nodes") {
            if (iss >> limits.maxNodes) {
                if (!hasExplicitDepth) {
                    limits.maxDepth = 64;
                }
            }
        } else if (token == "infinite") {
            if (!hasExplicitDepth) {
                limits.maxDepth = 12;
            }
        }
    }

    SearchResult res = searcher.search(pos, limits, &out);
    out << "bestmove " << res.bestMove.toUCI() << '\n';
    out.flush();
}

void handleSetOption(Searcher &searcher, std::istringstream &iss) {
    std::string token;
    std::string name;
    while (iss >> token && token != "value") {
        if (token == "name") {
            continue;
        }
        if (!name.empty()) {
            name.push_back(' ');
        }
        name += token;
    }
    if (name == "Hash" || name == "hash") {
        size_t mb = 16;
        if (iss >> mb) {
            searcher.setHashSize(mb);
        }
    }
}

} // namespace

void runUCI(std::istream &in, std::ostream &out) {
    Position pos;
    pos.setStartPos();
    Searcher searcher(16);

    std::string line;
    while (std::getline(in, line)) {
        std::istringstream iss(line);
        std::string cmd;
        if (!(iss >> cmd)) {
            continue;
        }

        if (cmd == "uci") {
            out << "id name ChessCPP 1.0\n";
            out << "id author CosmicIon\n";
            out << "option name Hash type spin default 16 min 1 max 256\n";
            out << "uciok\n";
            out.flush();
        } else if (cmd == "isready") {
            out << "readyok\n";
            out.flush();
        } else if (cmd == "setoption") {
            handleSetOption(searcher, iss);
        } else if (cmd == "ucinewgame") {
            searcher.clear();
            pos.setStartPos();
        } else if (cmd == "position") {
            handlePosition(pos, iss);
        } else if (cmd == "go") {
            handleGo(pos, searcher, iss, out);
        } else if (cmd == "perft") {
            int depth = 1;
            if (iss >> depth) {
                pos.perftDivide(depth, out);
                out.flush();
            }
        } else if (cmd == "d") {
            out << pos.toBoardString();
            out << "FEN: " << pos.toFEN() << '\n';
            out << "Key: 0x" << std::hex << std::uppercase << pos.hash()
                << std::dec << std::nouppercase << '\n';
            out.flush();
        } else if (cmd == "quit") {
            break;
        }
    }
}

} // namespace chess
