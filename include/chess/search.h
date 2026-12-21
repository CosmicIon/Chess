#ifndef CHESS_SEARCH_H
#define CHESS_SEARCH_H

#include "chess/position.h"
#include "chess/types.h"
#include <cstdint>
#include <iosfwd>
#include <vector>

namespace chess {

const int INF_SCORE = 32000;
const int MATE_SCORE = 30000;
const int MATE_THRESHOLD = 29000;
const int MAX_PLY = 128;

enum TTFlag : uint8_t {
    TT_NONE = 0,
    TT_EXACT = 1,
    TT_LOWER = 2,
    TT_UPPER = 3
};

struct TTEntry {
    uint64_t key;
    Move bestMove;
    int16_t score;
    int8_t depth;
    uint8_t flag;

    TTEntry() : key(0), bestMove(), score(0), depth(-1), flag(TT_NONE) {}
};

struct SearchLimits {
    int maxDepth;
    int64_t moveTimeMs; // 0 = no time limit
    uint64_t maxNodes;  // 0 = no node limit

    SearchLimits() : maxDepth(6), moveTimeMs(0), maxNodes(0) {}
};

struct SearchResult {
    Move bestMove;
    int score;
    int depth;
    uint64_t nodes;
    int64_t elapsedMs;
    std::vector<Move> pv;

    SearchResult() : bestMove(), score(0), depth(0), nodes(0), elapsedMs(0) {}
};

class Searcher {
public:
    explicit Searcher(size_t hashSizeMB = 16);

    void setHashSize(size_t hashSizeMB);
    void clear();

    SearchResult search(Position &pos, const SearchLimits &limits, std::ostream *infoOut = nullptr);

private:
    int negamax(Position &pos, int depth, int alpha, int beta, int ply);
    int quiescence(Position &pos, int alpha, int beta, int ply);
    void orderMoves(const Position &pos, MoveList &list, int *scores, const Move &ttMove, int ply) const;
    int scoreMove(const Position &pos, const Move &move, const Move &ttMove, int ply) const;
    std::vector<Move> extractPV(Position &pos, int maxLen) const;
    void checkLimits();

    TTEntry &probeSlot(uint64_t key) { return table_[key & (table_.size() - 1)]; }
    const TTEntry &probeSlot(uint64_t key) const { return table_[key & (table_.size() - 1)]; }

    static int scoreToTT(int score, int ply);
    static int scoreFromTT(int score, int ply);

    std::vector<TTEntry> table_;
    Move killers_[MAX_PLY][2];
    int history_[2][SQUARE_NB][SQUARE_NB];

    uint64_t nodes_;
    uint64_t maxNodes_;
    int64_t moveTimeMs_;
    int64_t startTimeMs_;
    bool stopped_;
};

} // namespace chess

#endif
