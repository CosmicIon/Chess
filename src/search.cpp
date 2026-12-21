#include "chess/search.h"
#include "chess/eval.h"
#include <algorithm>
#include <chrono>
#include <ostream>

namespace chess {

namespace {

const int kMvvValue[PIECE_TYPE_NB] = {0, 100, 320, 330, 500, 900, 20000};

int64_t nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

size_t computeTableEntries(size_t hashSizeMB) {
    if (hashSizeMB < 1) {
        hashSizeMB = 1;
    }
    if (hashSizeMB > 256) {
        hashSizeMB = 256;
    }
    size_t targetBytes = hashSizeMB * 1024ULL * 1024ULL;
    size_t rawEntries = targetBytes / sizeof(TTEntry);
    size_t powerOfTwo = 1;
    while ((powerOfTwo << 1) <= rawEntries) {
        powerOfTwo <<= 1;
    }
    return powerOfTwo;
}

} // namespace

Searcher::Searcher(size_t hashSizeMB)
    : nodes_(0),
      maxNodes_(0),
      moveTimeMs_(0),
      startTimeMs_(0),
      stopped_(false) {
    setHashSize(hashSizeMB);
    clear();
}

void Searcher::setHashSize(size_t hashSizeMB) {
    table_.assign(computeTableEntries(hashSizeMB), TTEntry());
}

void Searcher::clear() {
    std::fill(table_.begin(), table_.end(), TTEntry());
    for (int ply = 0; ply < MAX_PLY; ++ply) {
        killers_[ply][0] = Move();
        killers_[ply][1] = Move();
    }
    for (int c = 0; c < 2; ++c) {
        for (int from = 0; from < SQUARE_NB; ++from) {
            for (int to = 0; to < SQUARE_NB; ++to) {
                history_[c][from][to] = 0;
            }
        }
    }
}

int Searcher::scoreToTT(int score, int ply) {
    if (score > MATE_THRESHOLD) {
        return score + ply;
    }
    if (score < -MATE_THRESHOLD) {
        return score - ply;
    }
    return score;
}

int Searcher::scoreFromTT(int score, int ply) {
    if (score > MATE_THRESHOLD) {
        return score - ply;
    }
    if (score < -MATE_THRESHOLD) {
        return score + ply;
    }
    return score;
}

void Searcher::checkLimits() {
    if (maxNodes_ > 0 && nodes_ >= maxNodes_) {
        stopped_ = true;
        return;
    }
    if (moveTimeMs_ > 0 && (nowMs() - startTimeMs_) >= moveTimeMs_) {
        stopped_ = true;
    }
}

int Searcher::scoreMove(const Position &pos, const Move &move, const Move &ttMove, int ply) const {
    if (!ttMove.isNull() && move == ttMove) {
        return 1000000;
    }

    int score = 0;
    if (move.isCapture()) {
        PieceType victim = move.isEnPassant() ? PAWN : pieceType(pos.pieceOn(move.to));
        PieceType attacker = pieceType(pos.pieceOn(move.from));
        score += 100000 + kMvvValue[victim] * 10 - kMvvValue[attacker];
    }
    if (move.isPromotion()) {
        score += 90000 + kMvvValue[move.promotionType()];
    }
    if (!move.isCapture() && !move.isPromotion()) {
        if (ply < MAX_PLY) {
            if (!killers_[ply][0].isNull() && move == killers_[ply][0]) {
                return 80000;
            }
            if (!killers_[ply][1].isNull() && move == killers_[ply][1]) {
                return 70000;
            }
        }
        score += history_[pos.sideToMove()][move.from][move.to];
    }
    return score;
}

void Searcher::orderMoves(const Position &pos, MoveList &list, int *scores,
                          const Move &ttMove, int ply) const {
    for (int i = 0; i < list.count; ++i) {
        scores[i] = scoreMove(pos, list.moves[i], ttMove, ply);
    }
    for (int i = 1; i < list.count; ++i) {
        Move m = list.moves[i];
        int s = scores[i];
        int j = i - 1;
        while (j >= 0 && scores[j] < s) {
            list.moves[j + 1] = list.moves[j];
            scores[j + 1] = scores[j];
            --j;
        }
        list.moves[j + 1] = m;
        scores[j + 1] = s;
    }
}

int Searcher::quiescence(Position &pos, int alpha, int beta, int ply) {
    if ((nodes_ & 2047ULL) == 0ULL) {
        checkLimits();
    }
    if (stopped_) {
        return 0;
    }
    ++nodes_;

    if (ply >= MAX_PLY - 1) {
        return eval::evaluate(pos);
    }

    int standPat = eval::evaluate(pos);
    if (standPat >= beta) {
        return beta;
    }
    if (standPat > alpha) {
        alpha = standPat;
    }

    MoveList pseudo;
    pos.generatePseudoLegalMoves(pseudo, true);
    int scores[MoveList::MAX_MOVES];
    orderMoves(pos, pseudo, scores, Move(), ply);

    Color us = pos.sideToMove();
    for (int i = 0; i < pseudo.count; ++i) {
        pos.makeMove(pseudo.moves[i]);
        if (pos.inCheck(us)) {
            pos.unmakeMove();
            continue;
        }
        int score = -quiescence(pos, -beta, -alpha, ply + 1);
        pos.unmakeMove();

        if (stopped_) {
            return 0;
        }
        if (score >= beta) {
            return beta;
        }
        if (score > alpha) {
            alpha = score;
        }
    }
    return alpha;
}

int Searcher::negamax(Position &pos, int depth, int alpha, int beta, int ply) {
    if ((nodes_ & 2047ULL) == 0ULL) {
        checkLimits();
    }
    if (stopped_) {
        return 0;
    }

    if (ply > 0 && (pos.isInsufficientMaterial() || pos.isRepetition(2))) {
        return 0;
    }

    if (depth <= 0 || ply >= MAX_PLY - 1) {
        return quiescence(pos, alpha, beta, ply);
    }

    ++nodes_;

    int origAlpha = alpha;
    uint64_t key = pos.hash();
    TTEntry &entry = probeSlot(key);
    Move ttMove;

    if (entry.key == key && entry.flag != TT_NONE) {
        ttMove = entry.bestMove;
        if (ply > 0 && entry.depth >= depth) {
            int ttScore = scoreFromTT(entry.score, ply);
            if (entry.flag == TT_EXACT) {
                return ttScore;
            }
            if (entry.flag == TT_LOWER && ttScore >= beta) {
                return ttScore;
            }
            if (entry.flag == TT_UPPER && ttScore <= alpha) {
                return ttScore;
            }
        }
    }

    MoveList pseudo;
    pos.generatePseudoLegalMoves(pseudo, false);
    int scores[MoveList::MAX_MOVES];
    orderMoves(pos, pseudo, scores, ttMove, ply);

    Color us = pos.sideToMove();
    int legalCount = 0;
    int bestScore = -INF_SCORE;
    Move bestMove;

    for (int i = 0; i < pseudo.count; ++i) {
        const Move &m = pseudo.moves[i];
        pos.makeMove(m);
        if (pos.inCheck(us)) {
            pos.unmakeMove();
            continue;
        }
        ++legalCount;

        int score = -negamax(pos, depth - 1, -beta, -alpha, ply + 1);
        pos.unmakeMove();

        if (stopped_) {
            return 0;
        }

        if (score > bestScore) {
            bestScore = score;
            bestMove = m;
            if (score > alpha) {
                alpha = score;
                if (alpha >= beta) {
                    if (!m.isCapture() && !m.isPromotion() && ply < MAX_PLY) {
                        if (killers_[ply][0] != m) {
                            killers_[ply][1] = killers_[ply][0];
                            killers_[ply][0] = m;
                        }
                        int &hist = history_[us][m.from][m.to];
                        hist += depth * depth;
                        if (hist > 60000) {
                            hist = 60000;
                        }
                    }
                    break;
                }
            }
        }
    }

    if (legalCount == 0) {
        if (pos.inCheck(us)) {
            return -MATE_SCORE + ply;
        }
        return 0;
    }

    // Checkmate overrides the 50-move rule, so check it only after confirming legal moves exist.
    if (ply > 0 && pos.isFiftyMoveDraw()) {
        return 0;
    }

    uint8_t flag = TT_EXACT;
    if (bestScore <= origAlpha) {
        flag = TT_UPPER;
    } else if (bestScore >= beta) {
        flag = TT_LOWER;
    }

    if (entry.key != key || entry.depth <= depth || flag == TT_EXACT) {
        entry.key = key;
        entry.bestMove = bestMove;
        entry.score = static_cast<int16_t>(scoreToTT(bestScore, ply));
        entry.depth = static_cast<int8_t>(depth);
        entry.flag = flag;
    }

    return bestScore;
}

std::vector<Move> Searcher::extractPV(Position &pos, int maxLen) const {
    std::vector<Move> pv;
    std::vector<uint64_t> seenHashes;
    int made = 0;

    for (int i = 0; i < maxLen; ++i) {
        uint64_t key = pos.hash();
        if (std::find(seenHashes.begin(), seenHashes.end(), key) != seenHashes.end()) {
            break;
        }
        seenHashes.push_back(key);

        const TTEntry &entry = probeSlot(key);
        if (entry.key != key || entry.flag == TT_NONE || entry.bestMove.isNull()) {
            break;
        }

        MoveList legal;
        pos.generateLegalMoves(legal);
        bool valid = false;
        for (int j = 0; j < legal.count; ++j) {
            if (legal.moves[j] == entry.bestMove) {
                valid = true;
                break;
            }
        }
        if (!valid) {
            break;
        }

        pv.push_back(entry.bestMove);
        pos.makeMove(entry.bestMove);
        ++made;
    }

    for (int i = 0; i < made; ++i) {
        pos.unmakeMove();
    }
    return pv;
}

SearchResult Searcher::search(Position &pos, const SearchLimits &limits, std::ostream *infoOut) {
    SearchResult result;
    MoveList legal;
    pos.generateLegalMoves(legal);
    if (legal.empty()) {
        return result;
    }

    nodes_ = 0;
    maxNodes_ = limits.maxNodes;
    moveTimeMs_ = limits.moveTimeMs;
    startTimeMs_ = nowMs();
    stopped_ = false;

    for (int ply = 0; ply < MAX_PLY; ++ply) {
        killers_[ply][0] = Move();
        killers_[ply][1] = Move();
    }

    int targetDepth = limits.maxDepth;
    if (targetDepth < 1) {
        targetDepth = 1;
    }
    if (targetDepth >= MAX_PLY) {
        targetDepth = MAX_PLY - 1;
    }

    result.bestMove = legal.moves[0];

    for (int d = 1; d <= targetDepth; ++d) {
        int score = negamax(pos, d, -INF_SCORE, INF_SCORE, 0);
        if (stopped_) {
            break;
        }

        int64_t elapsed = nowMs() - startTimeMs_;
        uint64_t nps = (elapsed > 0) ? (nodes_ * 1000ULL / static_cast<uint64_t>(elapsed)) : nodes_;
        std::vector<Move> pv = extractPV(pos, d + 4);

        if (!pv.empty()) {
            result.bestMove = pv[0];
        } else {
            const TTEntry &rootEntry = probeSlot(pos.hash());
            if (rootEntry.key == pos.hash() && !rootEntry.bestMove.isNull()) {
                result.bestMove = rootEntry.bestMove;
            }
        }
        result.score = score;
        result.depth = d;
        result.nodes = nodes_;
        result.elapsedMs = elapsed;
        result.pv = pv;

        if (infoOut != nullptr) {
            *infoOut << "info depth " << d;
            if (score > MATE_THRESHOLD) {
                int matePlies = MATE_SCORE - score;
                int mateMoves = (matePlies + 1) / 2;
                *infoOut << " score mate " << mateMoves;
            } else if (score < -MATE_THRESHOLD) {
                int matePlies = MATE_SCORE + score;
                int mateMoves = (matePlies + 1) / 2;
                *infoOut << " score mate -" << mateMoves;
            } else {
                *infoOut << " score cp " << score;
            }
            *infoOut << " nodes " << nodes_
                     << " nps " << nps
                     << " time " << elapsed;
            if (!pv.empty()) {
                *infoOut << " pv";
                for (size_t i = 0; i < pv.size(); ++i) {
                    *infoOut << ' ' << pv[i].toUCI();
                }
            }
            *infoOut << '\n';
            infoOut->flush();
        }

        // Stop early once a forced mate is proven at the current depth.
        if (score > MATE_THRESHOLD || score < -MATE_THRESHOLD) {
            break;
        }
    }

    if (result.elapsedMs == 0) {
        result.elapsedMs = nowMs() - startTimeMs_;
    }
    if (result.nodes == 0) {
        result.nodes = nodes_;
    }
    return result;
}

} // namespace chess
