# How ChessCPP Works (Beginner-Friendly Deep Dive)

This guide explains **every major part** of the ChessCPP engine in plain language, with diagrams and concrete examples mapped directly to the source files in this repository.

> **TL;DR:** There is no neural network, cloud API, or external chess library here. ChessCPP is a pure **C++17** classical chess engine built from two core ideas:
> 1. **Rules & Board (`Position`):** Knows every legal chess move, fast undo, FEN/SAN, and 64-bit fingerprints.
> 2. **Brain (`eval` + `Searcher`):** Scores a board in numbers and looks several moves ahead, skipping useless branches.

---

## Table of Contents

1. [Big Picture Architecture](#1-big-picture-architecture)
2. [How the Board Is Stored (Bitboards + Mailbox)](#2-how-the-board-is-stored-bitboards--mailbox)
3. [Move Representation & Zero-Allocation Lists](#3-move-representation--zero-allocation-lists)
4. [Move Generation, Legality & Special FIDE Rules](#4-move-generation-legality--special-fide-rules)
5. [Making & Undoing Moves (`StateInfo` Stack)](#5-making--undoing-moves-stateinfo-stack)
6. [FEN & SAN Notation](#6-fen--san-notation)
7. [Zobrist Hashing (64-Bit Board Fingerprint)](#7-zobrist-hashing-64-bit-board-fingerprint)
8. [How the AI Scores a Board (`eval.cpp`)](#8-how-the-ai-scores-a-board-evalcpp)
9. [How the AI Looks Ahead (`search.cpp`)](#9-how-the-ai-looks-ahead-searchcpp)
10. [How UCI & the Web GUI Connect Everything](#10-how-uci--the-web-gui-connect-everything)
11. [How We Prove There Are No Rule Bugs (Perft & Tests)](#11-how-we-prove-there-are-no-rule-bugs-perft--tests)
12. [Where Future Upgrades Plug In](#12-where-future-upgrades-plug-in)

---

## 1. Big Picture Architecture

The engine core (`chess_core`) has **zero console printing (`std::cout`)** and **zero global mutable board state**. Every interface (terminal, UCI GUIs, and browser UI) talks to the exact same engine core.

```mermaid
flowchart LR
    subgraph Core["chess_core (C++17 Static Library)"]
        T["types.h<br/>(Move, Piece, Square)"]
        B["bitboard.h / .cpp<br/>(64-bit Attack Masks)"]
        Z["zobrist.h / .cpp<br/>(64-bit Board Hashes)"]
        P["position.h / .cpp<br/>(Board, Rules, FEN, SAN, Perft)"]
        E["eval.h / .cpp<br/>(Tapered PeSTO Score)"]
        S["search.h / .cpp<br/>(Negamax, Alpha-Beta, TT)"]
    end

    CLI["cli.cpp<br/>(Terminal Game)"]
    UCI["uci.cpp<br/>(Text Protocol)"]
    NODE["web/server.mjs<br/>(Local HTTP Bridge)"]
    WEB["web/public/<br/>(Browser Chessboard)"]
    GUI["Arena / CuteChess"]
    WASM["Future: Emscripten WASM<br/>(Swap engine-client.js)"]

    T --> P
    B --> P
    Z --> P
    P --> E
    P --> S
    E --> S

    S --> CLI
    S --> UCI
    UCI <-->|"stdin / stdout"| GUI
    UCI <-->|"stdin / stdout"| NODE
    NODE <-->|"HTTP JSON"| WEB
    S -.->|"future static build"| WASM
    WASM -.-> WEB
```

### One-line summary of each file

| File | Responsibility |
|---|---|
| `include/chess/types.h` | Shared enums (`Color`, `Piece`, `PieceType`, `GameStatus`), square math, 4-byte `Move`, stack `MoveList` |
| `src/bitboard.cpp` | Precomputed attack bitboards for knights, kings, pawns + sliding ray functions for rooks/bishops/queens |
| `src/zobrist.cpp` | Deterministic random 64-bit keys used to fingerprint any board position |
| `src/position.cpp` | Board state, FEN parser/writer, SAN formatter, move generator, `makeMove`/`unmakeMove`, draw/mate detection, `perft` |
| `src/eval.cpp` | Static evaluation using tapered PeSTO material + piece-square tables |
| `src/search.cpp` | Iterative deepening Negamax, alpha-beta pruning, quiescence search, move ordering, and transposition table |
| `src/uci.cpp` | Standard UCI protocol loop + JSON helpers (`state`, `move`, `setfen`) for the Web GUI |
| `src/cli.cpp` | Interactive terminal game loop |
| `web/server.mjs` | Zero-dependency Node.js server bridging browser HTTP requests to `chess.exe --uci` |
| `web/public/*` | SVG chessboard UI, eval bar, drag-and-drop, sound effects, move history, and transport adapter |

---

## 2. How the Board Is Stored (Bitboards + Mailbox)

A chess board has **64 squares**, and a modern CPU register (`uint64_t`) has **64 bits**. That exact match is why fast chess engines use **bitboards**!

Instead of storing the board only one way, `Position` keeps **both** views in sync at all times (the same dual-representation design used in Stockfish):

1. **64-square Mailbox (`Piece board_[64]`):**
   - Best for answering: *"What piece is sitting on square `e4`?"* → instant `O(1)` array lookup.
2. **64-bit Bitboards (`Bitboard pieceBB_[13]`, `colorBB_[2]`, `occupied_`):**
   - Each `uint64_t` has one bit per square (`1` = piece is there, `0` = empty).
   - Best for answering: *"Where are all White knights?"*, *"Which squares are empty?"*, *"Is this square attacked?"* using blazingly fast bitwise CPU instructions (`&`, `|`, `^`, `__builtin_ctzll`, `__builtin_popcountll`).

### Square numbering (`a1 = 0` to `h8 = 63`)

```text
Rank 8 | 56 57 58 59 60 61 62 63
Rank 7 | 48 49 50 51 52 53 54 55
Rank 6 | 40 41 42 43 44 45 46 47
Rank 5 | 32 33 34 35 36 37 38 39
Rank 4 | 24 25 26 27 28 29 30 31
Rank 3 | 16 17 18 19 20 21 22 23
Rank 2 |  8  9 10 11 12 13 14 15
Rank 1 |  0  1  2  3  4  5  6  7
       +------------------------
          a  b  c  d  e  f  g  h
```

Useful formulas (`include/chess/types.h`):
- Square index: `sq = rank * 8 + file`
- Rank of square: `sq >> 3` (divide by 8)
- File of square: `sq & 7` (remainder mod 8)
- Single-square bitmask: `1ULL << sq`

### Visual example: White Knights bitboard at game start

White knights start on `b1` (bit `1`) and `g1` (bit `6`):

```text
pieceBB_[W_KNIGHT] (drawn as 8x8):
8 | 0 0 0 0 0 0 0 0
7 | 0 0 0 0 0 0 0 0
6 | 0 0 0 0 0 0 0 0
5 | 0 0 0 0 0 0 0 0
4 | 0 0 0 0 0 0 0 0
3 | 0 0 0 0 0 0 0 0
2 | 0 0 0 0 0 0 0 0
1 | 0 1 0 0 0 0 1 0   <-- bits 1 (b1) and 6 (g1) are set
    a b c d e f g h
```

To loop over all White knights, we call `bb::popLsb(knights)` which jumps straight to bit `1`, clears it, then jumps straight to bit `6`, clearing it — only **2 loop iterations** instead of scanning all 64 squares!

### Attack lookup (`bitboard.cpp`)

- **Knights, Kings, Pawns:** Their attacks never depend on blockers, so `bb::init()` precomputes all of them once at startup (`knightAttacks[64]`, `kingAttacks[64]`, `pawnAttacks[2][64]`).
- **Rooks, Bishops, Queens:** Currently trace rays until hitting a blocker inside `bb::rookAttacks(sq, occupied)` and `bb::bishopAttacks(sq, occupied)`. Notice the function signature already takes `(sq, occupied)` — that makes dropping in **Magic Bitboards** later a single-file upgrade!

Checking whether a square `sq` is attacked by color `by` takes **5 fast bitwise checks** (`Position::isSquareAttacked`):
- Is there an enemy pawn on `pawnAttacks[opposite(by)][sq]`?
- Is there an enemy knight on `knightAttacks[sq]`?
- Is there an enemy king on `kingAttacks[sq]`?
- Does a bishop ray hit an enemy bishop or queen?
- Does a rook ray hit an enemy rook or queen?

---

## 3. Move Representation & Zero-Allocation Lists

During search or Perft, the engine creates and throws away **millions of moves per second**. Calling `new` or growing a `std::vector` for every node would be far too slow.

- **`struct Move` (only 4 bytes!):**
  ```text
  +----------+----------+-------------+----------+
  | from (1) |  to (1)  | promo (1)   | flags (1)|
  |  0..63   |  0..63   | Q/R/B/N/0   | bitmask  |
  +----------+----------+-------------+----------+
  ```
  Flags pack move traits into a single byte:
  - `MF_CAPTURE` — removes an enemy piece
  - `MF_DOUBLE_PUSH` — pawn moved 2 squares (sets en passant square)
  - `MF_EN_PASSANT` — captures the pawn beside `from` instead of on `to`
  - `MF_CASTLE_KING` / `MF_CASTLE_QUEEN` — also slides the rook

- **`struct MoveList` (stack-allocated):**
  - Holds a fixed array `Move moves[256]` + `int count` (the maximum number of legal moves in any real chess position is 218, so 256 always fits with safety margin).
  - **Zero heap allocations** inside Perft and Search.

---

## 4. Move Generation, Legality & Special FIDE Rules

Chess move generation happens in two clean stages:

1. **Pseudo-legal moves:** Moves that follow each piece's geometric rules (e.g., bishop slides diagonally, knight jumps in an L), *without* yet checking if your own king gets exposed.
2. **Legal filtering:** Try each move, check whether your own king is attacked, then undo it.

```mermaid
flowchart TD
    A["generatePseudoLegalMoves()"] --> B["Next pseudo-legal move m"]
    B --> C["pos.makeMove(m)"]
    C --> D{"inCheck(our side)?"}
    D -->|"Yes (king exposed / illegal)"| E["Discard m"]
    D -->|"No (king safe / legal)"| F["Keep m in MoveList"]
    E --> G["pos.unmakeMove()"]
    F --> G
    G --> H{"More moves?"}
    H -->|"Yes"| B
    H -->|"No"| I["Done: 100% legal MoveList"]
```

### How tricky FIDE rules are handled cleanly

- **Castling (`addCastlingMoves` + `kCastleMask[64]`):**
  - Parameterized once for both colors and both sides (no copy-pasted 4-branch logic).
  - Checks: king not currently in check, right bit is set, rook actually sits on its home corner, squares between are empty, and squares the king passes through (`f`/`g` or `d`/`c`) are not attacked. *(Queenside intentionally does NOT forbid `b1`/`b8` from being attacked!)*
  - **One-line revocation trick:** `castlingRights_ &= (kCastleMask[from] & kCastleMask[to]);`
    - `a1` clears `CR_WQ`, `h1` clears `CR_WK`, `e1` clears both `CR_WK | CR_WQ` (same for Black on rank 8).
    - Because we mask **both `from` and `to`**, moving a king, moving a rook, **or capturing an opponent's unmoved rook** all revoke castling rights automatically!

- **En Passant & horizontal pins:**
  - When a pawn double-pushes, `epSquare_` is set to the skipped middle square (e.g., `e2e4` sets `epSquare_ = e3`).
  - On the very next move, any non-double-push clears `epSquare_ = SQ_NONE`, so en passant expires after exactly 1 ply.
  - **Classic bug avoided:** Imagine White King on `a5`, White pawn on `e5`, Black pawn on `d5`, Black rook on `h5`. Capturing `e5xd6` removes *both* pawns from rank 5, exposing the king! Because `makeMove()` removes the captured `d5` pawn *before* calling `inCheck(WHITE)`, this illegal move is automatically caught and rejected.

- **Pawn Promotion:**
  - When a pawn lands on the back rank (`rank 7` for White, `rank 0` for Black), `pushPawnMoves` emits 4 moves (`QUEEN`, `ROOK`, `BISHOP`, `KNIGHT`).
  - Interactive CLI allows omitting the suffix (defaults to queen); strict UCI (`--uci` and Web GUI) requires the 5th character (`e7e8q`).

- **Checkmate, Stalemate & Draw Precedence (`Position::gameStatus()`):**
  1. If `legalMoves.empty()`:
     - King in check → **Checkmate** *(checked FIRST so mate on the 50th move counts as checkmate, not a draw!)*
     - King not in check → **Stalemate**
  2. `halfmoveClock_ >= 100` → **50-move rule draw** (100 half-moves = 50 full moves without a pawn push or capture).
  3. `isInsufficientMaterial()`:
     - `K vs K`, `K+B vs K`, `K+N vs K`, or `K+B vs K+B` where both bishops are on the **same square color** (`(rank + file) & 1`).
  4. `isRepetition(3)`:
     - Scans `history_` backwards in steps of `2` (same side to move) up to `halfmoveClock_` plies. If the exact 64-bit Zobrist hash appears 3 times → **Threefold repetition draw**.

---

## 5. Making & Undoing Moves (`StateInfo` Stack)

Some things in chess cannot be guessed by looking at the move alone (for example: *"Did I still have castling rights before this move?"* or *"Which piece was just captured?"*).

Every time `makeMove()` runs, it pushes a tiny `StateInfo` snapshot onto `history_`:

```text
history_ stack before unmakeMove():
+--------------------------------------------------+
| [0] Start position: hash, CR=KQkq, ep=-, hmv=0   |
| [1] After 1. e4:    hash, CR=KQkq, ep=e3, hmv=0  |
| [2] After 1... e5:  hash, CR=KQkq, ep=e6, hmv=0  |  <-- popped by unmakeMove()
+--------------------------------------------------+
```

`unmakeMove()` pops the top entry, moves the piece back (undoing promotions, castling rook slides, and restoring captured or en passant pawns), and restores `castlingRights_`, `epSquare_`, `halfmoveClock_`, and `hash_` **bit-for-bit**.

This powers:
- Fast lookahead in `Searcher`
- Exact `perft()` traversal
- The `undo` command in CLI and Web GUI (which replays from `baseFen` so repetition/50-move history stays exact!)

---

## 6. FEN & SAN Notation

### FEN (Forsyth–Edwards Notation)

A single string that completely describes a chess position. Example (starting position):

```text
rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR  w  KQkq  -  0  1
└────────────────────┬────────────────────┘  │  └─┬┘  │  │  └── Fullmove number (starts at 1, increments after Black)
                     │                       │    │   │  └───── Halfmove clock (50-move counter)
                     │                       │    │   └──────── En passant target square ("-" if none)
                     │                       │    └──────────── Castling rights (K=White KS, Q=White QS, k/q=Black)
                     │                       └───────────────── Active side ("w" or "b")
                     └───────────────────────────────────────── Pieces from rank 8 down to rank 1 (digits = empty squares)
```

`Position::loadFEN()` parses into a **temporary `Position`** first, validates rank widths, piece characters, king count (exactly 1 per side), castling characters, EP rank, integer clocks, and verifies the opponent's king isn't already left in check. If anything is invalid, the current board is left completely untouched!

### Coordinate / UCI Notation vs. SAN

| Notation | Examples | Used Where |
|---|---|---|
| **Coordinate / UCI** | `e2e4`, `g1f3`, `e1g1`, `e7e8q` | Engine input/output (`--uci`, Web API, CLI input) — unambiguous for parsers |
| **SAN (Standard Algebraic)** | `e4`, `Nf3`, `Nbd2`, `O-O`, `e8=Q#` | Human-readable move history (`history` command, Web GUI sidebar) |

`Position::toSAN()` checks if another piece of the same type can also legally reach `to` (for disambiguation like `Nbd2` vs `Nfd2`), handles castling (`O-O` / `O-O-O`), captures (`x`), promotions (`=Q`), and appends `+` (check) or `#` (checkmate).

---

## 7. Zobrist Hashing (64-Bit Board Fingerprint)

To quickly ask *"Have we seen this exact board position before?"*, comparing all 64 squares would be slow. Instead, `zobrist.cpp` assigns a deterministic 64-bit random number (generated once via **SplitMix64** seeded with `0xC0DEC0FFEE123456ULL`) to:
- Every `(piece, square)` pair (`13 × 64`)
- Every castling rights combination (`16`)
- Every en passant file (`8`)
- Side to move (`1` key, XORed in when it's Black's turn)

The hash of a board is simply the **XOR (`^`) of all active keys**.

### Why XOR is magical

XOR cancels itself out: **`A ^ B ^ B = A`**.
When a piece moves from `from` to `to`, we don't rescan the board — we just do **2 XORs**:

```cpp
hash_ ^= pieceKeys[piece][from];  // removes piece from old square
hash_ ^= pieceKeys[piece][to];    // adds piece to new square
```

And because XOR is **order-independent**, reaching the same board via `1. e4 e5 2. Nf3` or `1. Nf3 e5 2. e4` produces the **exact same 64-bit hash**!

> **Subtle FIDE detail:** `Position::activeEpHash()` only XORs in the en passant file key when an enemy pawn is actually sitting beside the target square ready to capture en passant — matching FIDE repetition rules.

Zobrist hashes power **two features**:
1. **Threefold repetition detection** (`Position::isRepetition`).
2. **Transposition Table lookup** (`Searcher`).

---

## 8. How the AI Scores a Board (`eval.cpp`)

`eval::evaluate(pos)` converts any board into an integer in **centipawns** (`100 cp` ≈ 1 pawn advantage), always from the **side-to-move's perspective**:
- `+100` means *"the player whose turn it is is up about 1 pawn"*.
- `-300` means *"the player whose turn it is is down about a minor piece"*.

### Tapered PeSTO Evaluation

PeSTO gives every piece type **two** tables: one for the **Middlegame (MG)** and one for the **Endgame (EG)**.

| Piece | Middlegame Value | Endgame Value | Phase Weight |
|---|---:|---:|---:|
| Pawn | `82` | `94` | `0` |
| Knight | `337` | `281` | `1` |
| Bishop | `365` | `297` | `1` |
| Rook | `477` | `512` | `2` |
| Queen | `1025` | `936` | `4` |
| King | `0` | `0` | `0` |

*Total starting phase = `4×1 + 4×1 + 4×2 + 2×4 = 24` (`kMaxPhase`).*

Each piece also gets a positional bonus/penalty from a 64-square **Piece-Square Table (PST)**:
- **Knights** lose points on the edge (*"a knight on the rim is dim"*) and gain points in the center.
- **Pawns** gain huge points as they advance toward promotion (especially in the endgame).
- **Kings** get rewarded for tucking away behind pawns (`g1`/`g8`) in the middlegame, and rewarded for marching toward the center in the endgame!

Because the tables are laid out visually from rank 8 down to rank 1 (`a8 = 0`, `h1 = 63`):
- **White** flips the row with `sq ^ 56` (`a1=0 → 56`, `a8=56 → 0`).
- **Black** reads index `sq` directly.

Finally, the engine **smoothly blends** MG and EG scores based on how much material remains:

```text
score = (mgScore * phase + egScore * (24 - phase)) / 24
```

Example: Halfway through the game (`phase = 12`), the score is a 50/50 blend of middlegame and endgame values — no sudden jump when queens are traded!

---

## 9. How the AI Looks Ahead (`search.cpp`)

A static evaluation alone can't see traps (like *"take a free pawn, lose your queen next move"*). So `Searcher` explores future moves in a tree.

### A. Negamax (Minimax Made Simple)

Chess is **zero-sum**: a position that is `+300` for Black is `-300` for White. So instead of writing separate `maxPlayer()` and `minPlayer()` functions, **Negamax** uses one function and simply **negates the child's score**:

```mermaid
flowchart TD
    Root["White to move (wants MAX)"]
    M1["Move A<br/>Black replies best = +100<br/>White gets -(+100) = -100"]
    M2["Move B<br/>Black replies best = -250<br/>White gets -(-250) = +250"]
    Pick["White picks Move B (+250)"]

    Root --> M1
    Root --> M2
    M2 --> Pick
```

### B. Alpha-Beta Pruning (Skipping Useless Branches)

Every ply multiplies the number of positions wildly (`20 → 400 → 8,902 → 197,281 → 4.86M`). **Alpha-Beta** cuts off huge portions of the tree **without changing the final answer**:
- `alpha` = the best score **we** are already guaranteed.
- `beta` = the best score **the opponent** will allow us to get.

Concrete example:

```mermaid
flowchart TD
    Root["White already found Move A = +3<br/>(alpha = +3)"]
    B["Evaluating Move B (Black to reply)"]
    B1["Black's 1st reply gives White = +1"]
    B2["Black's 2nd reply (PRUNED!)"]
    B3["Black's 3rd reply (PRUNED!)"]
    Why["Stop searching Move B!<br/>Black already proved Move B <= +1,<br/>which is worse than Move A (+3)."]

    Root --> B
    B --> B1
    B -.->|"skipped"| B2
    B -.->|"skipped"| B3
    B1 --> Why
```

Once a reply is `>= beta` for the side making it (or `<= alpha` for the parent), we immediately `break` out of the loop!

### C. The 5 Key Search Enhancements in `search.cpp`

1. **Iterative Deepening (`search()`):**
   - Searches `depth 1`, then `depth 2`, then `depth 3`, up to `maxDepth` (or until `moveTimeMs` / `maxNodes` expires).
   - Time and node limits are checked every `2048` nodes (`(nodes_ & 2047ULL) == 0ULL`) to keep overhead tiny.
   - If time runs out during depth 6, the engine still has the completed best move from depth 5!
   - Also stops early if a forced mate is proven.

2. **Quiescence Search (`quiescence()`):**
   - Solves the **horizon effect**: if depth hits `0` right after White captures a pawn with the queen (before Black recaptures the queen), a plain `eval()` would think White is `+100` up!
   - Instead, at `depth <= 0`, `quiescence()` keeps searching **captures and promotions only** until the position is "quiet", using a `standPat` baseline so a player isn't forced to make bad captures.

3. **Move Ordering (`scoreMove()`):**
   - Alpha-beta prunes **way** more branches when the best move is tried first! Moves are scored in this priority ladder:
   ```text
   1. Transposition Table move     (1,000,000)   <-- best move from earlier search / depth
   2. Captures (MVV-LVA)           (  100,000+)  <-- Most Valuable Victim - Least Valuable Attacker
                                                     e.g. Pawn takes Queen before Queen takes Pawn!
   3. Promotions                   (   90,000+)  <-- Queen promo prioritized first
   4. Killer Moves (2 per ply)     (70k / 80k)   <-- quiet moves that caused beta cutoffs at this ply
   5. History Heuristic            (0 .. 60k)    <-- quiet moves that caused cutoffs across the search
   ```

4. **Transposition Table (`TTEntry`, default `16 MB`, configurable `1–256 MB`):**
   - Power-of-2 array indexed by `key & (table_.size() - 1)` for ultra-fast lookup.
   - Stores `key`, `bestMove`, `score`, `depth`, and bound flag:
     - `TT_EXACT` — true score inside `(alpha, beta)`
     - `TT_LOWER` — fail-high cutoff (true score is `>= score`)
     - `TT_UPPER` — fail-low bound (true score is `<= score`)
   - **Mate-score distance adjustment:** A mate score depends on how far it is from the *root* (`MATE_SCORE - ply`). `scoreToTT` and `scoreFromTT` convert mate scores relative to the *stored node* so a mate-in-3 found at ply 5 is still accurate if retrieved at ply 2!

5. **Mate & Draw Scores:**
   - Checkmate returns `-MATE_SCORE + ply` (`-30000 + ply`), so the engine **prefers faster checkmates** and **fights to delay losing**.
   - Stalemate, insufficient material, 50-move rule (checked after confirming legal moves exist), and 2-fold repetition inside the search tree return `0`.

---

## 10. How UCI & the Web GUI Connect Everything

**UCI (Universal Chess Interface)** is a plain-text stdin/stdout protocol that separates the engine (brain) from any GUI (board). Our local Web GUI (`node web/server.mjs`) spawns `chess.exe --uci` as a child process and forwards commands via a serialized promise queue.

### What happens when you drag `e2 → e4` and the engine replies?

```mermaid
sequenceDiagram
    participant U as Browser (app.js)
    participant N as Node Bridge (web/server.mjs)
    participant E as Engine (chess.exe --uci)

    U->>N: POST /api/move { uci: "e2e4" }
    N->>E: stdin: "move e2e4"
    E-->>N: stdout: {"ok":true,"uci":"e2e4","san":"e4",...}
    N->>E: stdin: "state"
    E-->>N: stdout: {"fen":"...","side":"b","eval":...,"legalMoves":[...]}
    N-->>U: JSON snapshot (redraw board, play sound, update eval bar)

    U->>N: POST /api/engine { depth: 5, movetime: 1500, apply: true }
    N->>E: stdin: "go depth 5 movetime 1500"
    E-->>N: stdout: "info depth 1 ... pv ..." (up to depth 5)
    E-->>N: stdout: "bestmove g8f6"
    N->>E: stdin: "move g8f6"
    E-->>N: stdout: {"ok":true,"uci":"g8f6","san":"Nf6",...}
    N->>E: stdin: "state"
    E-->>N: stdout: updated board JSON
    N-->>U: JSON with move, PV, nodes, nps, White-POV score
```

### Key architectural benefits
- **Single source of truth:** Zero chess rules are duplicated in JavaScript — the browser only draws `state.fen` and restricts drags to `state.legalMoves`.
- **Safe local bridge:** Bound to `127.0.0.1`, serializes engine calls (no interleaved replies), strips `\r`/`\n`/`\0` (no UCI command injection), caps request bodies at `64 KB`, and prevents static file path traversal.
- **Exact undo:** `web/server.mjs` remembers `baseFen` and `history`. Undoing replays `position ... moves ...` into the engine so threefold repetition and the 50-move clock stay exact.
- **Ready for GitHub Pages (WASM):** The entire frontend only imports 5 methods from `web/public/engine-client.js` (`getState`, `newGame`, `makeMove`, `undo`, `search`). Replacing that single file with an Emscripten WebAssembly Web Worker lets the same UI run completely inside the browser with no Node server!

---

## 11. How We Prove There Are No Rule Bugs (Perft & Tests)

You can't verify a chess engine by playing a couple of casual games — subtle bugs hide in edge cases like double checks, pinned en passant captures, castling through check, and promotion captures.

### Perft (Performance Test)

`Position::perft(depth)` counts **every single legal move path** up to `depth` plies and compares our count against mathematically verified chess benchmark positions. If even *one* legal move is missing or *one* illegal move slips in, the count immediately disagrees!

Verified results in `tests/test_main.cpp`:

| Benchmark Position | What It Stress-Tests | Verified Depths |
|---|---|---|
| Starting Position | General opening & double pushes | D1–D5 (`197,281` @ D4, `4,865,609` @ D5) |
| **Kiwipete** | Castling, captures, pins, checks all at once | D1–D3 (`97,862` @ D3) |
| **Position 3** | Endgame pawns, en passant horizontal pins | D1–D4 (`43,238` @ D4) |
| **Position 4** | Promotions & castling edge cases | D1–D3 (`9,467` @ D3) |
| **Position 5** | Discovered checks, promotions, castling loss | D1–D3 (`62,379` @ D3) |

Measured locally (`g++ 6.3.0 -std=c++17 -O2`, MinGW 32-bit, ray-based sliding attacks):
- Startpos Depth 4: **`197,281`** nodes in **`13 ms`** (**`~15.2M nps`**)
- Startpos Depth 5: **`4,865,609`** nodes in **`239 ms`** (**`~20.4M nps`**)

### Internal Invariant Check (`validateConsistency()`)

During unit tests across multi-ply move trees, `Position::validateConsistency()` asserts that:
1. Every piece bitboard matches the 8×8 mailbox.
2. `colorBB_[WHITE]`, `colorBB_[BLACK]`, and `occupied_` match.
3. `kingSq_[WHITE]` and `kingSq_[BLACK]` match.
4. The incremental `hash_` equals a full from-scratch `computeHash()`.

---

## 12. Where Future Upgrades Plug In

Because responsibilities are cleanly separated, each advanced upgrade fits into one specific module:

| Upgrade | Where It Plugs In | Why It Helps |
|---|---|---|
| **Magic Bitboards** | `bb::rookAttacks` / `bb::bishopAttacks` in `src/bitboard.cpp` | Replaces ray loops with O(1) table lookups (big Perft & search NPS jump) |
| **Pinned-piece movegen** | `Position::generateLegalMoves` in `src/position.cpp` | Avoids making/unmaking every pseudo-legal move to test legality |
| **PVS, NMP, LMR, Aspiration Windows, Check Extensions, SEE** | `Searcher::negamax` / `quiescence` in `src/search.cpp` | Dramatically deeper search & hundreds of Elo gained |
| **Mobility, pawn structure, king safety, Texel tuning** | `eval::evaluate` in `src/eval.cpp` | Stronger positional understanding beyond PeSTO |
| **Clock time management (`wtime`/`btime`/`winc`/`binc`)** | `handleGo` in `src/uci.cpp` | Enables real timed games & CuteChess SPRT Elo benchmarks |
| **Emscripten WASM + GitHub Pages** | Swap `web/public/engine-client.js` | 1-click live playable demo in any browser |
