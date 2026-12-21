import { engineClient } from "./engine-client.js";
import { PIECE_SVGS } from "./pieces.js";

const FILES = ["a", "b", "c", "d", "e", "f", "g", "h"];
const START_COUNTS = { P: 8, N: 2, B: 2, R: 2, Q: 1, K: 1, p: 8, n: 2, b: 2, r: 2, q: 1, k: 1 };
const PIECE_ORDER = ["Q", "R", "B", "N", "P"];
const MAT_VALUE = { P: 1, N: 3, B: 3, R: 5, Q: 9, K: 0 };

const STATUS_MESSAGES = {
  checkmate: "Checkmate",
  stalemate: "Stalemate",
  draw_fifty_move: "Draw (50-move rule)",
  draw_insufficient_material: "Draw (Insufficient material)",
  draw_threefold_repetition: "Draw (Threefold repetition)",
};

const app = {
  state: null,
  history: [],
  lastMove: null,
  lastEngine: null,
  flipped: false,
  selectedSquare: null,
  dragSource: null,
  pendingPromo: null, // { from, to }
  busy: false,
  aiLoopActive: false,
  soundEnabled: true,
  audioCtx: null,
  hintArrow: null,
  gameOverDismissed: false,
};

const el = {
  board: document.getElementById("board"),
  arrowLayer: document.getElementById("arrowLayer"),
  evalFill: document.getElementById("evalFill"),
  evalLabel: document.getElementById("evalLabel"),
  connectionDot: document.getElementById("connectionDot"),
  connectionText: document.getElementById("connectionText"),
  statusHeadline: document.getElementById("statusHeadline"),
  turnSwatch: document.getElementById("turnSwatch"),
  topAvatar: document.getElementById("topAvatar"),
  topName: document.getElementById("topName"),
  topBadge: document.getElementById("topBadge"),
  topCaptured: document.getElementById("topCaptured"),
  bottomAvatar: document.getElementById("bottomAvatar"),
  bottomName: document.getElementById("bottomName"),
  bottomBadge: document.getElementById("bottomBadge"),
  bottomCaptured: document.getElementById("bottomCaptured"),
  errorBanner: document.getElementById("errorBanner"),
  modeSelect: document.getElementById("modeSelect"),
  depthRange: document.getElementById("depthRange"),
  depthValue: document.getElementById("depthValue"),
  timeSelect: document.getElementById("timeSelect"),
  newGameBtn: document.getElementById("newGameBtn"),
  undoBtn: document.getElementById("undoBtn"),
  flipBtn: document.getElementById("flipBtn"),
  askAiBtn: document.getElementById("askAiBtn"),
  hintBtn: document.getElementById("hintBtn"),
  pauseAiBtn: document.getElementById("pauseAiBtn"),
  themeSelect: document.getElementById("themeSelect"),
  soundToggle: document.getElementById("soundToggle"),
  statScore: document.getElementById("statScore"),
  statDepth: document.getElementById("statDepth"),
  statNodes: document.getElementById("statNodes"),
  statNps: document.getElementById("statNps"),
  statPv: document.getElementById("statPv"),
  moveHistory: document.getElementById("moveHistory"),
  fenDisplay: document.getElementById("fenDisplay"),
  fenLoadInput: document.getElementById("fenLoadInput"),
  loadFenBtn: document.getElementById("loadFenBtn"),
  copyFenBtn: document.getElementById("copyFenBtn"),
  promoModal: document.getElementById("promoModal"),
  promoChoices: document.getElementById("promoChoices"),
  promoCancel: document.getElementById("promoCancel"),
  gameOverModal: document.getElementById("gameOverModal"),
  gameOverTitle: document.getElementById("gameOverTitle"),
  gameOverDetail: document.getElementById("gameOverDetail"),
  gameOverNewBtn: document.getElementById("gameOverNewBtn"),
  gameOverDismissBtn: document.getElementById("gameOverDismissBtn"),
};

function parseBoard(fen) {
  const placement = fen.split(" ")[0];
  const board = {};
  const ranks = placement.split("/");
  for (let rIdx = 0; rIdx < 8; rIdx++) {
    const rankNum = 8 - rIdx;
    let fileIdx = 0;
    for (const ch of ranks[rIdx]) {
      if (ch >= "1" && ch <= "8") {
        fileIdx += Number(ch);
      } else {
        board[`${FILES[fileIdx]}${rankNum}`] = ch;
        fileIdx++;
      }
    }
  }
  return board;
}

