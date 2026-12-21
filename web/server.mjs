import { spawn } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import path from "node:path";
import readline from "node:readline";
import { fileURLToPath } from "node:url";

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const ROOT_DIR = path.resolve(__dirname, "..");
const PUBLIC_DIR = path.join(__dirname, "public");
const ENGINE_BIN = path.join(ROOT_DIR, process.platform === "win32" ? "chess.exe" : "chess");
const HOST = "127.0.0.1";
const PORT = Number(process.env.PORT) || 3000;
const MAX_BODY_BYTES = 64 * 1024;
const START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

const MIME_TYPES = {
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".mjs": "application/javascript; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".svg": "image/svg+xml",
  ".png": "image/png",
  ".ico": "image/x-icon",
};

function sanitizeLine(value) {
  return String(value ?? "").replace(/[\r\n\0]/g, " ").trim();
}

function parseInfoLine(line) {
  const tokens = line.trim().split(/\s+/);
  const info = { depth: 0, scoreCp: null, mate: null, nodes: 0, nps: 0, time: 0, pv: [] };
  for (let i = 1; i < tokens.length; i++) {
    const t = tokens[i];
    if (t === "depth" && i + 1 < tokens.length) {
      info.depth = Number(tokens[++i]) || 0;
    } else if (t === "score" && i + 2 < tokens.length) {
      const kind = tokens[++i];
      const val = Number(tokens[++i]) || 0;
      if (kind === "cp") {
        info.scoreCp = val;
        info.mate = null;
      } else if (kind === "mate") {
        info.mate = val;
        info.scoreCp = null;
      }
    } else if (t === "nodes" && i + 1 < tokens.length) {
      info.nodes = Number(tokens[++i]) || 0;
    } else if (t === "nps" && i + 1 < tokens.length) {
      info.nps = Number(tokens[++i]) || 0;
    } else if (t === "time" && i + 1 < tokens.length) {
      info.time = Number(tokens[++i]) || 0;
    } else if (t === "pv") {
      info.pv = tokens.slice(i + 1);
      break;
    }
  }
  return info;
}

class UCIEngine {
  constructor(binaryPath) {
    this.binaryPath = binaryPath;
    this.proc = null;
    this.rl = null;
    this.waiter = null;
    this.queue = Promise.resolve();
    this.ready = false;
  }

  start() {
    if (!fs.existsSync(this.binaryPath)) {
      throw new Error(
        `Engine binary not found at ${this.binaryPath}. Build it first with mingw32-make or cmake.`
      );
    }

    this.proc = spawn(this.binaryPath, ["--uci"], {
      cwd: ROOT_DIR,
      stdio: ["pipe", "pipe", "pipe"],
    });

    this.rl = readline.createInterface({ input: this.proc.stdout });
    this.rl.on("line", (line) => {
      if (!this.waiter) return;
      const w = this.waiter;
      w.lines.push(line);
      if (w.isDone(line)) {
        this.waiter = null;
        clearTimeout(w.timer);
        w.resolve(w.lines);
      }
    });

    this.proc.stderr.on("data", (chunk) => {
      process.stderr.write(`[engine] ${chunk}`);
    });

    this.proc.on("exit", (code, signal) => {
      this.ready = false;
      if (this.waiter) {
        const w = this.waiter;
        this.waiter = null;
        clearTimeout(w.timer);
        w.reject(new Error(`Engine exited unexpectedly (code=${code}, signal=${signal}).`));
      }
    });
  }

  stop() {
    if (!this.proc) return;
    try {
      this.proc.stdin.write("quit\n");
    } catch {
      // Ignore closed pipe during shutdown.
    }
    try {
      this.proc.kill();
    } catch {
      // Ignore already exited process.
    }
    this.proc = null;
  }

  enqueue(fn) {
    const run = this.queue.then(fn, fn);
    this.queue = run.catch(() => {});
    return run;
  }

  sendRaw(command, isDone, timeoutMs = 15000) {
    if (!this.proc || !this.proc.stdin.writable) {
      return Promise.reject(new Error("Engine process is not running."));
    }
    const clean = sanitizeLine(command);
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        if (this.waiter) {
          this.waiter = null;
          reject(new Error(`Timed out waiting for engine response to: ${clean}`));
        }
      }, timeoutMs);

      this.waiter = { lines: [], isDone, resolve, reject, timer };
      this.proc.stdin.write(`${clean}\n`, (err) => {
        if (err && this.waiter) {
          this.waiter = null;
          clearTimeout(timer);
          reject(err);
        }
      });
    });
  }

  async init() {
    await this.enqueue(async () => {
      await this.sendRaw("uci", (line) => line.trim() === "uciok", 5000);
      await this.sendRaw("isready", (line) => line.trim() === "readyok", 5000);
      this.ready = true;
    });
  }

  async syncPosition(baseFen, uciMoves) {
    const posCmd =
      baseFen === START_FEN
        ? "position startpos"
        : `position fen ${sanitizeLine(baseFen)}`;
    const fullCmd =
      uciMoves.length > 0 ? `${posCmd} moves ${uciMoves.map(sanitizeLine).join(" ")}` : posCmd;
    this.proc.stdin.write(`${fullCmd}\n`);
    return this.readStateLocked();
  }

  async readStateLocked() {
    const lines = await this.sendRaw("state", (line) => line.trim().startsWith("{"), 5000);
    return JSON.parse(lines[lines.length - 1]);
  }
}

