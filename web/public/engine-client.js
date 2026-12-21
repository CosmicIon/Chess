// Transport adapter talking to the local Node.js <-> UCI bridge.
// To deploy later on GitHub Pages with Emscripten WebAssembly, swap only this
// module to talk to a WASM Web Worker implementing the same 5 methods.

async function request(path, options = {}) {
  const res = await fetch(path, {
    headers: { "Content-Type": "application/json" },
    ...options,
  });
  const data = await res.json();
  if (!res.ok && !data.state) {
    throw new Error(data.error || `Request failed (${res.status})`);
  }
  return data;
}

export const engineClient = {
  getState() {
    return request("/api/state", { method: "GET" });
  },

  newGame(fen = "") {
    return request("/api/new", {
      method: "POST",
      body: JSON.stringify(fen ? { fen } : {}),
    });
  },

  makeMove(uci) {
    return request("/api/move", {
      method: "POST",
      body: JSON.stringify({ uci }),
    });
  },

  undo(count = 1) {
    return request("/api/undo", {
      method: "POST",
      body: JSON.stringify({ count }),
    });
  },

  search({ depth = 5, movetime = 0, apply = true } = {}) {
    return request("/api/engine", {
      method: "POST",
      body: JSON.stringify({ depth, movetime, apply }),
    });
  },
};