function isWhitePiece(ch) {
  return ch && ch === ch.toUpperCase();
}

function isOwnPiece(ch, side) {
  if (!ch) return false;
  return side === "w" ? isWhitePiece(ch) : !isWhitePiece(ch);
}

function isGameOverStatus(status) {
  return Boolean(STATUS_MESSAGES[status]);
}

function isEngineTurn() {
  if (!app.state || isGameOverStatus(app.state.status)) return false;
  const mode = el.modeSelect.value;
  if (mode === "human-white") return app.state.side === "b";
  if (mode === "human-black") return app.state.side === "w";
  if (mode === "ai-both") return app.aiLoopActive;
  return false;
}

function showError(msg) {
  if (!msg) {
    el.errorBanner.classList.add("hidden");
    el.errorBanner.textContent = "";
    return;
  }
  el.errorBanner.textContent = msg;
  el.errorBanner.classList.remove("hidden");
  clearTimeout(showError._t);
  showError._t = setTimeout(() => el.errorBanner.classList.add("hidden"), 4500);
}

function setConnection(status, text) {
  el.connectionDot.className = `dot ${status}`;
  el.connectionText.textContent = text;
}

function playSound(kind) {
  if (!app.soundEnabled) return;
  try {
    if (!app.audioCtx) {
      app.audioCtx = new (window.AudioContext || window.webkitAudioContext)();
    }
    const ctx = app.audioCtx;
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.connect(gain);
    gain.connect(ctx.destination);

    if (kind === "capture") {
      osc.type = "triangle";
      osc.frequency.setValueAtTime(220, now);
      osc.frequency.exponentialRampToValueAtTime(95, now + 0.08);
      gain.gain.setValueAtTime(0.18, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.09);
    } else if (kind === "check") {
      osc.type = "sine";
      osc.frequency.setValueAtTime(520, now);
      osc.frequency.exponentialRampToValueAtTime(380, now + 0.14);
      gain.gain.setValueAtTime(0.15, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.16);
    } else if (kind === "gameover") {
      osc.type = "triangle";
      osc.frequency.setValueAtTime(440, now);
      osc.frequency.setValueAtTime(330, now + 0.12);
      gain.gain.setValueAtTime(0.14, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.35);
    } else {
      osc.type = "sine";
      osc.frequency.setValueAtTime(320, now);
      osc.frequency.exponentialRampToValueAtTime(160, now + 0.055);
      gain.gain.setValueAtTime(0.12, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.065);
    }
    osc.start(now);
    osc.stop(now + 0.36);
  } catch {
    // AudioContext blocked or unavailable.
  }
}

function formatScoreWhite(cp, mate) {
  if (mate !== null && mate !== undefined) {
    return mate > 0 ? `M${mate}` : `-M${Math.abs(mate)}`;
  }
  const pawns = (cp ?? 0) / 100;
  return `${pawns >= 0 ? "+" : ""}${pawns.toFixed(2)}`;
}

function formatCompactNum(n) {
  if (!n) return "-";
  if (n >= 1e6) return `${(n / 1e6).toFixed(2)}M`;
  if (n >= 1e3) return `${(n / 1e3).toFixed(1)}k`;
  return String(n);
}

function updateEvalBar() {
  if (!app.state) return;
  let cp = app.state.eval;
  let mate = null;
  if (app.lastEngine) {
    if (app.lastEngine.whiteMate !== null && app.lastEngine.whiteMate !== undefined) {
      mate = app.lastEngine.whiteMate;
    } else if (app.lastEngine.whiteScoreCp !== null && app.lastEngine.whiteScoreCp !== undefined) {
      cp = app.lastEngine.whiteScoreCp;
    }
  }

  let whitePercent = 50;
  let label = "0.0";
  if (mate !== null) {
    whitePercent = mate > 0 ? 100 : 0;
    label = `M${Math.abs(mate)}`;
  } else {
    whitePercent = 50 + 50 * Math.tanh(cp / 450);
    label = `${cp >= 0 ? "+" : ""}${(cp / 100).toFixed(1)}`;
  }

  const isNarrow = window.matchMedia("(max-width: 960px)").matches;
  if (isNarrow) {
    el.evalFill.style.width = `${whitePercent}%`;
    el.evalFill.style.height = "100%";
  } else {
    el.evalFill.style.height = `${whitePercent}%`;
    el.evalFill.style.width = "100%";
  }

  el.evalLabel.textContent = label;
  el.evalLabel.classList.toggle("dark-side", whitePercent < 50);
}

