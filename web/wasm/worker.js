// Classic Web Worker hosting the Emscripten-compiled ChessCPP WASM module.
// Runs alpha-beta searches off the main thread so animations/drags stay smooth.

importScripts("./wasm/chess_engine.js");

const ready = createChessEngine({
  locateFile: (file) => `./wasm/${file}`,
}).then((mod) => {
  mod.ccall("chess_init", "string", [], []);
  return mod;
});

function callEngine(mod, method, args) {
  switch (method) {
    case "getState":
      return JSON.parse(mod.ccall("chess_get_state", "string", [], []));
    case "newGame":
      return JSON.parse(mod.ccall("chess_new_game", "string", ["string"], [args.fen || ""]));
    case "makeMove":
      return JSON.parse(mod.ccall("chess_make_move", "string", ["string"], [args.uci || ""]));
    case "undo":
      return JSON.parse(mod.ccall("chess_undo", "string", ["number"], [args.count || 1]));
    case "search":
      return JSON.parse(
        mod.ccall(
          "chess_search",
          "string",
          ["number", "number", "number"],
          [args.depth || 5, args.movetime || 0, args.apply === false ? 0 : 1]
        )
      );
    default:
      throw new Error(`Unknown worker method: ${method}`);
  }
}

self.onmessage = async (event) => {
  const { id, method, args } = event.data || {};
  try {
    const mod = await ready;
    const data = callEngine(mod, method, args || {});
    self.postMessage({ id, ok: true, data });
  } catch (err) {
    self.postMessage({
      id,
      ok: false,
      error: err && err.message ? err.message : String(err),
    });
  }
};
