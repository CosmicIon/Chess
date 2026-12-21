# ChessCPP

A bitboard-based **C++17** chess engine and terminal chess game built from scratch with zero external dependencies. Supports full FIDE rules, FEN/SAN notation, Zobrist hashing, tapered PeSTO evaluation, alpha-beta search with transposition table, UCI protocol mode, and an automated unit + Perft test suite.

## Features

- **Core Rules & Representation (`chess_core` library)**
  - Dual **64-bit bitboard + 8×8 mailbox** board representation with zero global mutable state
  - Full FIDE move legality: castling (both sides, attack checks, rook-capture revocation), en passant (including horizontal pins and 1-ply expiry), and pawn promotion (`q`, `r`, `b`, `n`)
  - Complete endgame & draw detection: checkmate, stalemate, 50-move rule (checkmate takes precedence), insufficient material (including same- vs. opposite-colored bishops), and threefold repetition
  - Reversible `makeMove()` / `unmakeMove()` with deterministic SplitMix64 **Zobrist hashing**
  - **FEN** import/export with strict validation and **SAN** formatting (`O-O`, `Nbd2`, `Qh4#`)
- **Search & Evaluation**
  - Tapered **PeSTO** static evaluation (middlegame/endgame interpolation)
  - **Negamax** with **alpha-beta pruning**, **iterative deepening**, and **quiescence search**
  - **Transposition table** (configurable size in MB, EXACT/LOWER/UPPER bounds, mate-score ply adjustment)
  - Move ordering: TT move, MVV-LVA captures/promotions, killer moves, and history heuristic
- **Interfaces**
  - **Interactive Web GUI** (`node web/server.mjs`): zero-dependency local HTTP ↔ UCI bridge with inline SVG pieces, drag-and-drop & click-to-move, legal-move dots, promotion picker, live eval bar, hint arrow, engine stats/PV, SAN history, themes, sound effects, and FEN loader
  - **Interactive CLI** (`./chess`): human vs. human, human vs. AI (`ai`, `play white|black|both`), `undo`, `history` (SAN), `eval`, `fen` / `setfen`, `perft`, `draw`, `resign`, and line-based EOF-safe input
  - **UCI Protocol** (`./chess --uci`): `uci`, `isready`, `setoption name Hash`, `ucinewgame`, `position startpos|fen ... moves ...`, `go depth|movetime|nodes|infinite`, `d`, `perft`, `quit` (plus JSON bridge helpers `state`, `move`, `setfen`)
- **Verification & Tooling**
  - Offline unit & Perft test suite (`chess_tests`) covering rules, FEN, Zobrist/bitboard consistency, SAN, search, and UCI
  - Cross-platform **CMake** and **Makefile** builds, `.clang-format`, and **GitHub Actions CI** (Linux GCC Release + Debug ASan/UBSan, Windows MSVC Release)

## Verified Perft Benchmarks

Exact legal move counts verified on Startpos (D1–D5), Kiwipete (D1–D3), Position 3 (D1–D4), Position 4 (D1–D3), and Position 5 (D1–D3).

Measured locally (`g++ 6.3.0 -std=c++17 -O2`, MinGW 32-bit, ray-based sliding attacks prior to Magic Bitboards):

| Position | Depth | Nodes | Time | Throughput |
|---|---:|---:|---:|---:|
| Starting position | 4 | `197,281` | `13 ms` | `~15.2M nps` |
| Starting position | 5 | `4,865,609` | `239 ms` | `~20.4M nps` |

Reproduce anytime with:

```bash
./chess --perft 5
```

## Build & Run

### Option 1: CMake (Recommended)

Requires **CMake 3.16+** and a C++17 compiler (GCC, Clang, or MSVC).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Run interactive CLI
./build/chess