function updateCaptured(board) {
  const counts = {};
  for (const ch of Object.values(board)) {
    counts[ch] = (counts[ch] || 0) + 1;
  }

  let whiteMat = 0;
  let blackMat = 0;
  let capByWhite = "";
  let capByBlack = "";

  for (const p of PIECE_ORDER) {
    const wOn = counts[p] || 0;
    const bOn = counts[p.toLowerCase()] || 0;
    whiteMat += wOn * MAT_VALUE[p];
    blackMat += bOn * MAT_VALUE[p];

    const missingB = START_COUNTS[p.toLowerCase()] - bOn;
    for (let i = 0; i < missingB; i++) {
      capByWhite += `<span class="captured-icon">${PIECE_SVGS[p.toLowerCase()]}</span>`;
    }
    const missingW = START_COUNTS[p] - wOn;
    for (let i = 0; i < missingW; i++) {
      capByBlack += `<span class="captured-icon">${PIECE_SVGS[p]}</span>`;
    }
  }

  const diff = whiteMat - blackMat;
  const whiteHtml = capByWhite + (diff > 0 ? `<span class="mat-diff">+${diff}</span>` : "");
  const blackHtml = capByBlack + (diff < 0 ? `<span class="mat-diff">+${-diff}</span>` : "");

  const mode = el.modeSelect.value;
  const whiteRole = mode === "human-black" || mode === "ai-both" ? "Engine" : "You";
  const blackRole = mode === "human-white" || mode === "ai-both" ? "Engine" : "You";

  const topIsWhite = app.flipped;
  el.topAvatar.className = `player-avatar ${topIsWhite ? "white" : "black"}`;
  el.topAvatar.textContent = topIsWhite ? "W" : "B";
  el.topName.textContent = topIsWhite ? "White" : "Black";
  el.topBadge.textContent = topIsWhite ? whiteRole : blackRole;
  el.topCaptured.innerHTML = topIsWhite ? whiteHtml : blackHtml;

  el.bottomAvatar.className = `player-avatar ${topIsWhite ? "black" : "white"}`;
  el.bottomAvatar.textContent = topIsWhite ? "B" : "W";
  el.bottomName.textContent = topIsWhite ? "Black" : "White";
  el.bottomBadge.textContent = topIsWhite ? blackRole : whiteRole;
  el.bottomCaptured.innerHTML = topIsWhite ? blackHtml : whiteHtml;
}

function squareToCenter(sq) {
  const file = FILES.indexOf(sq[0]);
  const rank = Number(sq[1]) - 1;
  const col = app.flipped ? 7 - file : file;
  const row = app.flipped ? rank : 7 - rank;
  return { x: col * 100 + 50, y: row * 100 + 50 };
}

function renderArrow() {
  const existing = el.arrowLayer.querySelector("line");
  if (existing) existing.remove();
  if (!app.hintArrow || app.hintArrow.length < 4) return;

  const from = squareToCenter(app.hintArrow.slice(0, 2));
  const to = squareToCenter(app.hintArrow.slice(2, 4));
  const line = document.createElementNS("http://www.w3.org/2000/svg", "line");
  line.setAttribute("x1", String(from.x));
  line.setAttribute("y1", String(from.y));
  line.setAttribute("x2", String(to.x));
  line.setAttribute("y2", String(to.y));
  line.setAttribute("stroke", "rgba(56, 189, 248, 0.85)");
  line.setAttribute("stroke-width", "14");
  line.setAttribute("stroke-linecap", "round");
  line.setAttribute("marker-end", "url(#arrowHead)");
  el.arrowLayer.appendChild(line);
}

