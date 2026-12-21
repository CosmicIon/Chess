#include "chess/position.h"
#include "chess/zobrist.h"
#include <cctype>
#include <cstdlib>
#include <ostream>
#include <sstream>

namespace chess {

namespace {

int kCastleMask[SQUARE_NB];
bool kCastleMaskInitialized = false;

void initCastleMask() {
    if (kCastleMaskInitialized) {
        return;
    }
    for (int sq = 0; sq < SQUARE_NB; ++sq) {
        kCastleMask[sq] = CR_ALL;
    }
    kCastleMask[SQ_A1] = ~CR_WQ;
    kCastleMask[SQ_E1] = ~(CR_WK | CR_WQ);
    kCastleMask[SQ_H1] = ~CR_WK;
    kCastleMask[SQ_A8] = ~CR_BQ;
    kCastleMask[SQ_E8] = ~(CR_BK | CR_BQ);
    kCastleMask[SQ_H8] = ~CR_BK;
    kCastleMaskInitialized = true;
}

void ensureEngineTablesInitialized() {
    bb::init();
    zobrist::init();
    initCastleMask();
}

bool parseNonNegativeInt(const std::string &token, int &out) {
    if (token.empty()) {
        return false;
    }
    long value = 0;
    for (size_t i = 0; i < token.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(token[i]))) {
            return false;
        }
        value = value * 10 + (token[i] - '0');
        if (value > 1000000) {
            return false;
        }
    }
    out = static_cast<int>(value);
    return true;
}

void pushPawnMoves(MoveList &list, Square from, Square to, uint8_t flags, int promoRank) {
    if (squareRank(to) == promoRank) {
        list.push(Move(from, to, QUEEN, flags));
        list.push(Move(from, to, ROOK, flags));
        list.push(Move(from, to, BISHOP, flags));
        list.push(Move(from, to, KNIGHT, flags));
    } else {
        list.push(Move(from, to, NO_PIECE_TYPE, flags));
    }
}

void setError(std::string *error, const std::string &msg) {
    if (error != nullptr) {
        *error = msg;
    }
}

} // namespace

Position::Position() {
    ensureEngineTablesInitialized();
    clear();
}

void Position::clear() {
    for (int sq = 0; sq < SQUARE_NB; ++sq) {
        board_[sq] = EMPTY;
    }
    for (int p = 0; p < PIECE_NB; ++p) {
        pieceBB_[p] = 0ULL;
    }
    colorBB_[WHITE] = 0ULL;
    colorBB_[BLACK] = 0ULL;
    occupied_ = 0ULL;
    kingSq_[WHITE] = SQ_NONE;
    kingSq_[BLACK] = SQ_NONE;
    sideToMove_ = WHITE;
    castlingRights_ = CR_NONE;
    epSquare_ = SQ_NONE;
    halfmoveClock_ = 0;
    fullmoveNumber_ = 1;
    hash_ = 0ULL;
    history_.clear();
}

void Position::putPiece(Piece p, Square sq) {
    Bitboard mask = bb::squareBB(sq);
    board_[sq] = p;
    pieceBB_[p] |= mask;
    colorBB_[pieceColor(p)] |= mask;
    occupied_ |= mask;
    hash_ ^= zobrist::pieceKeys[p][sq];
    if (pieceType(p) == KING) {
        kingSq_[pieceColor(p)] = sq;
    }
}

void Position::removePiece(Square sq) {
    Piece p = board_[sq];
    if (p == EMPTY) {
        return;
    }
    Bitboard mask = bb::squareBB(sq);
    board_[sq] = EMPTY;
    pieceBB_[p] ^= mask;
    colorBB_[pieceColor(p)] ^= mask;
    occupied_ ^= mask;
    hash_ ^= zobrist::pieceKeys[p][sq];
    if (pieceType(p) == KING) {
        kingSq_[pieceColor(p)] = SQ_NONE;
    }
}

void Position::movePiece(Square from, Square to) {
    Piece p = board_[from];
    Bitboard fromTo = bb::squareBB(from) | bb::squareBB(to);
    board_[from] = EMPTY;
    board_[to] = p;
    pieceBB_[p] ^= fromTo;
    colorBB_[pieceColor(p)] ^= fromTo;
    occupied_ ^= fromTo;
    hash_ ^= zobrist::pieceKeys[p][from] ^ zobrist::pieceKeys[p][to];
    if (pieceType(p) == KING) {
        kingSq_[pieceColor(p)] = to;
    }
}

