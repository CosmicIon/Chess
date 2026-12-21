#include "chess/eval.h"
#include "chess/position.h"
#include "chess/search.h"
#include "chess/types.h"
#include <cctype>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define CHESS_WASM_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define CHESS_WASM_EXPORT
#endif

namespace {

using namespace chess;

struct HistoryEntry {
    Move move;
    std::string uci;
    std::string san;
    bool capture;
    bool castle;
    bool promotion;
};

struct EngineInfo {
    bool valid;
    std::string bestMove;
    std::string san;
    int depth;
    bool hasScoreCp;
    int scoreCp;
    bool hasMate;
    int mate;
    bool hasWhiteScoreCp;
    int whiteScoreCp;
    bool hasWhiteMate;
    int whiteMate;
    uint64_t nodes;
    uint64_t nps;
    int64_t timeMs;
    std::vector<std::string> pv;
    bool capture;
    bool castle;
    bool promotion;

    EngineInfo()
        : valid(false),
          depth(0),
          hasScoreCp(false),
          scoreCp(0),
          hasMate(false),
          mate(0),
          hasWhiteScoreCp(false),
          whiteScoreCp(0),
          hasWhiteMate(false),
          whiteMate(0),
          nodes(0),
          nps(0),
          timeMs(0),
          capture(false),
          castle(false),
          promotion(false) {}
};

struct Session {
    Position pos;
    Searcher searcher;
    std::string baseFen;
    std::vector<HistoryEntry> history;
    std::string lastMove;
    EngineInfo lastEngine;
    std::string responseBuffer;
    bool initialized;

    Session() : searcher(8), baseFen(START_FEN), initialized(false) {}

