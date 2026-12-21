// WebAssembly transport adapter matching web/public/engine-client.js.
// Used automatically on GitHub Pages builds so the engine runs 100% client-side.

const worker = new Worker("./worker.js");
let nextId = 1;
const pending = new Map();

worker.onmessage = (event) => {
  const { id, ok, data, error } = event.data || {};
  const entry = pending.get(id);
  if (!entry) return;
  pending.delete(id);
  if (ok) {
    entry.resolve(data);
  } else {
    entry.reject(new Error(error || "WASM worker error"));
  }
};

worker.onerror = (event) => {
  const err = new Error(event.message || "Failed to load WebAssembly chess worker.");
  for (const entry of pending.values()) {
    entry.reject(err);
  }
  pending.clear();
};

function call(method, args = {}) {
  return new Promise((resolve, reject) => {
    const id = nextId++;
    pending.set(id, { resolve, reject });
    worker.postMessage({ id, method, args });
  });
}

export const engineClient = {
  getState() {
    return call("getState");
  },

  newGame(fen = "") {
    return call("newGame", { fen });
  },

  makeMove(uci) {
    return call("makeMove", { uci });
  },

  undo(count = 1) {
    return call("undo", { count });
  },

  search({ depth = 5, movetime = 0, apply = true } = {}) {
    return call("search", { depth, movetime, apply });
  },
};