bool Position::hasEnPassantCapturer(Square epSq, Color capturerColor) const {
    if (!isValidSquare(epSq)) {
        return false;
    }
    int attackerRank = squareRank(epSq) + (capturerColor == WHITE ? -1 : 1);
    int epFile = squareFile(epSq);
    if (attackerRank < 0 || attackerRank > 7) {
        return false;
    }
    Piece attackerPawn = makePiece(capturerColor, PAWN);
    if (epFile > 0 && board_[makeSquare(attackerRank, epFile - 1)] == attackerPawn) {
        return true;
    }
    if (epFile < 7 && board_[makeSquare(attackerRank, epFile + 1)] == attackerPawn) {
        return true;
    }
    return false;
}

uint64_t Position::activeEpHash() const {
    if (epSquare_ == SQ_NONE) {
        return 0ULL;
    }
    if (!hasEnPassantCapturer(epSquare_, sideToMove_)) {
        return 0ULL;
    }
    return zobrist::epFileKeys[squareFile(epSquare_)];
}

uint64_t Position::computeHash() const {
    uint64_t h = 0ULL;
    for (Square sq = 0; sq < SQUARE_NB; ++sq) {
        Piece p = board_[sq];
        if (p != EMPTY) {
            h ^= zobrist::pieceKeys[p][sq];
        }
    }
    h ^= zobrist::castlingKeys[castlingRights_ & CR_ALL];
    if (sideToMove_ == BLACK) {
        h ^= zobrist::sideKey;
    }
    h ^= activeEpHash();
    return h;
}

void Position::setStartPos() {
    loadFEN(START_FEN);
}

bool Position::loadFEN(const std::string &fen, std::string *error) {
    ensureEngineTablesInitialized();

    std::istringstream iss(fen);
    std::string placement, active, castling, ep, halfStr, fullStr;
    if (!(iss >> placement >> active >> castling >> ep)) {
        setError(error, "Invalid FEN: expected at least 4 space-separated fields.");
        return false;
    }

    int halfmove = 0;
    int fullmove = 1;
    if (iss >> halfStr) {
        if (!parseNonNegativeInt(halfStr, halfmove)) {
            setError(error, "Invalid FEN: halfmove clock must be a non-negative integer.");
            return false;
        }
        if (iss >> fullStr) {
            if (!parseNonNegativeInt(fullStr, fullmove) || fullmove < 1) {
                setError(error, "Invalid FEN: fullmove number must be a positive integer.");
                return false;
            }
            std::string extra;
            if (iss >> extra) {
                setError(error, "Invalid FEN: unexpected trailing tokens.");
                return false;
            }
        }
    }

    Position tmp;
    int rank = 7;
    int file = 0;
    int whiteKings = 0;
    int blackKings = 0;

    for (size_t i = 0; i < placement.size(); ++i) {
        char c = placement[i];
        if (c == '/') {
            if (file != 8 || rank == 0) {
                setError(error, "Invalid FEN: malformed rank separator or rank width.");
                return false;
            }
            --rank;
            file = 0;
        } else if (c >= '1' && c <= '8') {
            file += (c - '0');
            if (file > 8) {
                setError(error, "Invalid FEN: rank exceeds 8 files.");
                return false;
            }
        } else {
            Piece p = charToPiece(c);
            if (p == EMPTY || file >= 8) {
                setError(error, "Invalid FEN: unrecognized piece character or rank overflow.");
                return false;
            }
            if (p == W_KING) ++whiteKings;
            if (p == B_KING) ++blackKings;
            tmp.putPiece(p, makeSquare(rank, file));
            ++file;
        }
    }

    if (rank != 0 || file != 8) {
        setError(error, "Invalid FEN: board must contain exactly 8 ranks of 8 squares.");
        return false;
    }
    if (whiteKings != 1 || blackKings != 1) {
        setError(error, "Invalid FEN: board must contain exactly one White king and one Black king.");
        return false;
    }

    if (active == "w") {
        tmp.sideToMove_ = WHITE;
    } else if (active == "b") {
        tmp.sideToMove_ = BLACK;
    } else {
        setError(error, "Invalid FEN: active color must be 'w' or 'b'.");
        return false;
    }

    int cr = CR_NONE;
    if (castling != "-") {
        for (size_t i = 0; i < castling.size(); ++i) {
            char c = castling[i];
            int bit = CR_NONE;
            switch (c) {
                case 'K': bit = CR_WK; break;
                case 'Q': bit = CR_WQ; break;
                case 'k': bit = CR_BK; break;
                case 'q': bit = CR_BQ; break;
                default:
                    setError(error, "Invalid FEN: invalid castling rights character.");
                    return false;
            }
            if (cr & bit) {
                setError(error, "Invalid FEN: duplicate castling rights character.");
                return false;
            }
            cr |= bit;
        }
    }
    tmp.castlingRights_ = cr;

    if (ep != "-") {
        Square epSq = stringToSquare(ep);
        if (epSq == SQ_NONE) {
            setError(error, "Invalid FEN: malformed en passant square.");
            return false;
        }
        int expectedRank = (tmp.sideToMove_ == WHITE) ? 5 : 2;
        if (squareRank(epSq) != expectedRank || tmp.board_[epSq] != EMPTY) {
            setError(error, "Invalid FEN: en passant square is invalid for active side.");
            return false;
        }
        tmp.epSquare_ = epSq;
    }

    tmp.halfmoveClock_ = halfmove;
    tmp.fullmoveNumber_ = fullmove;

    if (tmp.inCheck(opposite(tmp.sideToMove_))) {
        setError(error, "Invalid FEN: opponent king cannot be left in check.");
        return false;
    }

    tmp.hash_ = tmp.computeHash();
    *this = tmp;
    return true;
}

