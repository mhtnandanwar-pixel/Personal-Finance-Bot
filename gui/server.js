const http = require("http");
const fs = require("fs");
const path = require("path");
const { spawn } = require("child_process");

const ROOT_DIR = path.resolve(__dirname, "..");
const CORE_EXE = path.join(ROOT_DIR, "bin", process.platform === "win32" ? "finance_core.exe" : "finance_core");
const PUBLIC_DIR = path.join(__dirname, "public");
const PORT = parseInt(process.env.PORT || "3456", 10);

function sanitizeField(val) {
  return String(val ?? "")
    .replace(/[\t\r\n]+/g, " ")
    .trim();
}

class CCoreBridge {
  constructor() {
    this.proc = null;
    this.buffer = "";
    this.queue = [];
    this.inflight = null;
  }

  start() {
    if (!fs.existsSync(CORE_EXE)) {
      throw new Error(`Compiled C core binary not found at: ${CORE_EXE}. Run build.bat first.`);
    }
    this.proc = spawn(CORE_EXE, ["--server", "--data", path.join(ROOT_DIR, "data")], {
      cwd: ROOT_DIR,
      stdio: ["pipe", "pipe", "pipe"],
    });

    this.proc.stdout.setEncoding("utf8");
    this.proc.stdout.on("data", (chunk) => {
      this.buffer += chunk;
      let idx;
      while ((idx = this.buffer.indexOf("\n")) !== -1) {
        const line = this.buffer.slice(0, idx).trim();
        this.buffer = this.buffer.slice(idx + 1);
        if (!line) continue;
        if (this.inflight) {
          const current = this.inflight;
          this.inflight = null;
          try {
            current.resolve(JSON.parse(line));
          } catch (err) {
            current.reject(new Error(`Invalid JSON from C core: ${err.message}`));
          }
          this._pump();
        }
      }
    });

    this.proc.stderr.on("data", (chunk) => {
      process.stderr.write(`[C-Core stderr] ${chunk}`);
    });

    this.proc.on("exit", (code) => {
      if (this.inflight) {
        this.inflight.reject(new Error(`C core exited unexpectedly with code ${code}`));
        this.inflight = null;
      }
      while (this.queue.length > 0) {
        this.queue.shift().reject(new Error("C core process exited"));
      }
      this.proc = null;
    });
  }

  sendCommand(cmdLine) {
    return new Promise((resolve, reject) => {
      if (!this.proc) {
        try {
          this.start();
        } catch (err) {
          reject(err);
          return;
        }
      }
      this.queue.push({ cmdLine, resolve, reject });
      this._pump();
    });
  }

  _pump() {
    if (this.inflight || this.queue.length === 0) return;
    this.inflight = this.queue.shift();
    this.proc.stdin.write(this.inflight.cmdLine + "\n", "utf8");
  }

  stop() {
    if (this.proc) {
      try {
        this.proc.stdin.write("QUIT\n");
      } catch (_) {}
      this.proc.kill();
      this.proc = null;
    }
  }
}

const bridge = new CCoreBridge();

function readJsonBody(req) {
  return new Promise((resolve, reject) => {
    let raw = "";
    req.on("data", (chunk) => {
      raw += chunk;
      if (raw.length > 1024 * 1024) {
        reject(new Error("Payload too large"));
        req.destroy();
      }
    });
    req.on("end", () => {
      try {
        resolve(raw ? JSON.parse(raw) : {});
      } catch (err) {
        reject(err);
      }
    });
    req.on("error", reject);
  });
}

function sendJson(res, status, data) {
  const payload = JSON.stringify(data);
  res.writeHead(status, {
    "Content-Type": "application/json; charset=utf-8",
    "Cache-Control": "no-store",
  });
  res.end(payload);
}