function renderHistory() {
  if (app.history.length === 0) {
    el.moveHistory.innerHTML = '<div class="history-empty">No moves yet.</div>';
    return;
  }

  let html = "";
  for (let i = 0; i < app.history.length; i += 2) {
    const num = Math.floor(i / 2) + 1;
    const wMove = app.history[i];
    const bMove = app.history[i + 1];
    const wLatest = i === app.history.length - 1 ? "latest" : "";
    const bLatest = i + 1 === app.history.length - 1 ? "latest" : "";
    html += `<div class="history-row">
      <span class="move-num mono">${num}.</span>
      <span class="move-cell mono ${wLatest}">${wMove.san}</span>
      <span class="move-cell mono ${bLatest}">${bMove ? bMove.san : ""}</span>
    </div>`;
  }
  el.moveHistory.innerHTML = html;
  el.moveHistory.scrollTop = el.moveHistory.scrollHeight;
}

function renderEngineStats() {
  if (!app.lastEngine) {
    el.statScore.textContent = app.state ? formatScoreWhite(app.state.eval, null) : "0.00";
    el.statDepth.textContent = "-";
    el.statNodes.textContent = "-";
    el.statNps.textContent = "-";
    el.statPv.textContent = "-";
    return;
  }
  el.statScore.textContent = formatScoreWhite(app.lastEngine.whiteScoreCp, app.lastEngine.whiteMate);
  el.statDepth.textContent = String(app.lastEngine.depth || "-");
  el.statNodes.textContent = formatCompactNum(app.lastEngine.nodes);
  el.statNps.textContent = formatCompactNum(app.lastEngine.nps);
  el.statPv.textContent = app.lastEngine.pv && app.lastEngine.pv.length > 0
    ? app.lastEngine.pv.join(" ")
    : "-";
}

function renderStatus() {
  if (!app.state) return;
  const sideName = app.state.side === "w" ? "White" : "Black";
  el.turnSwatch.className = `turn-swatch ${app.state.side === "w" ? "white" : "black"}`;

  if (isGameOverStatus(app.state.status)) {
    const title = STATUS_MESSAGES[app.state.status];
    let detail = "";
    if (app.state.status === "checkmate") {
      const winner = app.state.side === "w" ? "Black" : "White";
      detail = `${winner} wins by checkmate.`;
    } else if (app.state.status === "stalemate") {
      detail = "No legal moves available - draw.";
    } else {
      detail = "The game ended in a draw.";
    }
    el.statusHeadline.textContent = title;
    if (!app.gameOverDismissed) {
      el.gameOverTitle.textContent = title;
      el.gameOverDetail.textContent = detail;
      el.gameOverModal.classList.remove("hidden");
    }
  } else {
    el.gameOverModal.classList.add("hidden");
    el.statusHeadline.textContent = app.state.inCheck
      ? `${sideName} to move (Check!)`
      : `${sideName} to move`;
  }

  el.undoBtn.disabled = app.busy || app.history.length === 0;
  el.askAiBtn.disabled = app.busy || isGameOverStatus(app.state.status);
  el.hintBtn.disabled = app.busy || isGameOverStatus(app.state.status);
  el.fenDisplay.value = app.state.fen;
}

function legalTargetsFor(sq) {
  if (!app.state || !sq) return [];
  const targets = new Set();
  for (const m of app.state.legalMoves) {
    if (m.slice(0, 2) === sq) {
      targets.add(m.slice(2, 4));
    }
  }
  return Array.from(targets);
}