std::string Position::toFEN() const {
    std::ostringstream oss;
    for (int r = 7; r >= 0; --r) {
        int emptyRun = 0;
        for (int f = 0; f < 8; ++f) {
            Piece p = board_[makeSquare(r, f)];
            if (p == EMPTY) {
                ++emptyRun;
            } else {
                if (emptyRun > 0) {
                    oss << emptyRun;
                    emptyRun = 0;
                }
                oss << pieceToChar(p);
            }
        }
        if (emptyRun > 0) {
            oss << emptyRun;
        }
        if (r > 0) {
            oss << '/';
        }
    }

    oss << ' ' << (sideToMove_ == WHITE ? 'w' : 'b') << ' ';

    if (castlingRights_ == CR_NONE) {
        oss << '-';
    } else {
        if (castlingRights_ & CR_WK) oss << 'K';
        if (castlingRights_ & CR_WQ) oss << 'Q';
        if (castlingRights_ & CR_BK) oss << 'k';
        if (castlingRights_ & CR_BQ) oss << 'q';
    }

    oss << ' ' << (epSquare_ == SQ_NONE ? "-" : squareToString(epSquare_));
    oss << ' ' << halfmoveClock_ << ' ' << fullmoveNumber_;
    return oss.str();
}

std::string Position::toBoardString(bool includeCoords) const {
    std::ostringstream oss;
    if (includeCoords) {
        oss << "   _________________\n";
    }
    for (int r = 7; r >= 0; --r) {
        if (includeCoords) {
            oss << (r + 1) << " | ";
        }
        for (int f = 0; f < 8; ++f) {
            oss << pieceToChar(board_[makeSquare(r, f)]) << ' ';
        }
        if (includeCoords) {
            oss << '|';
        }
        oss << '\n';
    }
    if (includeCoords) {
        oss << "  |_________________|\n";
        oss << "    a b c d e f g h\n";
    }
    return oss.str();
}

bool Position::isSquareAttacked(Square sq, Color by) const {
    if (!isValidSquare(sq)) {
        return false;
    }

    // Check enemy pawns attacking sq (use opposite color's pawn attack mask from sq).
    if (bb::pawnAttacks[opposite(by)][sq] & pieceBB_[makePiece(by, PAWN)]) {
        return true;
    }
    if (bb::knightAttacks[sq] & pieceBB_[makePiece(by, KNIGHT)]) {
        return true;
    }
    if (bb::kingAttacks[sq] & pieceBB_[makePiece(by, KING)]) {
        return true;
    }

    Bitboard queens = pieceBB_[makePiece(by, QUEEN)];
    if (bb::bishopAttacks(sq, occupied_) & (pieceBB_[makePiece(by, BISHOP)] | queens)) {
        return true;
    }
    if (bb::rookAttacks(sq, occupied_) & (pieceBB_[makePiece(by, ROOK)] | queens)) {
        return true;
    }

    return false;
}