const engine = new UCIEngine(ENGINE_BIN);
engine.start();

// Single-session game state synchronized with the C++ engine.
let baseFen = START_FEN;
let history = [];
let lastMove = null;
let lastEngine = null;

function buildSnapshot(state) {
  return {
    state,
    baseFen,
    history,
    lastMove,
    lastEngine,
  };
}

function sendJson(res, statusCode, payload) {
  const body = JSON.stringify(payload);
  res.writeHead(statusCode, {
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store",
    "Content-Length": Buffer.byteLength(body),
  });
  res.end(body);
}

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    let total = 0;
    const chunks = [];
    req.on("data", (chunk) => {
      total += chunk.length;
      if (total > MAX_BODY_BYTES) {
        reject(new Error("Request body too large."));
        req.destroy();
        return;
      }
      chunks.push(chunk);
    });
    req.on("end", () => {
      const raw = Buffer.concat(chunks).toString("utf8").trim();
      if (!raw) {
        resolve({});
        return;
      }
      try {
        resolve(JSON.parse(raw));
      } catch {
        reject(new Error("Invalid JSON body."));
      }
    });
    req.on("error", reject);
  });
}

function serveStatic(res, reqPath) {
  const urlPath = reqPath === "/" ? "/index.html" : reqPath;
  let decoded;
  try {
    decoded = decodeURIComponent(urlPath);
  } catch {
    sendJson(res, 400, { error: "Malformed URL path." });
    return;
  }

  const normalized = path.normalize(decoded).replace(/^(\.\.(\/|\\|$))+/, "");
  const filePath = path.resolve(PUBLIC_DIR, `.${normalized}`);
  if (!filePath.startsWith(PUBLIC_DIR + path.sep) && filePath !== path.join(PUBLIC_DIR, "index.html")) {
    sendJson(res, 403, { error: "Forbidden." });
    return;
  }

  fs.readFile(filePath, (err, content) => {
    if (err) {
      sendJson(res, 404, { error: "Not found." });
      return;
    }
    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, {
      "Content-Type": MIME_TYPES[ext] || "application/octet-stream",
      "Cache-Control": "no-store",
    });
    res.end(content);
  });
}

