#include "chess/cli.h"
#include "chess/position.h"
#include "chess/uci.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>

int main(int argc, char *argv[]) {
    if (argc >= 2) {
        std::string arg = argv[1];
        if (arg == "--uci") {
            chess::runUCI(std::cin, std::cout);
            return 0;
        }
        if (arg == "--perft") {
            int depth = (argc >= 3) ? std::atoi(argv[2]) : 4;
            chess::Position pos;
            if (argc >= 4) {
                std::string err;
                if (!pos.loadFEN(argv[3], &err)) {
                    std::cerr << err << '\n';
                    return 1;
                }
            } else {
                pos.setStartPos();
            }
            std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
            uint64_t nodes = pos.perftDivide(depth, std::cout);
            std::chrono::steady_clock::time_point t1 = std::chrono::steady_clock::now();
            int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
            uint64_t nps = (ms > 0) ? (nodes * 1000ULL / static_cast<uint64_t>(ms)) : nodes;
            std::cout << "Time: " << ms << " ms (" << nps << " nps)\n";
            return 0;
        }
        if (arg == "--help" || arg == "-h") {
            std::cout << "Usage:\n"
                      << "  chess                  Start interactive CLI mode\n"
                      << "  chess --uci            Start UCI engine protocol mode\n"
                      << "  chess --perft [d] [fen] Run perft divide and benchmark\n";
            return 0;
        }
    }

    chess::runCLI(std::cin, std::cout);
    return 0;
}