const MIME_TYPES = {
  ".html": "text/html; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".svg": "image/svg+xml",
  ".json": "application/json",
};

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, `http://127.0.0.1:${PORT}`);
  const pathname = url.pathname;

  try {
    if (pathname === "/api/state" && req.method === "GET") {
      const state = await bridge.sendCommand("STATE");
      return sendJson(res, 200, state);
    }

    if (pathname === "/api/chat" && req.method === "POST") {
      const body = await readJsonBody(req);
      const msg = sanitizeField(body.message);
      if (!msg) return sendJson(res, 400, { ok: false, error: "Empty message" });
      const result = await bridge.sendCommand(`CHAT\t${msg}`);
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/classify" && req.method === "POST") {
      const body = await readJsonBody(req);
      const desc = sanitizeField(body.description);
      const result = await bridge.sendCommand(`CLASSIFY\t${desc}`);
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/transactions" && req.method === "POST") {
      const body = await readJsonBody(req);
      const date = sanitizeField(body.date);
      const type = Number(body.type) === 1 ? 1 : 0;
      const catId = body.category_id === "auto" ? -1 : Number(body.category_id);
      const amount = Number(body.amount);
      const desc = sanitizeField(body.description);
      const result = await bridge.sendCommand(`ADD_TX\t${date}\t${type}\t${catId}\t${amount}\t${desc}`);
      return sendJson(res, 200, result);
    }

    if (pathname.startsWith("/api/transactions/") && req.method === "DELETE") {
      const id = Number(pathname.split("/").pop());
      const result = await bridge.sendCommand(`DEL_TX\t${id}`);
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/goals" && req.method === "POST") {
      const body = await readJsonBody(req);
      const name = sanitizeField(body.name);
      const target = Number(body.target_amount);
      const saved = Number(body.current_saved || 0);
      const months = Number(body.target_months);
      const result = await bridge.sendCommand(`ADD_GOAL\t${name}\t${target}\t${saved}\t${months}`);
      return sendJson(res, 200, result);
    }

    if (pathname.startsWith("/api/goals/") && req.method === "PATCH") {
      const id = Number(pathname.split("/").pop());
      const body = await readJsonBody(req);
      const saved = Number(body.current_saved);
      const result = await bridge.sendCommand(`UPDATE_GOAL\t${id}\t${saved}`);
      return sendJson(res, 200, result);
    }

    if (pathname.startsWith("/api/goals/") && req.method === "DELETE") {
      const id = Number(pathname.split("/").pop());
      const result = await bridge.sendCommand(`DEL_GOAL\t${id}`);
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/profile" && req.method === "POST") {
      const body = await readJsonBody(req);
      const name = sanitizeField(body.name);
      const income = Number(body.monthly_income);
      const target = Number(body.monthly_savings_target);
      const emergency = Number(body.emergency_fund);
      const emi = Number(body.monthly_debt_emi);
      const risk = Number(body.risk_profile);
      const result = await bridge.sendCommand(
        `UPDATE_PROFILE\t${name}\t${income}\t${target}\t${emergency}\t${emi}\t${risk}`
      );
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/budget" && req.method === "POST") {
      const body = await readJsonBody(req);
      const catId = Number(body.category_id);
      const limit = Number(body.limit);
      const result = await bridge.sendCommand(`SET_BUDGET\t${catId}\t${limit}`);
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/emi" && req.method === "POST") {
      const body = await readJsonBody(req);
      const p = Number(body.principal);
      const r = Number(body.rate);
      const m = Number(body.months);
      const result = await bridge.sendCommand(`CALC_EMI\t${p}\t${r}\t${m}`);
      return sendJson(res, 200, result);
    }

    if (pathname === "/api/reset" && req.method === "POST") {
      const result = await bridge.sendCommand("RESET_DEMO");
      return sendJson(res, 200, result);
    }

    /* Static files */
    const safeRel = pathname === "/" ? "index.html" : pathname.replace(/^\/+/, "");
    const filePath = path.resolve(PUBLIC_DIR, safeRel);
    if (!filePath.startsWith(PUBLIC_DIR) || !fs.existsSync(filePath) || fs.statSync(filePath).isDirectory()) {
      res.writeHead(404);
      res.end("Not Found");
      return;
    }

    const ext = path.extname(filePath).toLowerCase();
    res.writeHead(200, { "Content-Type": MIME_TYPES[ext] || "application/octet-stream" });
    fs.createReadStream(filePath).pipe(res);
  } catch (err) {
    sendJson(res, 500, { ok: false, error: err.message });
  }
});

bridge.start();

server.listen(PORT, "127.0.0.1", () => {
  const url = `http://127.0.0.1:${PORT}`;
  console.log(`AI Personal Finance Advisor GUI running at ${url}`);
  console.log(`Connected to C Core Engine: ${CORE_EXE}`);
  if (process.argv.includes("--open") && process.platform === "win32") {
    spawn("cmd", ["/c", "start", "", url], { detached: true, stdio: "ignore" }).unref();
  }
});

process.on("SIGINT", () => {
  bridge.stop();
  server.close(() => process.exit(0));
});
process.on("SIGTERM", () => {
  bridge.stop();
  server.close(() => process.exit(0));
});