async function handleApi(req, res, pathname) {
  if (req.method === "GET" && pathname === "/api/state") {
    const state = await engine.enqueue(() => engine.readStateLocked());
    sendJson(res, 200, { ok: true, ...buildSnapshot(state) });
    return;
  }

  if (req.method === "POST" && pathname === "/api/new") {
    const body = await readJsonBody(req);
    const requestedFen = typeof body.fen === "string" ? sanitizeLine(body.fen) : "";
    const result = await engine.enqueue(async () => {
      if (!requestedFen) {
        engine.proc.stdin.write("ucinewgame\n");
        await engine.sendRaw("isready", (l) => l.trim() === "readyok", 5000);
        baseFen = START_FEN;
        history = [];
        lastMove = null;
        lastEngine = null;
        const state = await engine.readStateLocked();
        return { ok: true, ...buildSnapshot(state) };
      }

      const lines = await engine.sendRaw(`setfen ${requestedFen}`, (l) => l.trim().startsWith("{"), 5000);
      const parsed = JSON.parse(lines[lines.length - 1]);
      if (!parsed.ok) {
        return { ok: false, error: parsed.error || "Invalid FEN." };
      }
      const state = await engine.readStateLocked();
      baseFen = state.fen;
      history = [];
      lastMove = null;
      lastEngine = null;
      return { ok: true, ...buildSnapshot(state) };
    });

    sendJson(res, result.ok ? 200 : 400, result);
    return;
  }

  if (req.method === "POST" && pathname === "/api/move") {
    const body = await readJsonBody(req);
    const uci = sanitizeLine(body.uci).toLowerCase();
    if (!/^[a-h][1-8][a-h][1-8][qrbn]?$/.test(uci)) {
      sendJson(res, 400, { ok: false, error: "Invalid move format. Use e.g. e2e4 or e7e8q." });
      return;
    }

    const result = await engine.enqueue(async () => {
      const lines = await engine.sendRaw(`move ${uci}`, (l) => l.trim().startsWith("{"), 5000);
      const moveRes = JSON.parse(lines[lines.length - 1]);
      if (!moveRes.ok) {
        const state = await engine.readStateLocked();
        return { ok: false, error: moveRes.error || "Illegal move.", ...buildSnapshot(state) };
      }

      history.push({
        uci: moveRes.uci,
        san: moveRes.san,
        capture: Boolean(moveRes.capture),
        castle: Boolean(moveRes.castle),
        promotion: Boolean(moveRes.promotion),
      });
      lastMove = moveRes.uci;
      lastEngine = null;
      const state = await engine.readStateLocked();
      return { ok: true, move: moveRes, ...buildSnapshot(state) };
    });

    sendJson(res, result.ok ? 200 : 400, result);
    return;
  }

  if (req.method === "POST" && pathname === "/api/undo") {
    const body = await readJsonBody(req);
    const count = Math.max(1, Math.min(2, Number(body.count) || 1));

    const result = await engine.enqueue(async () => {
      const popCount = Math.min(count, history.length);
      for (let i = 0; i < popCount; i++) {
        history.pop();
      }
      lastMove = history.length > 0 ? history[history.length - 1].uci : null;
      lastEngine = null;
      const state = await engine.syncPosition(
        baseFen,
        history.map((m) => m.uci)
      );
      return { ok: true, undone: popCount, ...buildSnapshot(state) };
    });

    sendJson(res, 200, result);
    return;
  }

  if (req.method === "POST" && pathname === "/api/engine") {
    const body = await readJsonBody(req);
    const depth = Math.max(1, Math.min(10, Number(body.depth) || 5));
    const movetime = Math.max(0, Math.min(15000, Number(body.movetime) || 0));
    const applyMove = body.apply !== false;

    const result = await engine.enqueue(async () => {
      const beforeState = await engine.readStateLocked();
      const sideSign = beforeState.side === "w" ? 1 : -1;

      if (beforeState.legalMoves.length === 0) {
        return { ok: false, error: "No legal moves available.", ...buildSnapshot(beforeState) };
      }

      const goCmd = movetime > 0 ? `go depth ${depth} movetime ${movetime}` : `go depth ${depth}`;
      const timeoutMs = Math.max(15000, movetime + 10000);
      const lines = await engine.sendRaw(
        goCmd,
        (line) => line.trim().startsWith("bestmove "),
        timeoutMs
      );

      let latestInfo = { depth: 0, scoreCp: beforeState.eval * sideSign, mate: null, nodes: 0, nps: 0, time: 0, pv: [] };
      let bestMove = "0000";
      for (const line of lines) {
        if (line.startsWith("info ")) {
          const parsed = parseInfoLine(line);
          if (parsed.depth >= latestInfo.depth) {
            latestInfo = parsed;
          }
        } else if (line.startsWith("bestmove ")) {
          bestMove = line.trim().split(/\s+/)[1] || "0000";
        }
      }

      const engineInfo = {
        bestMove,
        san: null,
        depth: latestInfo.depth,
        scoreCp: latestInfo.scoreCp,
        mate: latestInfo.mate,
        whiteScoreCp: latestInfo.scoreCp !== null ? latestInfo.scoreCp * sideSign : null,
        whiteMate: latestInfo.mate !== null ? latestInfo.mate * sideSign : null,
        nodes: latestInfo.nodes,
        nps: latestInfo.nps,
        time: latestInfo.time,
        pv: latestInfo.pv,
      };

      if (applyMove && bestMove !== "0000") {
        const moveLines = await engine.sendRaw(
          `move ${bestMove}`,
          (l) => l.trim().startsWith("{"),
          5000
        );
        const moveRes = JSON.parse(moveLines[moveLines.length - 1]);
        if (moveRes.ok) {
          engineInfo.san = moveRes.san;
          engineInfo.capture = Boolean(moveRes.capture);
          engineInfo.castle = Boolean(moveRes.castle);
          engineInfo.promotion = Boolean(moveRes.promotion);
          history.push({
            uci: moveRes.uci,
            san: moveRes.san,
            capture: Boolean(moveRes.capture),
            castle: Boolean(moveRes.castle),
            promotion: Boolean(moveRes.promotion),
          });
          lastMove = moveRes.uci;
        }
      }

      lastEngine = engineInfo;
      const state = await engine.readStateLocked();
      return { ok: true, engine: engineInfo, ...buildSnapshot(state) };
    });

    sendJson(res, result.ok ? 200 : 400, result);
    return;
  }

  sendJson(res, 404, { ok: false, error: `Unknown endpoint: ${pathname}` });
}

await engine.init();

const server = http.createServer(async (req, res) => {
  try {
    const parsedUrl = new URL(req.url || "/", `http://${HOST}:${PORT}`);
    if (parsedUrl.pathname.startsWith("/api/")) {
      await handleApi(req, res, parsedUrl.pathname);
    } else if (req.method === "GET" || req.method === "HEAD") {
      serveStatic(res, parsedUrl.pathname);
    } else {
      sendJson(res, 405, { error: "Method not allowed." });
    }
  } catch (err) {
    sendJson(res, 500, { ok: false, error: err.message || "Internal server error." });
  }
});

function shutdown() {
  engine.stop();
  server.close(() => process.exit(0));
  setTimeout(() => process.exit(0), 500).unref();
}

process.on("SIGINT", shutdown);
process.on("SIGTERM", shutdown);
process.on("exit", () => engine.stop());

server.listen(PORT, HOST, () => {
  console.log(`ChessCPP Web GUI running at http://${HOST}:${PORT}`);
  console.log(`Connected to engine binary: ${ENGINE_BIN}`);
  console.log("Press Ctrl+C to stop.");
});