function renderBoard() {
  if (!app.state) return;
  const board = parseBoard(app.state.fen);
  const targets = new Set(legalTargetsFor(app.selectedSquare));
  const lastFrom = app.lastMove ? app.lastMove.slice(0, 2) : null;
  const lastTo = app.lastMove ? app.lastMove.slice(2, 4) : null;

  el.board.innerHTML = "";

  for (let row = 0; row < 8; row++) {
    for (let col = 0; col < 8; col++) {
      const rankIdx = app.flipped ? row : 7 - row;
      const fileIdx = app.flipped ? 7 - col : col;
      const sq = `${FILES[fileIdx]}${rankIdx + 1}`;
      const isLight = (rankIdx + fileIdx) % 2 === 1;
      const piece = board[sq] || null;

      const cell = document.createElement("div");
      cell.className = `square ${isLight ? "light" : "dark"}`;
      cell.dataset.square = sq;

      if (sq === lastFrom || sq === lastTo) cell.classList.add("last-move");
      if (sq === app.selectedSquare) cell.classList.add("selected");
      if (app.state.checkSquare === sq) cell.classList.add("in-check");
      if (targets.has(sq)) {
        cell.classList.add(piece || isEnPassantTarget(app.state.fen, app.selectedSquare, sq, board)
          ? "legal-capture"
          : "legal-dot");
      }

      if (col === 0) {
        const rankLabel = document.createElement("span");
        rankLabel.className = "coord coord-rank";
        rankLabel.textContent = String(rankIdx + 1);
        cell.appendChild(rankLabel);
      }
      if (row === 7) {
        const fileLabel = document.createElement("span");
        fileLabel.className = "coord coord-file";
        fileLabel.textContent = FILES[fileIdx];
        cell.appendChild(fileLabel);
      }

      if (piece) {
        const pEl = document.createElement("div");
        pEl.className = "piece";
        pEl.innerHTML = PIECE_SVGS[piece];
        pEl.draggable = !app.busy && !isGameOverStatus(app.state.status) &&
                        !isEngineTurn() && isOwnPiece(piece, app.state.side);
        pEl.addEventListener("dragstart", (ev) => {
          if (!pEl.draggable) {
            ev.preventDefault();
            return;
          }
          app.dragSource = sq;
          app.selectedSquare = sq;
          ev.dataTransfer.setData("text/plain", sq);
          ev.dataTransfer.effectAllowed = "move";
          // Highlight targets after current drag snapshot starts.
          requestAnimationFrame(() => highlightSelection(sq));
        });
        pEl.addEventListener("dragend", () => {
          app.dragSource = null;
          el.board.querySelectorAll(".drag-over").forEach((n) => n.classList.remove("drag-over"));
        });
        cell.appendChild(pEl);
      }

      cell.addEventListener("click", () => onSquareClick(sq));
      cell.addEventListener("dragover", (ev) => {
        if (!app.dragSource) return;
        ev.preventDefault();
        cell.classList.add("drag-over");
      });
      cell.addEventListener("dragleave", () => cell.classList.remove("drag-over"));
      cell.addEventListener("drop", (ev) => {
        ev.preventDefault();
        cell.classList.remove("drag-over");
        const from = ev.dataTransfer.getData("text/plain") || app.dragSource;
        app.dragSource = null;
        if (from && from !== sq) {
          attemptMove(from, sq);
        }
      });

      el.board.appendChild(cell);
    }
  }

  updateCaptured(board);
  renderArrow();
}

function highlightSelection(sq) {
  const board = parseBoard(app.state.fen);
  const targets = new Set(legalTargetsFor(sq));
  el.board.querySelectorAll(".square").forEach((node) => {
    const nSq = node.dataset.square;
    node.classList.toggle("selected", nSq === sq);
    node.classList.remove("legal-dot", "legal-capture");
    if (targets.has(nSq)) {
      node.classList.add(
        board[nSq] || isEnPassantTarget(app.state.fen, sq, nSq, board)
          ? "legal-capture"
          : "legal-dot"
      );
    }
  });
}

function isEnPassantTarget(fen, from, to, board) {
  if (!from || !to) return false;
  const ep = fen.split(" ")[3];
  const piece = board[from];
  return (piece === "P" || piece === "p") && ep === to;
}

function renderAll() {
  renderBoard();
  renderHistory();
  renderEngineStats();
  renderStatus();
  updateEvalBar();
}

function applySnapshot(data) {
  app.state = data.state;
  app.history = data.history || [];
  app.lastMove = data.lastMove || null;
  if (data.lastEngine !== undefined) {
    app.lastEngine = data.lastEngine;
  }
  app.selectedSquare = null;
  renderAll();
}

function onSquareClick(sq) {
  if (app.busy || !app.state || isGameOverStatus(app.state.status) || isEngineTurn()) return;
  const board = parseBoard(app.state.fen);
  const piece = board[sq];

  if (!app.selectedSquare) {
    if (isOwnPiece(piece, app.state.side)) {
      app.selectedSquare = sq;
      renderBoard();
    }
    return;
  }

  if (sq === app.selectedSquare) {
    app.selectedSquare = null;
    renderBoard();
    return;
  }

  const targets = legalTargetsFor(app.selectedSquare);
  if (targets.includes(sq)) {
    attemptMove(app.selectedSquare, sq);
  } else if (isOwnPiece(piece, app.state.side)) {
    app.selectedSquare = sq;
    renderBoard();
  } else {
    app.selectedSquare = null;
    renderBoard();
  }
}