bool Position::inCheck(Color c) const {
    Square kSq = kingSq_[c];
    if (kSq == SQ_NONE) {
        return true;
    }
    return isSquareAttacked(kSq, opposite(c));
}

void Position::addCastlingMoves(MoveList &list) const {
    Color us = sideToMove_;
    Color them = opposite(us);
    int rank = (us == WHITE) ? 0 : 7;
    Square kingFrom = makeSquare(rank, 4);
    if (board_[kingFrom] != makePiece(us, KING)) {
        return;
    }
    if (isSquareAttacked(kingFrom, them)) {
        return;
    }

    int ksRight = (us == WHITE) ? CR_WK : CR_BK;
    int qsRight = (us == WHITE) ? CR_WQ : CR_BQ;
    Piece ownRook = makePiece(us, ROOK);

    // Kingside: e -> g, rook h -> f
    if ((castlingRights_ & ksRight) != 0 &&
        board_[makeSquare(rank, 7)] == ownRook &&
        board_[makeSquare(rank, 5)] == EMPTY &&
        board_[makeSquare(rank, 6)] == EMPTY &&
        !isSquareAttacked(makeSquare(rank, 5), them) &&
        !isSquareAttacked(makeSquare(rank, 6), them)) {
        list.push(Move(kingFrom, makeSquare(rank, 6), NO_PIECE_TYPE, MF_CASTLE_KING));
    }

    // Queenside: e -> c, rook a -> d
    if ((castlingRights_ & qsRight) != 0 &&
        board_[makeSquare(rank, 0)] == ownRook &&
        board_[makeSquare(rank, 1)] == EMPTY &&
        board_[makeSquare(rank, 2)] == EMPTY &&
        board_[makeSquare(rank, 3)] == EMPTY &&
        !isSquareAttacked(makeSquare(rank, 3), them) &&
        !isSquareAttacked(makeSquare(rank, 2), them)) {
        list.push(Move(kingFrom, makeSquare(rank, 2), NO_PIECE_TYPE, MF_CASTLE_QUEEN));
    }
}

