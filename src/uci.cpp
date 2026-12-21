#include "chess/uci.h"
#include "chess/eval.h"
#include "chess/position.h"
#include "chess/search.h"
#include <iomanip>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>

namespace chess {

namespace {

std::string jsonEscape(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (c == '\t') {
            out += "\\t";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

const char *statusToString(GameStatus st) {
    switch (st) {
        case GameStatus::Ongoing: return "ongoing";
        case GameStatus::Check: return "check";
        case GameStatus::Checkmate: return "checkmate";
        case GameStatus::Stalemate: return "stalemate";
        case GameStatus::DrawFiftyMove: return "draw_fifty_move";
        case GameStatus::DrawInsufficientMaterial: return "draw_insufficient_material";
        case GameStatus::DrawThreefoldRepetition: return "draw_threefold_repetition";
        default: return "ongoing";
    }
}

void writeStateJSON(Position &pos, std::ostream &out) {
    GameStatus st = pos.gameStatus();
    bool checked = pos.inCheck(pos.sideToMove());
    int sideEval = eval::evaluate(pos);
    int whiteEval = (pos.sideToMove() == WHITE) ? sideEval : -sideEval;

    MoveList legal;
    pos.generateLegalMoves(legal);

    out << "{\"fen\":\"" << jsonEscape(pos.toFEN())
        << "\",\"side\":\"" << (pos.sideToMove() == WHITE ? "w" : "b")
        << "\",\"status\":\"" << statusToString(st)
        << "\",\"inCheck\":" << (checked ? "true" : "false")
        << ",\"checkSquare\":";
    if (checked) {
        out << "\"" << squareToString(pos.kingSquare(pos.sideToMove())) << "\"";
    } else {
        out << "null";
    }
    out << ",\"eval\":" << whiteEval
        << ",\"halfmove\":" << pos.halfmoveClock()
        << ",\"fullmove\":" << pos.fullmoveNumber()
        << ",\"legalMoves\":[";
    for (int i = 0; i < legal.count; ++i) {
        if (i > 0) {
            out << ',';
        }
        out << "\"" << legal.moves[i].toUCI() << "\"";
    }
    out << "]}\n";
    out.flush();
}

void handleMoveCommand(Position &pos, std::istringstream &iss, std::ostream &out) {
    std::string uci;
    if (!(iss >> uci)) {
        out << "{\"ok\":false,\"error\":\"Missing move argument.\"}\n";
        out.flush();
        return;
    }

    Move m;
    std::string err;
    if (!pos.parseUCIMove(uci, m, false, &err)) {
        out << "{\"ok\":false,\"error\":\"" << jsonEscape(err) << "\"}\n";
        out.flush();
        return;
    }

    std::string san = pos.toSAN(m);
    pos.makeMove(m);
    out << "{\"ok\":true,\"uci\":\"" << m.toUCI()
        << "\",\"san\":\"" << jsonEscape(san)
        << "\",\"capture\":" << (m.isCapture() ? "true" : "false")
        << ",\"castle\":" << (m.isCastle() ? "true" : "false")
        << ",\"promotion\":" << (m.isPromotion() ? "true" : "false")
        << "}\n";
    out.flush();
}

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
        } else if (cmd == "state") {
            writeStateJSON(pos, out);
        } else if (cmd == "move") {
            handleMoveCommand(pos, iss, out);
        } else if (cmd == "setfen") {
            std::string fen;
            std::getline(iss, fen);
            size_t first = fen.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                out << "{\"ok\":false,\"error\":\"FEN string cannot be empty.\"}\n";
            } else {
                size_t last = fen.find_last_not_of(" \t\r\n");
                std::string trimmed = fen.substr(first, last - first + 1);
                std::string err;
                if (pos.loadFEN(trimmed, &err)) {
                    searcher.clear();
                    out << "{\"ok\":true}\n";
                } else {
                    out << "{\"ok\":false,\"error\":\"" << jsonEscape(err) << "\"}\n";
                }
            }
            out.flush();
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