function attemptMove(from, to) {
  const candidates = app.state.legalMoves.filter(
    (m) => m.slice(0, 2) === from && m.slice(2, 4) === to
  );
  if (candidates.length === 0) {
    app.selectedSquare = null;
    renderBoard();
    return;
  }

  if (candidates.some((m) => m.length === 5)) {
    openPromotionPicker(from, to, app.state.side);
    return;
  }
  submitMove(candidates[0]);
}

function openPromotionPicker(from, to, side) {
  app.pendingPromo = { from, to };
  el.promoChoices.innerHTML = "";
  const pieces = ["q", "r", "b", "n"];
  for (const p of pieces) {
    const key = side === "w" ? p.toUpperCase() : p;
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "promo-btn";
    btn.title = p.toUpperCase();
    btn.innerHTML = PIECE_SVGS[key];
    btn.addEventListener("click", () => {
      el.promoModal.classList.add("hidden");
      const { from: f, to: t } = app.pendingPromo;
      app.pendingPromo = null;
      submitMove(`${f}${t}${p}`);
    });
    el.promoChoices.appendChild(btn);
  }
  el.promoModal.classList.remove("hidden");
}

async function submitMove(uci) {
  app.busy = true;
  app.hintArrow = null;
  showError("");
  renderStatus();

  try {
    const data = await engineClient.makeMove(uci);
    if (!data.ok) {
      showError(data.error || "Illegal move.");
      if (data.state) applySnapshot(data);
      return;
    }
    app.gameOverDismissed = false;
    applySnapshot(data);

    if (isGameOverStatus(data.state.status)) {
      playSound("gameover");
    } else if (data.state.inCheck) {
      playSound("check");
    } else if (data.move && data.move.capture) {
      playSound("capture");
    } else {
      playSound("move");
    }
  } catch (err) {
    showError(err.message);
    setConnection("offline", "Engine Error");
  } finally {
    app.busy = false;
    renderStatus();
    renderBoard();
    maybeTriggerEngine();
  }
}

async function runEngineMove(apply = true) {
  if (app.busy || !app.state || isGameOverStatus(app.state.status)) return;
  app.busy = true;
  showError("");
  setConnection("thinking", "Thinking...");
  renderStatus();

  try {
    const depth = Number(el.depthRange.value) || 5;
    const movetime = Number(el.timeSelect.value) || 0;
    const data = await engineClient.search({ depth, movetime, apply });
    if (!data.ok) {
      showError(data.error || "Engine search failed.");
      return;
    }
    app.gameOverDismissed = false;
    app.hintArrow = apply ? null : data.engine.bestMove;
    applySnapshot(data);

    if (apply) {
      if (isGameOverStatus(data.state.status)) {
        playSound("gameover");
        app.aiLoopActive = false;
      } else if (data.state.inCheck) {
        playSound("check");
      } else if (data.engine && data.engine.capture) {
        playSound("capture");
      } else {
        playSound("move");
      }
    }
    setConnection("online", "Engine Ready");
  } catch (err) {
    showError(err.message);
    app.aiLoopActive = false;
    setConnection("offline", "Engine Error");
  } finally {
    app.busy = false;
    updatePauseButton();
    renderStatus();
    renderBoard();
  }

  if (apply && el.modeSelect.value === "ai-both" && app.aiLoopActive && !isGameOverStatus(app.state.status)) {
    setTimeout(() => runEngineMove(true), 220);
  }
}

function maybeTriggerEngine() {
  if (app.busy || !app.state || isGameOverStatus(app.state.status)) return;
  if (isEngineTurn()) {
    setTimeout(() => runEngineMove(true), 120);
  }
}

function updatePauseButton() {
  const isAiBoth = el.modeSelect.value === "ai-both";
  el.pauseAiBtn.classList.toggle("hidden", !isAiBoth);
  el.pauseAiBtn.textContent = app.aiLoopActive ? "Pause AI" : "Resume AI";
}