void Position::generatePseudoLegalMoves(MoveList &list, bool capturesAndPromosOnly) const {
    list.clear();

    Color us = sideToMove_;
    Color them = opposite(us);
    Bitboard enemies = colorBB_[them];
    Bitboard targetMask = capturesAndPromosOnly ? enemies : ~colorBB_[us];

    // Pawns
    int pushDir = (us == WHITE) ? 8 : -8;
    int startRank = (us == WHITE) ? 1 : 6;
    int promoRank = (us == WHITE) ? 7 : 0;

    Bitboard pawns = pieceBB_[makePiece(us, PAWN)];
    while (pawns) {
        Square from = bb::popLsb(pawns);
        Square oneStep = from + pushDir;

        if (isValidSquare(oneStep) && board_[oneStep] == EMPTY) {
            bool isPromo = (squareRank(oneStep) == promoRank);
            if (!capturesAndPromosOnly || isPromo) {
                pushPawnMoves(list, from, oneStep, MF_NONE, promoRank);
            }
            if (!capturesAndPromosOnly && squareRank(from) == startRank) {
                Square twoStep = from + 2 * pushDir;
                if (board_[twoStep] == EMPTY) {
                    list.push(Move(from, twoStep, NO_PIECE_TYPE, MF_DOUBLE_PUSH));
                }
            }
        }

        Bitboard captures = bb::pawnAttacks[us][from] & enemies;
        while (captures) {
            Square to = bb::popLsb(captures);
            pushPawnMoves(list, from, to, MF_CAPTURE, promoRank);
        }

        if (epSquare_ != SQ_NONE && (bb::pawnAttacks[us][from] & bb::squareBB(epSquare_))) {
            list.push(Move(from, epSquare_, NO_PIECE_TYPE,
                           static_cast<uint8_t>(MF_CAPTURE | MF_EN_PASSANT)));
        }
    }

    // Knights
    Bitboard knights = pieceBB_[makePiece(us, KNIGHT)];
    while (knights) {
        Square from = bb::popLsb(knights);
        Bitboard attacks = bb::knightAttacks[from] & targetMask;
        while (attacks) {
            Square to = bb::popLsb(attacks);
            uint8_t flags = (enemies & bb::squareBB(to)) ? MF_CAPTURE : MF_NONE;
            list.push(Move(from, to, NO_PIECE_TYPE, flags));
        }
    }

    // Bishops
    Bitboard bishops = pieceBB_[makePiece(us, BISHOP)];
    while (bishops) {
        Square from = bb::popLsb(bishops);
        Bitboard attacks = bb::bishopAttacks(from, occupied_) & targetMask;
        while (attacks) {
            Square to = bb::popLsb(attacks);
            uint8_t flags = (enemies & bb::squareBB(to)) ? MF_CAPTURE : MF_NONE;
            list.push(Move(from, to, NO_PIECE_TYPE, flags));
        }
    }

    // Rooks
    Bitboard rooks = pieceBB_[makePiece(us, ROOK)];
    while (rooks) {
        Square from = bb::popLsb(rooks);
        Bitboard attacks = bb::rookAttacks(from, occupied_) & targetMask;
        while (attacks) {
            Square to = bb::popLsb(attacks);
            uint8_t flags = (enemies & bb::squareBB(to)) ? MF_CAPTURE : MF_NONE;
            list.push(Move(from, to, NO_PIECE_TYPE, flags));
        }
    }

    // Queens
    Bitboard queens = pieceBB_[makePiece(us, QUEEN)];
    while (queens) {
        Square from = bb::popLsb(queens);
        Bitboard attacks = bb::queenAttacks(from, occupied_) & targetMask;
        while (attacks) {
            Square to = bb::popLsb(attacks);
            uint8_t flags = (enemies & bb::squareBB(to)) ? MF_CAPTURE : MF_NONE;
            list.push(Move(from, to, NO_PIECE_TYPE, flags));
        }
    }

    // King
    Square kSq = kingSq_[us];
    if (kSq != SQ_NONE) {
        Bitboard attacks = bb::kingAttacks[kSq] & targetMask;
        while (attacks) {
            Square to = bb::popLsb(attacks);
            uint8_t flags = (enemies & bb::squareBB(to)) ? MF_CAPTURE : MF_NONE;
            list.push(Move(kSq, to, NO_PIECE_TYPE, flags));
        }
        if (!capturesAndPromosOnly) {
            addCastlingMoves(list);
        }
    }
}

void Position::generateLegalMoves(MoveList &list) {
    MoveList pseudo;
    generatePseudoLegalMoves(pseudo, false);

    Color us = sideToMove_;
    list.clear();
    for (int i = 0; i < pseudo.count; ++i) {
        makeMove(pseudo.moves[i]);
        if (!inCheck(us)) {
            list.push(pseudo.moves[i]);
        }
        unmakeMove();
    }
}

void Position::makeMove(const Move &move) {
    Color us = sideToMove_;
    Color them = opposite(us);
    Square from = move.from;
    Square to = move.to;
    Piece moving = board_[from];

    StateInfo st;
    st.hash = hash_;
    st.castlingRights = castlingRights_;
    st.epSquare = epSquare_;
    st.halfmoveClock = halfmoveClock_;
    st.lastMove = move;
    st.capturedPiece = EMPTY;

    hash_ ^= activeEpHash();
    hash_ ^= zobrist::castlingKeys[castlingRights_ & CR_ALL];

    if (move.isEnPassant()) {
        Square epVictim = makeSquare(squareRank(from), squareFile(to));
        st.capturedPiece = board_[epVictim];
        removePiece(epVictim);
    } else if (board_[to] != EMPTY) {
        st.capturedPiece = board_[to];
        removePiece(to);
    }

    movePiece(from, to);

    if (move.isPromotion()) {
        removePiece(to);
        putPiece(makePiece(us, move.promotionType()), to);
    } else if (move.isCastle()) {
        int rank = squareRank(from);
        if (move.flags & MF_CASTLE_KING) {
            movePiece(makeSquare(rank, 7), makeSquare(rank, 5));
        } else {
            movePiece(makeSquare(rank, 0), makeSquare(rank, 3));
        }
    }

    castlingRights_ &= (kCastleMask[from] & kCastleMask[to]);
    hash_ ^= zobrist::castlingKeys[castlingRights_ & CR_ALL];

    if (move.isDoublePush()) {
        epSquare_ = (from + to) / 2;
    } else {
        epSquare_ = SQ_NONE;
    }

    if (pieceType(moving) == PAWN || st.capturedPiece != EMPTY) {
        halfmoveClock_ = 0;
    } else {
        ++halfmoveClock_;
    }

    if (us == BLACK) {
        ++fullmoveNumber_;
    }

    sideToMove_ = them;
    hash_ ^= zobrist::sideKey;
    hash_ ^= activeEpHash();

    history_.push_back(st);
}