# Run UCI engine mode (for CuteChess, Arena, etc.)
./build/chess --uci
```

### Option 3: Local Web GUI

Requires **Node.js 18+** (zero `npm install` needed) and the built `chess.exe` / `chess` binary in the repo root:

```bash
node web/server.mjs
```

Then open **http://127.0.0.1:3000** in your browser. Press `Ctrl+C` in the terminal to stop the server.

- Keyboard shortcuts: `U` undo, `F` flip board, `N` new game.
- Swap `web/public/engine-client.js` for an Emscripten WASM worker to deploy the same frontend statically on GitHub Pages.

Enable AddressSanitizer + UndefinedBehaviorSanitizer in Debug builds (Linux/macOS):

```bash
cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DCHESS_ENABLE_SANITIZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
```

### Option 2: Cross-Platform Make

Works with `make` (Linux/macOS) and `mingw32-make` (Windows MinGW):

```bash
# Release build (-O2)
make                # or: mingw32-make

# Debug build (-O0 -g)
make BUILD=debug

# Run unit + Perft tests and benchmark
make test
make perft

# Clean artifacts
make clean
```

## CLI Usage

Enter moves in coordinate/UCI format (`e2e4`, `g1f3`, `e7e8q`; case-insensitive).

| Command | Description |
|---|---|
| `e2e4` / `e7e8q` | Make a move (4-char promotion defaults to queen in CLI) |
| `ai [depth]` | Ask the engine to play the current move |
| `play <mode>` | `human`, `white`, `black`, or `both` |
| `undo` | Undo the last half-move |
| `history` | Print numbered Standard Algebraic Notation (SAN) move list |
| `eval` | Print static PeSTO evaluation (side-to-move POV) |
| `fen` / `setfen <fen>` | Inspect or load a FEN position |
| `perft <depth>` | Run perft divide from the current position |
| `draw` / `resign` / `new` | End or restart the current game |
| `uci` | Switch into UCI protocol mode |
| `help` / `quit` | Show commands or exit |

## Project Structure

```text
Chess/
├── include/chess/          # Public engine library headers
│   ├── types.h             # Colors, pieces, squares, Move, MoveList, GameStatus
│   ├── bitboard.h          # 64-bit bitboards, popcnt/lsb, attack table seam
│   ├── zobrist.h           # Deterministic SplitMix64 Zobrist keys
│   ├── position.h          # Encapsulated board state, FEN, SAN, movegen, perft
│   ├── eval.h              # Tapered PeSTO evaluation interface
│   ├── search.h            # Negamax, alpha-beta, quiescence, TT interface
│   ├── uci.h               # UCI protocol loop
│   └── cli.h               # Interactive terminal loop
├── src/                    # Library and executable implementations
├── tests/test_main.cpp     # Unit, consistency, Perft, search, and UCI tests
├── web/                    # Zero-dependency local Web GUI (Node UCI bridge)
│   ├── server.mjs          # Localhost HTTP ↔ chess --uci bridge server
│   └── public/             # Board UI, inline SVG pieces, themes, engine adapter
├── .github/workflows/ci.yml
├── .clang-format
├── CMakeLists.txt
├── Makefile
└── README.md
```

## Planned Upgrades

- **Magic Bitboards** behind `bb::rookAttacks` / `bb::bishopAttacks` (drop-in API seam) and pinned-piece legal move generation
- **Search strength:** PVS, null-move pruning, LMR, aspiration windows, check extensions, SEE, and full UCI time management (`wtime`/`btime`/`winc`/`binc`)
- **Evaluation:** mobility, pawn structure, king safety, and Texel tuning
- **Benchmarking:** CuteChess CLI SPRT self-play and Elo measurement against baseline engines
- **Optional:** Emscripten WebAssembly browser demo hosted on GitHub Pages

## Tech Stack

- **Language:** C++17 (strict `-Wall -Wextra -Wpedantic`, zero external dependencies)
- **Build:** CMake 3.16+ and cross-platform GNU Make
- **CI:** GitHub Actions (Linux GCC Release + ASan/UBSan, Windows MSVC Release)

## License

This project is for educational purposes.