async function startNewGame(fen = "") {
  app.aiLoopActive = false;
  app.hintArrow = null;
  app.gameOverDismissed = false;
  app.busy = true;
  showError("");
  try {
    const data = await engineClient.newGame(fen);
    if (!data.ok) {
      showError(data.error || "Invalid FEN.");
      return;
    }
    applySnapshot(data);
    setConnection("online", "Engine Ready");
    if (el.modeSelect.value === "ai-both") {
      app.aiLoopActive = true;
    }
    updatePauseButton();
  } catch (err) {
    showError(err.message);
    setConnection("offline", "Disconnected");
  } finally {
    app.busy = false;
    renderStatus();
    renderBoard();
    maybeTriggerEngine();
  }
}

async function handleUndo() {
  if (app.busy || app.history.length === 0) return;
  app.aiLoopActive = false;
  app.hintArrow = null;
  app.gameOverDismissed = false;
  updatePauseButton();

  const mode = el.modeSelect.value;
  let count = 1;
  if ((mode === "human-white" && app.state.side === "w" && app.history.length >= 2) ||
      (mode === "human-black" && app.state.side === "b" && app.history.length >= 2)) {
    count = 2;
  }

  app.busy = true;
  try {
    const data = await engineClient.undo(count);
    applySnapshot(data);
  } catch (err) {
    showError(err.message);
  } finally {
    app.busy = false;
    renderStatus();
    renderBoard();
  }
}

function wireEvents() {
  el.depthRange.addEventListener("input", () => {
    el.depthValue.textContent = `Depth ${el.depthRange.value}`;
  });

  el.themeSelect.addEventListener("change", () => {
    document.body.dataset.theme = el.themeSelect.value;
  });

  el.soundToggle.addEventListener("click", () => {
    app.soundEnabled = !app.soundEnabled;
    el.soundToggle.textContent = app.soundEnabled ? "Sound On" : "Muted";
  });

  el.modeSelect.addEventListener("change", () => {
    const mode = el.modeSelect.value;
    app.flipped = mode === "human-black";
    app.aiLoopActive = mode === "ai-both";
    updatePauseButton();
    renderBoard();
    maybeTriggerEngine();
  });

  el.newGameBtn.addEventListener("click", () => startNewGame(""));
  el.gameOverNewBtn.addEventListener("click", () => startNewGame(""));
  el.gameOverDismissBtn.addEventListener("click", () => {
    app.gameOverDismissed = true;
    el.gameOverModal.classList.add("hidden");
  });

  el.undoBtn.addEventListener("click", handleUndo);

  el.flipBtn.addEventListener("click", () => {
    app.flipped = !app.flipped;
    renderBoard();
  });

  el.askAiBtn.addEventListener("click", () => runEngineMove(true));
  el.hintBtn.addEventListener("click", () => runEngineMove(false));

  el.pauseAiBtn.addEventListener("click", () => {
    app.aiLoopActive = !app.aiLoopActive;
    updatePauseButton();
    if (app.aiLoopActive) maybeTriggerEngine();
  });

  el.promoCancel.addEventListener("click", () => {
    app.pendingPromo = null;
    el.promoModal.classList.add("hidden");
  });

  el.copyFenBtn.addEventListener("click", async () => {
    if (!app.state) return;
    try {
      await navigator.clipboard.writeText(app.state.fen);
      el.copyFenBtn.textContent = "Copied!";
      setTimeout(() => { el.copyFenBtn.textContent = "Copy"; }, 1200);
    } catch {
      el.fenDisplay.select();
    }
  });

  el.loadFenBtn.addEventListener("click", () => {
    const fen = el.fenLoadInput.value.trim();
    if (!fen) {
      showError("Paste a FEN string first.");
      return;
    }
    startNewGame(fen);
  });

  window.addEventListener("resize", updateEvalBar);

  window.addEventListener("keydown", (ev) => {
    if (ev.target.tagName === "INPUT" || ev.target.tagName === "SELECT") return;
    const key = ev.key.toLowerCase();
    if (key === "f") {
      app.flipped = !app.flipped;
      renderBoard();
    } else if (key === "u") {
      handleUndo();
    } else if (key === "n") {
      startNewGame("");
    }
  });
}

async function init() {
  wireEvents();
  try {
    const data = await engineClient.getState();
    applySnapshot(data);
    setConnection("online", "Engine Ready");
    updatePauseButton();
  } catch (err) {
    setConnection("offline", "Disconnected");
    showError(`Could not reach local bridge: ${err.message}`);
  }
}

init();