bool Position::unmakeMove() {
    if (history_.empty()) {
        return false;
    }

    StateInfo st = history_.back();
    history_.pop_back();

    Color them = sideToMove_;
    Color us = opposite(them);
    sideToMove_ = us;

    if (us == BLACK) {
        --fullmoveNumber_;
    }

    const Move &move = st.lastMove;
    Square from = move.from;
    Square to = move.to;

    if (move.isPromotion()) {
        removePiece(to);
        putPiece(makePiece(us, PAWN), to);
    }

    movePiece(to, from);

    if (move.isCastle()) {
        int rank = squareRank(from);
        if (move.flags & MF_CASTLE_KING) {
            movePiece(makeSquare(rank, 5), makeSquare(rank, 7));
        } else {
            movePiece(makeSquare(rank, 3), makeSquare(rank, 0));
        }
    }

    if (st.capturedPiece != EMPTY) {
        if (move.isEnPassant()) {
            Square epVictim = makeSquare(squareRank(from), squareFile(to));
            putPiece(st.capturedPiece, epVictim);
        } else {
            putPiece(st.capturedPiece, to);
        }
    }

    castlingRights_ = st.castlingRights;
    epSquare_ = st.epSquare;
    halfmoveClock_ = st.halfmoveClock;
    hash_ = st.hash;
    return true;
}

bool Position::parseUCIMove(const std::string &uci, Move &outMove,
                            bool allowImplicitQueen, std::string *error) {
    if (uci.size() != 4 && uci.size() != 5) {
        setError(error, "Invalid move format. Use coordinate notation like e2e4 or e7e8q.");
        return false;
    }

    Square from = stringToSquare(uci.substr(0, 2));
    Square to = stringToSquare(uci.substr(2, 2));
    if (from == SQ_NONE || to == SQ_NONE) {
        setError(error, "Invalid square coordinates. Use files a-h and ranks 1-8 (e.g., e2e4).");
        return false;
    }

    PieceType promo = NO_PIECE_TYPE;
    if (uci.size() == 5) {
        promo = charToPromotionPieceType(uci[4]);
        if (promo == NO_PIECE_TYPE) {
            setError(error, "Invalid promotion piece. Use q, r, b, or n.");
            return false;
        }
    }

    if (from == to) {
        setError(error, "Source and destination squares cannot be the same.");
        return false;
    }

    Piece moving = board_[from];
    if (moving == EMPTY) {
        setError(error, "There is no piece on the source square.");
        return false;
    }
    if (pieceColor(moving) != sideToMove_) {
        setError(error, "That piece belongs to your opponent.");
        return false;
    }
    if (board_[to] != EMPTY && pieceColor(board_[to]) == sideToMove_) {
        setError(error, "You cannot capture your own piece.");
        return false;
    }

    MoveList legal;
    generateLegalMoves(legal);

    bool matchedCoords = false;
    for (int i = 0; i < legal.count; ++i) {
        const Move &m = legal.moves[i];
        if (m.from == from && m.to == to) {
            matchedCoords = true;
            if (m.promotionType() == promo) {
                outMove = m;
                return true;
            }
            if (allowImplicitQueen && promo == NO_PIECE_TYPE && m.promotionType() == QUEEN) {
                outMove = m;
                return true;
            }
        }
    }

    if (matchedCoords && promo != NO_PIECE_TYPE) {
        setError(error, "Promotion suffix is only allowed when a pawn reaches the last rank.");
        return false;
    }
    if (matchedCoords && promo == NO_PIECE_TYPE) {
        setError(error, "Promotion move requires a piece suffix (q, r, b, or n).");
        return false;
    }

    // Distinguish pseudo-legal move that exposes the king from completely illegal geometry.
    MoveList pseudo;
    generatePseudoLegalMoves(pseudo, false);
    for (int i = 0; i < pseudo.count; ++i) {
        const Move &m = pseudo.moves[i];
        if (m.from == from && m.to == to) {
            makeMove(m);
            bool leavesInCheck = inCheck(opposite(sideToMove_));
            unmakeMove();
            if (leavesInCheck) {
                setError(error, "Illegal move: your king would be left in check.");
                return false;
            }
        }
    }

    setError(error, "Illegal move for that piece.");
    return false;
}