    void ensureInit() {
        if (!initialized) {
            pos.setStartPos();
            baseFen = pos.toFEN();
            searcher.clear();
            history.clear();
            lastMove.clear();
            lastEngine = EngineInfo();
            initialized = true;
        }
    }
};

Session &session() {
    static Session s;
    s.ensureInit();
    return s;
}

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

std::string trim(const char *raw) {
    if (raw == nullptr) {
        return "";
    }
    std::string s(raw);
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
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

void writeStateObject(std::ostringstream &oss, Position &pos) {
    GameStatus st = pos.gameStatus();
    bool checked = pos.inCheck(pos.sideToMove());
    int sideEval = eval::evaluate(pos);
    int whiteEval = (pos.sideToMove() == WHITE) ? sideEval : -sideEval;

    MoveList legal;
    pos.generateLegalMoves(legal);

    oss << "{\"fen\":\"" << jsonEscape(pos.toFEN())
        << "\",\"side\":\"" << (pos.sideToMove() == WHITE ? "w" : "b")
        << "\",\"status\":\"" << statusToString(st)
        << "\",\"inCheck\":" << (checked ? "true" : "false")
        << ",\"checkSquare\":";
    if (checked) {
        oss << "\"" << squareToString(pos.kingSquare(pos.sideToMove())) << "\"";
    } else {
        oss << "null";
    }
    oss << ",\"eval\":" << whiteEval
        << ",\"halfmove\":" << pos.halfmoveClock()
        << ",\"fullmove\":" << pos.fullmoveNumber()
        << ",\"legalMoves\":[";
    for (int i = 0; i < legal.count; ++i) {
        if (i > 0) {
            oss << ',';
        }
        oss << "\"" << legal.moves[i].toUCI() << "\"";
    }
    oss << "]}";
}

void writeHistoryArray(std::ostringstream &oss, const std::vector<HistoryEntry> &history) {
    oss << '[';
    for (size_t i = 0; i < history.size(); ++i) {
        if (i > 0) {
            oss << ',';
        }
        const HistoryEntry &h = history[i];
        oss << "{\"uci\":\"" << jsonEscape(h.uci)
            << "\",\"san\":\"" << jsonEscape(h.san)
            << "\",\"capture\":" << (h.capture ? "true" : "false")
            << ",\"castle\":" << (h.castle ? "true" : "false")
            << ",\"promotion\":" << (h.promotion ? "true" : "false")
            << '}';
    }
    oss << ']';
}

void writeEngineObject(std::ostringstream &oss, const EngineInfo &info) {
    if (!info.valid) {
        oss << "null";
        return;
    }
    oss << "{\"bestMove\":\"" << jsonEscape(info.bestMove) << "\",\"san\":";
    if (info.san.empty()) {
        oss << "null";
    } else {
        oss << "\"" << jsonEscape(info.san) << "\"";
    }
    oss << ",\"depth\":" << info.depth << ",\"scoreCp\":";
    if (info.hasScoreCp) {
        oss << info.scoreCp;
    } else {
        oss << "null";
    }
    oss << ",\"mate\":";
    if (info.hasMate) {
        oss << info.mate;
    } else {
        oss << "null";
    }
    oss << ",\"whiteScoreCp\":";
    if (info.hasWhiteScoreCp) {
        oss << info.whiteScoreCp;
    } else {
        oss << "null";
    }
    oss << ",\"whiteMate\":";
    if (info.hasWhiteMate) {
        oss << info.whiteMate;
    } else {
        oss << "null";
    }
    oss << ",\"nodes\":" << info.nodes
        << ",\"nps\":" << info.nps
        << ",\"time\":" << info.timeMs
        << ",\"pv\":[";
    for (size_t i = 0; i < info.pv.size(); ++i) {
        if (i > 0) {
            oss << ',';
        }
        oss << "\"" << jsonEscape(info.pv[i]) << "\"";
    }
    oss << "],\"capture\":" << (info.capture ? "true" : "false")
        << ",\"castle\":" << (info.castle ? "true" : "false")
        << ",\"promotion\":" << (info.promotion ? "true" : "false")
        << '}';
}

void writeSnapshotFields(std::ostringstream &oss, Session &s) {
    oss << ",\"state\":";
    writeStateObject(oss, s.pos);
    oss << ",\"baseFen\":\"" << jsonEscape(s.baseFen) << "\"";
    oss << ",\"history\":";
    writeHistoryArray(oss, s.history);
    oss << ",\"lastMove\":";
    if (s.lastMove.empty()) {
        oss << "null";
    } else {
        oss << "\"" << jsonEscape(s.lastMove) << "\"";
    }
    oss << ",\"lastEngine\":";
    writeEngineObject(oss, s.lastEngine);
}

const char *storeAndReturn(Session &s, const std::string &json) {
    s.responseBuffer = json;
    return s.responseBuffer.c_str();
}

} // namespace

extern "C" {

CHESS_WASM_EXPORT
const char *chess_init() {
    Session &s = session();
    s.pos.setStartPos();
    s.baseFen = s.pos.toFEN();
    s.searcher.clear();
    s.history.clear();
    s.lastMove.clear();
    s.lastEngine = EngineInfo();

    std::ostringstream oss;
    oss << "{\"ok\":true";
    writeSnapshotFields(oss, s);
    oss << '}';
    return storeAndReturn(s, oss.str());
}

CHESS_WASM_EXPORT
const char *chess_get_state() {
    Session &s = session();
    std::ostringstream oss;
    oss << "{\"ok\":true";
    writeSnapshotFields(oss, s);
    oss << '}';
    return storeAndReturn(s, oss.str());
}

CHESS_WASM_EXPORT
const char *chess_new_game(const char *fenRaw) {
    Session &s = session();
    std::string fen = trim(fenRaw);

    if (fen.empty()) {
        return chess_init();
    }

    std::string err;
    if (!s.pos.loadFEN(fen, &err)) {
        std::ostringstream oss;
        oss << "{\"ok\":false,\"error\":\"" << jsonEscape(err) << "\"}";
        return storeAndReturn(s, oss.str());
    }

    s.baseFen = s.pos.toFEN();
    s.searcher.clear();
    s.history.clear();
    s.lastMove.clear();
    s.lastEngine = EngineInfo();

    std::ostringstream oss;
    oss << "{\"ok\":true";
    writeSnapshotFields(oss, s);
    oss << '}';
    return storeAndReturn(s, oss.str());
}

CHESS_WASM_EXPORT
const char *chess_make_move(const char *uciRaw) {
    Session &s = session();
    std::string uci = trim(uciRaw);

    Move m;
    std::string err;
    if (!s.pos.parseUCIMove(uci, m, false, &err)) {
        std::ostringstream oss;
        oss << "{\"ok\":false,\"error\":\"" << jsonEscape(err) << "\"";
        writeSnapshotFields(oss, s);
        oss << '}';
        return storeAndReturn(s, oss.str());
    }

    HistoryEntry entry;
    entry.move = m;
    entry.uci = m.toUCI();
    entry.san = s.pos.toSAN(m);
    entry.capture = m.isCapture();
    entry.castle = m.isCastle();
    entry.promotion = m.isPromotion();

    s.pos.makeMove(m);
    s.history.push_back(entry);
    s.lastMove = entry.uci;
    s.lastEngine = EngineInfo();

    std::ostringstream oss;
    oss << "{\"ok\":true,\"move\":{\"uci\":\"" << jsonEscape(entry.uci)
        << "\",\"san\":\"" << jsonEscape(entry.san)
        << "\",\"capture\":" << (entry.capture ? "true" : "false")
        << ",\"castle\":" << (entry.castle ? "true" : "false")
        << ",\"promotion\":" << (entry.promotion ? "true" : "false")
        << '}';
    writeSnapshotFields(oss, s);
    oss << '}';
    return storeAndReturn(s, oss.str());
}

CHESS_WASM_EXPORT
const char *chess_undo(int count) {
    Session &s = session();
    if (count < 1) {
        count = 1;
    }
    if (count > 2) {
        count = 2;
    }

    size_t popCount = static_cast<size_t>(count);
    if (popCount > s.history.size()) {
        popCount = s.history.size();
    }
    for (size_t i = 0; i < popCount; ++i) {
        s.history.pop_back();
    }

    // Rebuild exact repetition and 50-move history from baseFen.
    s.pos.loadFEN(s.baseFen);
    for (size_t i = 0; i < s.history.size(); ++i) {
        s.pos.makeMove(s.history[i].move);
    }

    s.lastMove = s.history.empty() ? "" : s.history.back().uci;
    s.lastEngine = EngineInfo();

    std::ostringstream oss;
    oss << "{\"ok\":true,\"undone\":" << popCount;
    writeSnapshotFields(oss, s);
    oss << '}';
    return storeAndReturn(s, oss.str());
}

CHESS_WASM_EXPORT
const char *chess_search(int depth, int movetimeMs, int applyMove) {
    Session &s = session();
    if (depth < 1) {
        depth = 1;
    }
    if (depth > 10) {
        depth = 10;
    }
    if (movetimeMs < 0) {
        movetimeMs = 0;
    }
    if (movetimeMs > 15000) {
        movetimeMs = 15000;
    }

    MoveList legal;
    s.pos.generateLegalMoves(legal);
    if (legal.empty()) {
        std::ostringstream oss;
        oss << "{\"ok\":false,\"error\":\"No legal moves available.\"";
        writeSnapshotFields(oss, s);
        oss << '}';
        return storeAndReturn(s, oss.str());
    }

    int sideSign = (s.pos.sideToMove() == WHITE) ? 1 : -1;

    SearchLimits limits;
    limits.maxDepth = depth;
    limits.moveTimeMs = movetimeMs;
    SearchResult res = s.searcher.search(s.pos, limits, nullptr);

    EngineInfo info;
    info.valid = true;
    info.bestMove = res.bestMove.toUCI();
    info.depth = res.depth;
    info.nodes = res.nodes;
    info.timeMs = res.elapsedMs;
    info.nps = (res.elapsedMs > 0)
                   ? (res.nodes * 1000ULL / static_cast<uint64_t>(res.elapsedMs))
                   : res.nodes;
    for (size_t i = 0; i < res.pv.size(); ++i) {
        info.pv.push_back(res.pv[i].toUCI());
    }

    if (res.score > MATE_THRESHOLD) {
        int matePlies = MATE_SCORE - res.score;
        int mateMoves = (matePlies + 1) / 2;
        info.hasMate = true;
        info.mate = mateMoves;
        info.hasWhiteMate = true;
        info.whiteMate = mateMoves * sideSign;
    } else if (res.score < -MATE_THRESHOLD) {
        int matePlies = MATE_SCORE + res.score;
        int mateMoves = (matePlies + 1) / 2;
        info.hasMate = true;
        info.mate = -mateMoves;
        info.hasWhiteMate = true;
        info.whiteMate = -mateMoves * sideSign;
    } else {
        info.hasScoreCp = true;
        info.scoreCp = res.score;
        info.hasWhiteScoreCp = true;
        info.whiteScoreCp = res.score * sideSign;
    }

    if (applyMove != 0 && !res.bestMove.isNull()) {
        HistoryEntry entry;
        entry.move = res.bestMove;
        entry.uci = res.bestMove.toUCI();
        entry.san = s.pos.toSAN(res.bestMove);
        entry.capture = res.bestMove.isCapture();
        entry.castle = res.bestMove.isCastle();
        entry.promotion = res.bestMove.isPromotion();

        s.pos.makeMove(res.bestMove);
        s.history.push_back(entry);
        s.lastMove = entry.uci;

        info.san = entry.san;
        info.capture = entry.capture;
        info.castle = entry.castle;
        info.promotion = entry.promotion;
    }

    s.lastEngine = info;

    std::ostringstream oss;
    oss << "{\"ok\":true,\"engine\":";
    writeEngineObject(oss, info);
    writeSnapshotFields(oss, s);
    oss << '}';
    return storeAndReturn(s, oss.str());
}

} // extern "C"
