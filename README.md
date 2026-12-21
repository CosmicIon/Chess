# ChessCPP

A bitboard-based **C++17** chess engine, terminal game, and local web GUI built from scratch with zero external dependencies. Supports full FIDE rules, FEN/SAN notation, Zobrist hashing, tapered PeSTO evaluation, alpha-beta search with transposition table, UCI protocol mode, and an automated unit + Perft test suite.

> **New to chess engines?** Read [ARCHITECTURE.md](ARCHITECTURE.md) for a plain-language, diagram-driven walkthrough of how bitboards, Zobrist hashing, PeSTO evaluation, alpha-beta search, UCI, and the Web GUI work together.

## Table of Contents

- [Features](#features)
- [Quick Start](#quick-start)
- [Building the Project](#building-the-project)
- [Command-Line Flags](#command-line-flags)
- [Local Web GUI](#local-web-gui)
- [Deploying to GitHub Pages (WebAssembly)](#deploying-to-github-pages-webassembly)
- [Interactive CLI Commands](#interactive-cli-commands)
- [UCI Protocol Commands](#uci-protocol-commands)
- [Running Tests & Perft Benchmarks](#running-tests--perft-benchmarks)
- [Using With Arena / CuteChess](#using-with-arena--cutechess)
- [Troubleshooting](#troubleshooting)
- [Project Structure](#project-structure)
- [Planned Upgrades](#planned-upgrades)
- [Tech Stack](#tech-stack)
- [License](#license)

## Features

- **Core Rules & Representation (`chess_core` library)**
  - Dual **64-bit bitboard + 8×8 mailbox** board representation with zero global mutable state
  - Full FIDE move legality: castling (both sides, attack checks, rook-capture revocation), en passant (including horizontal pins and 1-ply expiry), and pawn promotion (`q`, `r`, `b`, `n`)
  - Complete endgame & draw detection: checkmate (overrides 50-move rule), stalemate, 50-move rule, insufficient material (including same- vs. opposite-colored bishops), and threefold repetition
  - Reversible `makeMove()` / `unmakeMove()` with deterministic SplitMix64 **Zobrist hashing**
  - **FEN** import/export with strict validation and **SAN** formatting (`O-O`, `Nbd2`, `Qh4#`)
- **Search & Evaluation**
  - Tapered **PeSTO** static evaluation (middlegame/endgame interpolation)
  - **Negamax** with **alpha-beta pruning**, **iterative deepening**, and **quiescence search**
  - **Transposition table** (configurable size `1–256 MB`, EXACT/LOWER/UPPER bounds, mate-score ply adjustment)
  - Move ordering: TT move, MVV-LVA captures/promotions, killer moves, and history heuristic
- **Interfaces**
  - **Local Web GUI** (`node web/server.mjs`): zero-dependency HTTP ↔ UCI bridge with inline SVG pieces, drag-and-drop & click-to-move, legal-move dots, promotion modal, live eval bar, hint arrow, engine stats/PV, SAN history, 3 board themes, Web Audio sounds, and FEN copy/load
  - **Interactive CLI** (`./chess`): human vs. human, human vs. AI, AI vs. AI, `undo`, `history` (SAN), `eval`, `fen` / `setfen`, `perft`, `draw`, `resign`, and line-based EOF-safe input
  - **UCI Protocol** (`./chess --uci`): standard engine interface for GUIs like CuteChess and Arena, plus JSON bridge helpers (`state`, `move`, `setfen`)
- **Verification & Tooling**
  - Offline unit & Perft test suite (`chess_tests`) covering rules, FEN, Zobrist/bitboard consistency, SAN, search, and UCI
  - Cross-platform **CMake** and **Makefile** builds, `.clang-format`, and **GitHub Actions CI** (Linux GCC Release + Debug ASan/UBSan, Windows MSVC Release)

## Quick Start

### Windows (PowerShell + MinGW)

```powershell
# 1. Build engine & run all unit/Perft tests
mingw32-make all test

# 2. Option A: Play in the browser (requires Node.js 18+)
node web/server.mjs
# Open http://127.0.0.1:3000

# 2. Option B: Play in the terminal
.\chess.exe
```

### Linux / macOS

```bash
# 1. Build engine & run all unit/Perft tests
make all test

# 2. Option A: Play in the browser (requires Node.js 18+)
node web/server.mjs
# Open http://127.0.0.1:3000

# 2. Option B: Play in the terminal
./chess
```

## Building the Project

### Prerequisites

- A **C++17** compiler (`g++`, `clang++`, or MSVC) — compatible with `GCC 6.3+` through modern `GCC 15`
- **GNU Make** (`mingw32-make` on Windows) **or** **CMake 3.16+**
- **Node.js 18+** *(only required for the Local Web GUI; zero `npm install` needed)*

### Option 1: Cross-Platform Make

Works with `make` (Linux/macOS) and `mingw32-make` (Windows MinGW):

| Command | Description |
|---|---|
| `make` *(or `mingw32-make`)* | Build optimized Release executable (`-O2`) |
| `make BUILD=debug` | Build Debug executable (`-O0 -g`) |
| `make test` | Build and run the full unit & Perft test suite |
| `make perft` | Build and run Startpos Perft depth 4 benchmark |
| `make clean` | Remove `build/`, `chess` / `chess.exe`, and `chess_tests` / `chess_tests.exe` |

### Option 2: CMake (Recommended for IDEs & CI)

```bash
# Release build + tests
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Run binaries built by CMake
./build/chess
./build/chess --uci
./build/chess --perft 5
```

Enable AddressSanitizer + UndefinedBehaviorSanitizer in Debug builds (Linux/macOS):

```bash
cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DCHESS_ENABLE_SANITIZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
```

*(Note: `web/server.mjs` looks for `chess.exe` / `chess` in the repository root. If you build with CMake instead of Make, copy or symlink `build/chess` to the repo root before running the Web GUI.)*

## Command-Line Flags

| Command | Description |
|---|---|
| `./chess` *(Windows: `.\chess.exe`)* | Start interactive terminal mode |
| `./chess --uci` | Start UCI engine protocol mode |
| `./chess --perft [depth] [fen]` | Run perft divide and print elapsed time & nodes/sec (defaults: `depth = 4`, starting position) |
| `./chess --help` or `./chess -h` | Print CLI usage summary |

Examples:

```powershell
# Default depth 4 perft from starting position
.\chess.exe --perft

# Depth 5 perft from starting position
.\chess.exe --perft 5

# Depth 3 perft from Kiwipete
.\chess.exe --perft 3 "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"
```

## Local Web GUI

Starts a localhost-only (`127.0.0.1`) HTTP bridge that spawns `chess.exe --uci` (or `./chess --uci`) and serves the frontend from `web/public/`. No `npm install` or bundler required.

### Launch Commands

```powershell
# Default port 3000
node web/server.mjs

# Custom port (Windows PowerShell)
$env:PORT=4000; node web/server.mjs
```

```bash
# Custom port (Linux / macOS)
PORT=4000 node web/server.mjs
```

Open **http://127.0.0.1:3000** (or your chosen port) in your browser. Press `Ctrl+C` in the terminal to stop the server and terminate the engine process cleanly.

### Controls & Features

- **Moving pieces:** Drag-and-drop **or** click-to-move with legal-move dots, capture rings, last-move highlight, and red king-in-check glow.
- **Promotion:** A piece picker modal (`Q` / `R` / `B` / `N`) appears automatically when a pawn reaches the last rank.
- **Play modes:** `You play White vs Engine`, `You play Black vs Engine`, `Human vs Human`, and `Engine vs Engine` (with `Pause AI` / `Resume AI`).
- **Engine controls:** Search Depth slider (`1–8`), Move Time Cap (`No cap`, `0.5 s`, `1.5 s`, `3.0 s`, `5.0 s`), `Engine Move` (play best move now), and `Show Best Arrow` (analyze & draw blue PV arrow without moving).
- **Analysis & history:** Vertical eval bar (White POV), Engine Analysis card (`Score`, `Depth`, `Nodes`, `NPS`, `PV`), captured pieces with material balance, and scrollable numbered SAN move list.
- **Board options:** 3 themes (`Emerald Slate`, `Classic Wood`, `Midnight Blue`), `Sound On` / `Muted` toggle (Web Audio API), `Flip Board`, `Undo` (automatically undoes 2 half-moves when playing vs. engine), `New Game`, `Copy` FEN, and `Load` custom FEN.
- **Keyboard shortcuts:** `U` undo · `F` flip board · `N` new game.

### Local Bridge API

All requests are served from `127.0.0.1` only, serialized to the engine over stdin/stdout, and sanitized against UCI command injection and path traversal.

| Endpoint | Body | Description |
|---|---|---|
| `GET /api/state` | — | Return current board state, FEN, status, eval, legal moves, history, and last engine info |
| `POST /api/new` | `{ "fen"?: "..." }` | Start a new game (or load and validate a custom FEN) |
| `POST /api/move` | `{ "uci": "e2e4" }` | Validate and apply a move via the C++ engine |
| `POST /api/undo` | `{ "count"?: 1 }` | Undo 1 or 2 half-moves and resynchronize full repetition/50-move history |
| `POST /api/engine` | `{ "depth"?: 5, "movetime"?: 0, "apply"?: true }` | Run engine search (set `apply: false` for hint arrow only) |

*(Note: Swap only `web/public/engine-client.js` for an Emscripten WASM Web Worker to host the exact same frontend statically on GitHub Pages — already wired up via `web/wasm/` and `.github/workflows/pages.yml`!)*

## Deploying to GitHub Pages (WebAssembly)

ChessCPP compiles `chess_core` + `src/wasm_api.cpp` to **WebAssembly** using Emscripten inside GitHub Actions and deploys a 100% static site (runs directly inside each visitor's browser via a Web Worker — free forever, zero backend server, no sleep/cold starts).

### One-Time GitHub Setup
1. Merge the `feat/wasm-pages` branch into `main` on GitHub.
2. In your GitHub repo, open **Settings → Pages**.
3. Under **Build and deployment → Source**, choose **GitHub Actions**.
4. Push to `main` (or trigger **Actions → Deploy WebAssembly GUI to GitHub Pages → Run workflow**).
5. Your live playable URL will appear at:
   `https://<your-username>.github.io/Chess/` *(for this repo: `https://cosmicion.github.io/Chess/`)*.

### How the WASM Build Works
- `src/wasm_api.cpp` exposes 6 `extern "C"` JSON functions (`chess_init`, `chess_get_state`, `chess_new_game`, `chess_make_move`, `chess_undo`, `chess_search`).
- `web/wasm/worker.js` runs the `.wasm` module inside a background **Web Worker** so deeper searches never freeze board dragging/animations.
- `web/wasm/engine-client.js` implements the exact same 5-method API as `web/public/engine-client.js`, so `.github/workflows/pages.yml` assembles `dist/` cleanly without duplicating any UI code.

## Interactive CLI Commands

Start with `.\chess.exe` (Windows) or `./chess` (Linux/macOS). Moves use coordinate/UCI format (`e2e4`, `g1f3`, `e7e8q`; case-insensitive).

| Command | Description |
|---|---|
| `<move>` | Make a move (e.g., `e2e4`, `e1g1`, `e7e8q`; 4-char promotion defaults to queen in CLI) |
| `ai [depth]` | Ask the engine to play the current move (optional depth `1–10`; remembers your last depth) |
| `play human` | Two-player hot-seat mode |
| `play white` | Engine plays White, you play Black |
| `play black` | Engine plays Black, you play White |
| `play both` | Engine plays both sides automatically |
| `undo` | Undo the last half-move |
| `history` | Print numbered Standard Algebraic Notation (SAN) move list |
| `eval` | Print static tapered PeSTO evaluation in centipawns (side-to-move POV) |
| `fen` | Print current position FEN |
| `setfen <fen>` | Load a custom position from FEN |
| `perft <depth>` | Run perft divide from the current position (`depth 0–7`) |
| `draw` | End the game in a draw by agreement |
| `resign` | Resign the current game |
| `new` | Reset to the starting position and clear transposition table |
| `uci` | Switch into UCI protocol mode inside the current session |
| `help` | Print command list |
| `quit` / `exit` | Exit the program |

### Example CLI Session

*(Illustrative output — exact engine reply, score, and node count vary with position and depth.)*

```text
White to move: e2e4
Black to move: ai 5
Engine (Black) plays c7c5 (c5) [depth 5, score -32, nodes ...]
White to move: history
1. e4 c5
White to move: eval
White to move: quit
```

Input is read line-by-line with `std::getline`, so piping scripted games works cleanly and exits on EOF:

```powershell
"f2f3`ne7e5`ng2g4`nd8h4`nhistory`nquit" | .\chess.exe
```

## UCI Protocol Commands

Start with `.\chess.exe --uci` (Windows) or `./chess --uci` (Linux/macOS).

| Command | Description |
|---|---|
| `uci` | Identify engine (`ChessCPP 1.0`), print `Hash` option, and reply `uciok` |
| `isready` | Reply `readyok` |
| `setoption name Hash value <MB>` | Resize transposition table (`1–256 MB`, default `16`) |
| `ucinewgame` | Clear transposition table/heuristics and reset to startpos |
| `position startpos [moves <m1> ...]` | Load starting position and optionally replay UCI moves |
| `position fen <fen> [moves <m1> ...]` | Load a FEN position and optionally replay UCI moves |
| `go [depth <d>] [movetime <ms>] [nodes <n>] [infinite]` | Search and print `info ...` lines followed by `bestmove <uci>` (defaults to `depth 6` when omitted) |
| `quit` | Exit UCI loop cleanly |

### Custom Debug & Bridge Commands

Ignored by standard chess GUIs, useful for debugging and used by `web/server.mjs`:

| Command | Description |
|---|---|
| `d` | Print ASCII board, current FEN, and 64-bit Zobrist hash |
| `perft <depth>` | Print perft divide node counts from the current position |
| `state` | Print single-line JSON with `fen`, `side`, `status`, `inCheck`, `checkSquare`, White-POV `eval`, clocks, and `legalMoves` |
| `move <uci>` | Validate and apply a strict UCI move, printing JSON (`ok`, `uci`, `san`, flags, or `error`) |
| `setfen <fen>` | Load and validate a FEN string, printing JSON (`ok` or `error`) |

### Piped UCI Example

```powershell
"uci`nisready`nposition startpos moves e2e4 e7e5`ngo depth 5`nquit" | .\chess.exe --uci
```

## Running Tests & Perft Benchmarks

```powershell
# Run offline unit + Perft test suite (10 suites)
.\chess_tests.exe
# or:
mingw32-make test      # Windows
make test              # Linux / macOS
```

The test suite verifies:
- Type helpers, FEN round-trips, and strict invalid-FEN rejection
- Castling legality, path attacks, and rook-capture right revocation
- En passant capture, 1-ply expiry, and horizontal pin detection
- Promotion (`q/r/b/n`), capture-promotion, case-insensitive UCI, and invalid-input messages
- Checkmate, stalemate, 50-move rule (with checkmate precedence), insufficient material (including bishop square colors), and threefold repetition
- Bitboard/mailbox/Zobrist `validateConsistency()` across make/unmake trees
- SAN disambiguation and castling notation
- Exact Perft node counts: **Startpos (D1–D4)**, **Kiwipete (D1–D3)**, **Position 3 (D1–D4)**, **Position 4 (D1–D3)**, and **Position 5 (D1–D3)**
- Static evaluation symmetry, mate-in-1 search, hanging-queen capture, and UCI/JSON protocol round-trips

### Verified Perft Benchmarks

Measured locally (`g++ 6.3.0 -std=c++17 -O2`, MinGW 32-bit, ray-based sliding attacks prior to Magic Bitboards):

| Position | Depth | Nodes | Time | Throughput |
|---|---:|---:|---:|---:|
| Starting position | 4 | `197,281` | `13 ms` | `~15.2M nps` |
| Starting position | 5 | `4,865,609` | `239 ms` | `~20.4M nps` |

## Using With Arena / CuteChess

1. Register `d:\CODING\github\Chess\chess.exe` (or `./chess`) as a **UCI** engine.
2. Set command-line arguments to `--uci`.
3. Choose a **fixed depth** (e.g., `5–7`) or **fixed move time** (e.g., `1000 ms`) — clock parameters `wtime`/`btime`/`winc`/`binc` are not yet implemented in `uci.cpp`.

## Troubleshooting

- **`Engine binary not found` when running `node web/server.mjs`:** Build `chess.exe` / `chess` in the repo root first with `mingw32-make` (Windows) or `make` (Linux/macOS).
- **`EADDRINUSE` on port 3000:** Stop the previous server or run on another port (`$env:PORT=4000; node web/server.mjs` in PowerShell, or `PORT=4000 node web/server.mjs` on Linux/macOS).
- **`node` not recognized:** Install Node.js 18+ from https://nodejs.org (required only for the Web GUI).
- **`mingw32-make` / `g++` not found on Windows:** Install MinGW/MSYS2 UCRT64 and ensure its `bin/` directory is on your `PATH`, then restart your terminal.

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
│   ├── uci.h               # UCI protocol + JSON bridge loop
│   └── cli.h               # Interactive terminal loop
├── src/                    # Library and executable implementations
├── tests/test_main.cpp     # Unit, consistency, Perft, search, and UCI tests
├── web/                    # Zero-dependency Web GUI (local bridge + WASM adapter)
│   ├── server.mjs          # Localhost HTTP ↔ chess --uci bridge server
│   ├── public/             # Board UI, inline SVG pieces, themes, HTTP adapter
│   └── wasm/               # Web Worker & Emscripten WASM adapter for GitHub Pages
├── .github/workflows/
│   ├── ci.yml              # Build & test matrix (Linux GCC/ASan + Windows MSVC)
│   └── pages.yml           # Emscripten WASM build & GitHub Pages deploy
├── .clang-format
├── CMakeLists.txt
├── Makefile
├── ARCHITECTURE.md         # Beginner-friendly deep dive with Mermaid diagrams
└── README.md
```

## Planned Upgrades

- **Magic Bitboards** behind `bb::rookAttacks` / `bb::bishopAttacks` (drop-in API seam) and pinned-piece legal move generation
- **Search strength:** PVS, null-move pruning, LMR, aspiration windows, check extensions, SEE, and full UCI time management (`wtime`/`btime`/`winc`/`binc`)
- **Evaluation:** mobility, pawn structure, king safety, and Texel tuning
- **Benchmarking:** CuteChess CLI SPRT self-play and Elo measurement against baseline engines
- **Deployment:** Swap `web/public/engine-client.js` for an Emscripten WebAssembly worker to host the GUI on GitHub Pages

## Tech Stack

- **Engine:** C++17 (strict `-Wall -Wextra -pedantic`, zero external dependencies)
- **Web GUI:** Node.js 18+ built-ins (`http`, `child_process`, `readline`), vanilla HTML/CSS/ES modules, inline SVGs, Web Audio API
- **Build:** CMake 3.16+ and cross-platform GNU Make
- **CI:** GitHub Actions (Linux GCC Release + ASan/UBSan, Windows MSVC Release)

## License

This project is for educational purposes.