std::string Position::toSAN(const Move &move) {
    if (move.flags & MF_CASTLE_KING) {
        makeMove(move);
        GameStatus st = gameStatus();
        unmakeMove();
        if (st == GameStatus::Checkmate) return "O-O#";
        if (st == GameStatus::Check) return "O-O+";
        return "O-O";
    }
    if (move.flags & MF_CASTLE_QUEEN) {
        makeMove(move);
        GameStatus st = gameStatus();
        unmakeMove();
        if (st == GameStatus::Checkmate) return "O-O-O#";
        if (st == GameStatus::Check) return "O-O-O+";
        return "O-O-O";
    }

    Piece moving = board_[move.from];
    PieceType pt = pieceType(moving);
    std::string san;

    if (pt != PAWN) {
        san.push_back(pieceTypeToChar(pt));

        MoveList legal;
        generateLegalMoves(legal);
        bool sameFile = false;
        bool sameRank = false;
        bool ambiguous = false;
        for (int i = 0; i < legal.count; ++i) {
            const Move &other = legal.moves[i];
            if (other.from != move.from && other.to == move.to &&
                pieceType(board_[other.from]) == pt) {
                ambiguous = true;
                if (squareFile(other.from) == squareFile(move.from)) {
                    sameFile = true;
                }
                if (squareRank(other.from) == squareRank(move.from)) {
                    sameRank = true;
                }
            }
        }
        if (ambiguous) {
            if (!sameFile) {
                san.push_back(static_cast<char>('a' + squareFile(move.from)));
            } else if (!sameRank) {
                san.push_back(static_cast<char>('1' + squareRank(move.from)));
            } else {
                san += squareToString(move.from);
            }
        }
    } else if (move.isCapture()) {
        san.push_back(static_cast<char>('a' + squareFile(move.from)));
    }

    if (move.isCapture()) {
        san.push_back('x');
    }
    san += squareToString(move.to);

    if (move.isPromotion()) {
        san.push_back('=');
        san.push_back(pieceTypeToChar(move.promotionType()));
    }

    makeMove(move);
    GameStatus st = gameStatus();
    unmakeMove();
    if (st == GameStatus::Checkmate) {
        san.push_back('#');
    } else if (st == GameStatus::Check) {
        san.push_back('+');
    }
    return san;
}

bool Position::isInsufficientMaterial() const {
    if (pieceBB_[W_PAWN] || pieceBB_[B_PAWN] ||
        pieceBB_[W_ROOK] || pieceBB_[B_ROOK] ||
        pieceBB_[W_QUEEN] || pieceBB_[B_QUEEN]) {
        return false;
    }

    int wn = bb::popCount(pieceBB_[W_KNIGHT]);
    int bn = bb::popCount(pieceBB_[B_KNIGHT]);
    int wb = bb::popCount(pieceBB_[W_BISHOP]);
    int bbCount = bb::popCount(pieceBB_[B_BISHOP]);
    int totalMinor = wn + bn + wb + bbCount;

    if (totalMinor <= 1) {
        return true;
    }

    // K+B vs K+B is a draw when both bishops travel on the same square color.
    if (wn == 0 && bn == 0 && wb == 1 && bbCount == 1) {
        Square wSq = bb::lsb(pieceBB_[W_BISHOP]);
        Square bSq = bb::lsb(pieceBB_[B_BISHOP]);
        int wColor = (squareRank(wSq) + squareFile(wSq)) & 1;
        int bColor = (squareRank(bSq) + squareFile(bSq)) & 1;
        return wColor == bColor;
    }

    return false;
}

bool Position::isRepetition(int repetitionThreshold) const {
    if (repetitionThreshold <= 1) {
        return true;
    }
    int limit = halfmoveClock_;
    int idx = static_cast<int>(history_.size()) - 2;
    int dist = 2;
    int count = 1;
    while (idx >= 0 && dist <= limit) {
        if (history_[idx].hash == hash_) {
            ++count;
            if (count >= repetitionThreshold) {
                return true;
            }
        }
        idx -= 2;
        dist += 2;
    }
    return false;
}

GameStatus Position::gameStatus() {
    MoveList legal;
    generateLegalMoves(legal);
    bool checked = inCheck(sideToMove_);

    // Checkmate / stalemate take precedence over draw rules (e.g., mate on 50th move).
    if (legal.empty()) {
        return checked ? GameStatus::Checkmate : GameStatus::Stalemate;
    }
    if (isFiftyMoveDraw()) {
        return GameStatus::DrawFiftyMove;
    }
    if (isInsufficientMaterial()) {
        return GameStatus::DrawInsufficientMaterial;
    }
    if (isRepetition(3)) {
        return GameStatus::DrawThreefoldRepetition;
    }
    return checked ? GameStatus::Check : GameStatus::Ongoing;
}

uint64_t Position::perft(int depth) {
    if (depth <= 0) {
        return 1ULL;
    }

    MoveList pseudo;
    generatePseudoLegalMoves(pseudo, false);
    Color us = sideToMove_;
    uint64_t nodes = 0ULL;

    for (int i = 0; i < pseudo.count; ++i) {
        makeMove(pseudo.moves[i]);
        if (!inCheck(us)) {
            if (depth == 1) {
                ++nodes;
            } else {
                nodes += perft(depth - 1);
            }
        }
        unmakeMove();
    }
    return nodes;
}

uint64_t Position::perftDivide(int depth, std::ostream &out) {
    if (depth <= 0) {
        out << "Total: 1\n";
        return 1ULL;
    }

    MoveList legal;
    generateLegalMoves(legal);
    uint64_t total = 0ULL;
    for (int i = 0; i < legal.count; ++i) {
        makeMove(legal.moves[i]);
        uint64_t sub = (depth == 1) ? 1ULL : perft(depth - 1);
        unmakeMove();
        out << legal.moves[i].toUCI() << ": " << sub << '\n';
        total += sub;
    }
    out << "\nNodes searched: " << total << '\n';
    return total;
}

bool Position::validateConsistency(std::string *error) const {
    Bitboard recomputedColor[2] = {0ULL, 0ULL};
    Bitboard recomputedPiece[PIECE_NB];
    for (int p = 0; p < PIECE_NB; ++p) {
        recomputedPiece[p] = 0ULL;
    }
    Square recomputedKing[2] = {SQ_NONE, SQ_NONE};

    for (Square sq = 0; sq < SQUARE_NB; ++sq) {
        Piece p = board_[sq];
        if (p < EMPTY || p >= PIECE_NB) {
            setError(error, "Invalid piece value on mailbox square.");
            return false;
        }
        if (p != EMPTY) {
            Bitboard mask = bb::squareBB(sq);
            Color c = pieceColor(p);
            recomputedPiece[p] |= mask;
            recomputedColor[c] |= mask;
            if (pieceType(p) == KING) {
                if (recomputedKing[c] != SQ_NONE) {
                    setError(error, "Duplicate king found on mailbox.");
                    return false;
                }
                recomputedKing[c] = sq;
            }
        }
    }

    for (int p = 0; p < PIECE_NB; ++p) {
        if (pieceBB_[p] != recomputedPiece[p]) {
            setError(error, "Piece bitboard mismatch with mailbox.");
            return false;
        }
    }
    if (colorBB_[WHITE] != recomputedColor[WHITE] || colorBB_[BLACK] != recomputedColor[BLACK]) {
        setError(error, "Color bitboard mismatch with mailbox.");
        return false;
    }
    if (occupied_ != (recomputedColor[WHITE] | recomputedColor[BLACK])) {
        setError(error, "Occupied bitboard mismatch with color bitboards.");
        return false;
    }
    if (kingSq_[WHITE] != recomputedKing[WHITE] || kingSq_[BLACK] != recomputedKing[BLACK]) {
        setError(error, "King square cache mismatch with mailbox.");
        return false;
    }
    if (hash_ != computeHash()) {
        setError(error, "Incremental Zobrist hash mismatch with recomputed hash.");
        return false;
    }
    return true;
}

} // namespace chess
