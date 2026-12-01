let appState = null;
let classifyTimer = null;
let backendMode = null; /* "http" | "wasm" */
let wasmMod = null;
let wasmInitPromise = null;

const WASM_FILES = ["profile.dat", "transactions.csv", "goals.csv"];
const STORAGE_PREFIX = "finc_ai_v1_";

const $ = (id) => document.getElementById(id);
const fmtINR = (n) => "₹" + Number(n || 0).toLocaleString("en-IN", { maximumFractionDigits: 0 });
const sanitizeField = (val) => String(val ?? "").replace(/[\t\r\n]+/g, " ").trim();

function showToast(msg) {
  const el = $("toast");
  el.textContent = msg;
  el.classList.add("show");
  setTimeout(() => el.classList.remove("show"), 2600);
}

function loadScript(src) {
  return new Promise((resolve, reject) => {
    const s = document.createElement("script");
    s.src = src;
    s.onload = resolve;
    s.onerror = () => reject(new Error(`Failed to load ${src}`));
    document.head.appendChild(s);
  });
}

function restoreWasmStorage(mod) {
  try {
    mod.FS.mkdir("data");
  } catch (_) {}
  for (const fname of WASM_FILES) {
    const saved = localStorage.getItem(STORAGE_PREFIX + fname);
    if (saved !== null) {
      mod.FS.writeFile(`data/${fname}`, saved);
    }
  }
}

function persistWasmStorage(mod) {
  for (const fname of WASM_FILES) {
    try {
      const content = mod.FS.readFile(`data/${fname}`, { encoding: "utf8" });
      localStorage.setItem(STORAGE_PREFIX + fname, content);
    } catch (_) {}
  }
}

async function ensureWasmReady() {
  if (wasmMod) return wasmMod;
  if (!wasmInitPromise) {
    wasmInitPromise = (async () => {
      if (typeof window.createFinanceCore !== "function") {
        await loadScript("finance_core.js");
      }
      const mod = await window.createFinanceCore();
      restoreWasmStorage(mod);
      const rc = mod.ccall("wasm_init", "number", [], []);
      if (rc !== 0) throw new Error("C WASM engine failed to initialize");
      persistWasmStorage(mod);
      wasmMod = mod;
      return mod;
    })();
  }
  return wasmInitPromise;
}

async function wasmApi(url, opts = {}) {
  const mod = await ensureWasmReady();
  const method = (opts.method || "GET").toUpperCase();
  const body = opts.body ? JSON.parse(opts.body) : {};
  let cmd = "";
  let mutates = false;

  if (url === "/api/state" && method === "GET") {
    cmd = "STATE";
  } else if (url === "/api/chat" && method === "POST") {
    const msg = sanitizeField(body.message);
    if (!msg) throw new Error("Empty message");
    cmd = `CHAT\t${msg}`;
    mutates = true;
  } else if (url === "/api/classify" && method === "POST") {
    cmd = `CLASSIFY\t${sanitizeField(body.description)}`;
  } else if (url === "/api/transactions" && method === "POST") {
    const catId = body.category_id === "auto" ? -1 : Number(body.category_id);
    const type = Number(body.type) === 1 ? 1 : 0;
    cmd = `ADD_TX\t${sanitizeField(body.date)}\t${type}\t${catId}\t${Number(body.amount)}\t${sanitizeField(body.description)}`;
    mutates = true;
  } else if (url.startsWith("/api/transactions/") && method === "DELETE") {
    cmd = `DEL_TX\t${Number(url.split("/").pop())}`;
    mutates = true;
  } else if (url === "/api/goals" && method === "POST") {
    cmd = `ADD_GOAL\t${sanitizeField(body.name)}\t${Number(body.target_amount)}\t${Number(body.current_saved || 0)}\t${Number(body.target_months)}`;
    mutates = true;
  } else if (url.startsWith("/api/goals/") && method === "PATCH") {
    cmd = `UPDATE_GOAL\t${Number(url.split("/").pop())}\t${Number(body.current_saved)}`;
    mutates = true;
  } else if (url.startsWith("/api/goals/") && method === "DELETE") {
    cmd = `DEL_GOAL\t${Number(url.split("/").pop())}`;
    mutates = true;
  } else if (url === "/api/profile" && method === "POST") {
    cmd = `UPDATE_PROFILE\t${sanitizeField(body.name)}\t${Number(body.monthly_income)}\t${Number(body.monthly_savings_target)}\t${Number(body.emergency_fund)}\t${Number(body.monthly_debt_emi)}\t${Number(body.risk_profile)}`;
    mutates = true;
  } else if (url === "/api/budget" && method === "POST") {
    cmd = `SET_BUDGET\t${Number(body.category_id)}\t${Number(body.limit)}`;
    mutates = true;
  } else if (url === "/api/emi" && method === "POST") {
    cmd = `CALC_EMI\t${Number(body.principal)}\t${Number(body.rate)}\t${Number(body.months)}`;
  } else if (url === "/api/reset" && method === "POST") {
    cmd = "RESET_DEMO";
    mutates = true;
  } else {
    throw new Error(`Unsupported endpoint: ${method} ${url}`);
  }

  const rawJson = mod.ccall("wasm_command", "string", ["string"], [cmd]);
  const data = JSON.parse(rawJson);
  if (data.ok === false) throw new Error(data.error || "Command failed");
  if (mutates) persistWasmStorage(mod);
  return data;
}

async function api(url, opts = {}) {
  const apiUrl = url.startsWith("/") ? url.slice(1) : url;
  if (backendMode === "wasm") {
    return wasmApi(url, opts);
  }
  if (backendMode === null) {
    try {
      const res = await fetch(apiUrl, { headers: { "Content-Type": "application/json" }, ...opts });
      const ct = res.headers.get("content-type") || "";
      if (res.ok && ct.includes("application/json")) {
        const data = await res.json();
        if (data.ok !== false) {
          backendMode = "http";
          return data;
        }
      }
    } catch (_) {}
    backendMode = "wasm";
    return wasmApi(url, opts);
  }

  const res = await fetch(apiUrl, {
    headers: { "Content-Type": "application/json" },
    ...opts,
  });
  const data = await res.json();
  if (!res.ok || data.ok === false) {
    throw new Error(data.error || "Request failed");
  }
  return data;
}

function escapeHtml(str) {
  return String(str ?? "")
    .replace(/&/g, "&amp;")
    .replace(/</g, "&lt;")
    .replace(/>/g, "&gt;")
    .replace(/"/g, "&quot;");
}

/* Tabs */
document.querySelectorAll(".tab").forEach((btn) => {
  btn.addEventListener("click", () => {
    document.querySelectorAll(".tab").forEach((b) => b.classList.remove("active"));
    document.querySelectorAll(".tab-content").forEach((c) => c.classList.remove("active"));
    btn.classList.add("active");
    $(`tab-${btn.dataset.tab}`).classList.add("active");
  });
});

/* Load full state from C core */
async function refreshState() {
  try {
    appState = await api("/api/state");
    renderAll();
  } catch (err) {
    $("engineStatusText").textContent = "Error: " + err.message;
  }
}

function renderAll() {
  if (!appState) return;
  const { profile, health, forecast, anomalies, categories, transactions, goals, nb_vocab_size } = appState;

  const engineLabel = backendMode === "wasm" ? "C99 WebAssembly Engine" : "C99 Core Connected";
  $("engineStatusText").textContent = `${engineLabel} • NB Vocab: ${nb_vocab_size} tokens • ${transactions.length} records`;
  $("activeMonthPill").textContent = `Month: ${health.active_month}`;
  $("budgetMonthTag").textContent = health.active_month;

  /* Score ring */
  const score = health.health_score;
  const circ = 2 * Math.PI * 32;
  const offset = circ * (1 - score / 100);
  const ring = $("scoreRingFg");
  ring.style.strokeDasharray = circ;
  ring.style.strokeDashoffset = offset;
  ring.style.stroke = score >= 80 ? "#22c55e" : score >= 60 ? "#f59e0b" : "#ef4444";

  $("kpiScore").innerHTML = `${score}<span class="kpi-unit">/100</span>`;
  $("kpiGrade").textContent = `Grade ${health.grade}`;
  $("kpiAdviceSummary").textContent = health.advice_summary;

  $("kpiIncome").textContent = fmtINR(health.effective_income);
  $("kpiExpenses").textContent = fmtINR(health.total_expenses);
  $("kpiSurplus").textContent = fmtINR(health.monthly_surplus);
  $("kpiSavingsRate").textContent = `${health.savings_rate.toFixed(1)}% saved`;

  /* 50/30/20 bar */
  const totalPct = Math.max(1, health.needs_pct + health.wants_pct + health.savings_pct);
  $("segNeeds").style.width = `${(health.needs_pct / totalPct) * 100}%`;
  $("segWants").style.width = `${(health.wants_pct / totalPct) * 100}%`;
  $("segSavings").style.width = `${(health.savings_pct / totalPct) * 100}%`;
  $("pctNeeds").textContent = `${health.needs_pct.toFixed(1)}%`;
  $("pctWants").textContent = `${health.wants_pct.toFixed(1)}%`;
  $("pctSavings").textContent = `${health.savings_pct.toFixed(1)}%`;
  $("kpiEmergency").textContent = `Runway: ${health.emergency_months.toFixed(1)}m`;

  /* Forecast KPI */
  $("kpiForecast").textContent = fmtINR(forecast.next_month);
  $("kpiR2").textContent = `R² = ${forecast.r_squared.toFixed(2)}`;
  const slopeSign = forecast.slope >= 0 ? "+" : "";
  $("kpiTrendSub").textContent = `Slope: ${slopeSign}${fmtINR(forecast.slope)}/mo • Top growth: ${forecast.fastest_growing_cat}`;

  renderForecastChart(forecast);
  renderAnomalies(anomalies);
  renderCategoryBars(categories);
  renderTransactions(transactions);
  populateCategorySelect(categories);
  renderGoals(goals, health.savings_amount, profile.risk_profile);
  renderProfileAndBudgets(profile, categories);
}

function renderForecastChart(forecast) {
  const wrap = $("forecastChartWrap");
  const hist = forecast.history || [];
  if (hist.length === 0) {
    wrap.innerHTML = `<div class="empty-ok">Add transactions to generate OLS Linear Regression forecast.</div>`;
    return;
  }

  const points = hist.map((h, i) => ({
    label: h.month.slice(2),
    actual: h.expense,
    trend: forecast.slope * i + forecast.intercept,
    isForecast: false,
  }));

  const n = hist.length;
  points.push({ label: "Next+1", actual: null, trend: forecast.next_month, isForecast: true });
  points.push({ label: "Next+2", actual: null, trend: forecast.month2, isForecast: true });

  const vals = points.flatMap((p) => [p.actual ?? 0, p.trend ?? 0]);
  const maxY = Math.max(1000, ...vals) * 1.15;
  const W = 480, H = 195, padL = 50, padR = 20, padT = 18, padB = 28;
  const plotW = W - padL - padR;
  const plotH = H - padT - padB;

  const xAt = (idx) => padL + (points.length === 1 ? plotW / 2 : (idx / (points.length - 1)) * plotW);
  const yAt = (v) => padT + plotH - (v / maxY) * plotH;

  let gridLines = "";
  for (let g = 0; g <= 3; g++) {
    const val = (maxY / 3) * g;
    const y = yAt(val);
    gridLines += `<line x1="${padL}" y1="${y}" x2="${W - padR}" y2="${y}" stroke="rgba(148,163,184,0.14)" />`;
    gridLines += `<text x="${padL - 6}" y="${y + 4}" text-anchor="end" fill="#94a3b8" font-size="10">${Math.round(val / 1000)}k</text>`;
  }

  const trendPath = points.map((p, i) => `${i === 0 ? "M" : "L"}${xAt(i).toFixed(1)},${yAt(Math.max(0, p.trend)).toFixed(1)}`).join(" ");
  const actualPts = points.filter((p) => !p.isForecast);
  const actualPath = actualPts.map((p, i) => `${i === 0 ? "M" : "L"}${xAt(i).toFixed(1)},${yAt(p.actual).toFixed(1)}`).join(" ");

  let dots = "";
  points.forEach((p, i) => {
    const x = xAt(i);
    if (!p.isForecast) {
      dots += `<circle cx="${x}" cy="${yAt(p.actual)}" r="4" fill="#38bdf8" />`;
    } else {
      dots += `<circle cx="${x}" cy="${yAt(p.trend)}" r="4.5" fill="#a78bfa" stroke="#0b1020" stroke-width="1.5" />`;
    }
    dots += `<text x="${x}" y="${H - 8}" text-anchor="middle" fill="#94a3b8" font-size="10">${p.label}</text>`;
  });

  wrap.innerHTML = `
    <svg viewBox="0 0 ${W} ${H}" width="100%" height="195">
      ${gridLines}
      <path d="${trendPath}" fill="none" stroke="#a78bfa" stroke-width="2" stroke-dasharray="5,4" />
      <path d="${actualPath}" fill="none" stroke="#38bdf8" stroke-width="2.5" />
      ${dots}
    </svg>
  `;

  $("regFormulaTag").textContent = `y = ${forecast.slope.toFixed(0)}x + ${forecast.intercept.toFixed(0)}`;
  $("forecastFooter").innerHTML = `
    <span>Next+1: <b>${fmtINR(forecast.next_month)}</b></span>
    <span>Next+2: <b>${fmtINR(forecast.month2)}</b></span>
    <span>Next+3: <b>${fmtINR(forecast.month3)}</b></span>
  `;
}

function renderAnomalies(anomalies) {
  const el = $("anomalyList");
  if (!anomalies || anomalies.length === 0) {
    el.innerHTML = `<div class="empty-ok">All clear! No spending anomalies detected (all Z-scores &lt; 1.60).</div>`;
    return;
  }
  el.innerHTML = anomalies.map((a) => `
    <div class="anomaly-item">
      <div class="top">
        <span>${escapeHtml(a.category)} • ${fmtINR(a.amount)}</span>
        <span>z = ${a.z_score.toFixed(2)}</span>
      </div>
      <div class="meta">
        ${escapeHtml(a.date)} — "${escapeHtml(a.description)}" (Category avg: ${fmtINR(a.mean)})
      </div>
    </div>
  `).join("");
}

function renderCategoryBars(categories) {
  const el = $("categoryBars");
  el.innerHTML = categories.map((c) => {
    const budget = c.budget || 1;
    const pct = Math.min(100, (c.spent / budget) * 100);
    const cls = c.id === 8 ? "ok" : c.spent > c.budget ? "over" : pct > 80 ? "warn" : "";
    return `
      <div>
        <div class="cat-row-top">
          <span><b>${escapeHtml(c.name)}</b> <small style="color:var(--muted)">(${escapeHtml(c.bucket)})</small></span>
          <span>${fmtINR(c.spent)} / ${fmtINR(c.budget)}</span>
        </div>
        <div class="progress-track">
          <div class="progress-fill ${cls}" style="width:${pct.toFixed(1)}%"></div>
        </div>
      </div>
    `;
  }).join("");
}

function populateCategorySelect(categories) {
  const sel = $("txCategory");
  const current = sel.value || "auto";
  sel.innerHTML = `<option value="auto">Auto (AI Naive Bayes)</option>` +
    categories.map((c) => `<option value="${c.id}">${escapeHtml(c.name)}</option>`).join("");
  sel.value = current;
}

function renderTransactions(transactions) {
  const query = ($("txSearch").value || "").trim().toLowerCase();
  const filtered = transactions.filter((t) =>
    !query ||
    t.description.toLowerCase().includes(query) ||
    t.category.toLowerCase().includes(query) ||
    t.date.includes(query)
  );

  $("txTableBody").innerHTML = filtered.map((t) => `
    <tr>
      <td>#${t.id}</td>
      <td>${escapeHtml(t.date)}</td>
      <td><span class="type-pill ${t.type === 1 ? "type-inc" : "type-exp"}">${escapeHtml(t.type_name)}</span></td>
      <td>${escapeHtml(t.category)}</td>
      <td>${escapeHtml(t.description)}</td>
      <td class="num">${t.type === 1 ? "+" : ""}${fmtINR(t.amount)}</td>
      <td>${(t.ai_confidence * 100).toFixed(0)}%</td>
      <td><button class="btn-danger-sm" onclick="deleteTx(${t.id})">Delete</button></td>
    </tr>
  `).join("");
}

function renderGoals(goals, savingsCap, riskProfile) {
  const rateMap = { 0: "7.0%", 1: "11.5%", 2: "14.5%" };
  $("goalReturnTag").textContent = `Expected Return: ${rateMap[riskProfile] || "11.5%"} p.a.`;
  $("goalCapacityTag").textContent = `Monthly Savings Capacity: ${fmtINR(savingsCap)}`;

  const grid = $("goalsGrid");
  if (!goals || goals.length === 0) {
    grid.innerHTML = `<div class="empty-ok">No goals yet. Add a goal above to compute your monthly SIP in C!</div>`;
    return;
  }

  grid.innerHTML = goals.map((g) => `
    <div class="goal-card">
      <div class="head">
        <span>${escapeHtml(g.name)}</span>
        <span class="badge-soft" style="color:${g.is_feasible ? "var(--green)" : "var(--amber)"}">
          ${g.is_feasible ? "Feasible" : "Stretched"}
        </span>
      </div>
      <div class="kpi-sub">
        Saved <b>${fmtINR(g.current_saved)}</b> of <b>${fmtINR(g.target_amount)}</b> (${g.progress_pct.toFixed(1)}%)
      </div>
      <div class="progress-track">
        <div class="progress-fill ok" style="width:${g.progress_pct.toFixed(1)}%"></div>
      </div>
      <div class="kpi-sub">
        Required SIP: <b style="color:var(--accent)">${fmtINR(g.required_monthly_sip)}/mo</b> for ${g.target_months}m
      </div>
      <div class="goal-actions">
        <button class="btn btn-secondary" style="flex:1;padding:5px 8px;font-size:12px" onclick="topupGoal(${g.id}, ${g.current_saved})">+ ₹2,000</button>
        <button class="btn-danger-sm" onclick="deleteGoal(${g.id})">Delete</button>
      </div>
    </div>
  `).join("");
}

function renderProfileAndBudgets(profile, categories) {
  $("profName").value = profile.name;
  $("profIncome").value = profile.monthly_income;
  $("profSavings").value = profile.monthly_savings_target;
  $("profEmergency").value = profile.emergency_fund;
  $("profEmi").value = profile.monthly_debt_emi;
  $("profRisk").value = String(profile.risk_profile);

  $("budgetEditor").innerHTML = categories.map((c) => `
    <div class="budget-row">
      <span>${escapeHtml(c.name)}</span>
      <input type="number" id="budInput_${c.id}" value="${c.budget}" min="0" step="100" />
      <button class="btn btn-secondary" style="padding:6px 10px;font-size:12px" onclick="saveBudget(${c.id})">Save</button>
    </div>
  `).join("");
}

/* Live Naive Bayes Classification as user types */
$("txDesc").addEventListener("input", () => {
  clearTimeout(classifyTimer);
  const desc = $("txDesc").value.trim();
  if (!desc || $("txType").value === "1") {
    $("nbPreviewTag").textContent = "Type a description for AI prediction";
    return;
  }
  classifyTimer = setTimeout(async () => {
    try {
      const res = await api("/api/classify", {
        method: "POST",
        body: JSON.stringify({ description: desc }),
      });
      $("nbPreviewTag").textContent = `AI Prediction: ${res.category} (${(res.confidence * 100).toFixed(1)}% conf)`;
    } catch (_) {}
  }, 180);
});

$("txForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  try {
    const res = await api("/api/transactions", {
      method: "POST",
      body: JSON.stringify({
        date: $("txDate").value,
        type: Number($("txType").value),
        category_id: $("txCategory").value,
        amount: Number($("txAmount").value),
        description: $("txDesc").value,
      }),
    });
    $("txDesc").value = "";
    $("txAmount").value = "";
    $("nbPreviewTag").textContent = "Type a description for AI prediction";
    showToast(`Logged #${res.id} under ${res.category} (${(res.confidence * 100).toFixed(0)}% conf)`);
    await refreshState();
  } catch (err) {
    showToast("Error: " + err.message);
  }
});

$("txSearch").addEventListener("input", () => {
  if (appState) renderTransactions(appState.transactions);
});

window.deleteTx = async (id) => {
  await api(`/api/transactions/${id}`, { method: "DELETE" });
  showToast(`Deleted transaction #${id}`);
  await refreshState();
};

$("goalForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  await api("/api/goals", {
    method: "POST",
    body: JSON.stringify({
      name: $("goalName").value,
      target_amount: Number($("goalTarget").value),
      current_saved: Number($("goalSaved").value || 0),
      target_months: Number($("goalMonths").value),
    }),
  });
  $("goalName").value = "";
  $("goalTarget").value = "";
  showToast("Goal added & SIP computed by C engine");
  await refreshState();
});

window.topupGoal = async (id, cur) => {
  await api(`/api/goals/${id}`, {
    method: "PATCH",
    body: JSON.stringify({ current_saved: Number(cur) + 2000 }),
  });
  showToast("Added ₹2,000 toward goal");
  await refreshState();
};

window.deleteGoal = async (id) => {
  await api(`/api/goals/${id}`, { method: "DELETE" });
  showToast("Goal deleted");
  await refreshState();
};

$("emiForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  const res = await api("/api/emi", {
    method: "POST",
    body: JSON.stringify({
      principal: Number($("emiPrincipal").value),
      rate: Number($("emiRate").value),
      months: Number($("emiMonths").value),
    }),
  });
  $("emiResult").innerHTML = `
    <div><b>Monthly EMI:</b> <span style="color:var(--accent)">${fmtINR(res.emi)}/mo</span></div>
    <div><b>Total Interest:</b> ${fmtINR(res.total_interest)} &bull; <b>Total Payable:</b> ${fmtINR(res.total_payable)}</div>
  `;
});

$("profileForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  await api("/api/profile", {
    method: "POST",
    body: JSON.stringify({
      name: $("profName").value,
      monthly_income: Number($("profIncome").value),
      monthly_savings_target: Number($("profSavings").value),
      emergency_fund: Number($("profEmergency").value),
      monthly_debt_emi: Number($("profEmi").value),
      risk_profile: Number($("profRisk").value),
    }),
  });
  showToast("Profile updated in C core");
  await refreshState();
});

window.saveBudget = async (catId) => {
  const limit = Number($(`budInput_${catId}`).value);
  await api("/api/budget", {
    method: "POST",
    body: JSON.stringify({ category_id: catId, limit }),
  });
  showToast("Category budget updated");
  await refreshState();
};

$("btnResetDemo").addEventListener("click", async () => {
  await api("/api/reset", { method: "POST" });
  showToast("Demo dataset reset");
  await refreshState();
});

/* Chatbot */
function appendChatMessage(role, text, meta = "") {
  const box = $("chatMessages");
  const div = document.createElement("div");
  div.className = `msg ${role}`;
  if (meta) {
    const m = document.createElement("div");
    m.className = "msg-meta";
    m.textContent = meta;
    div.appendChild(m);
  }
  const body = document.createElement("div");
  body.textContent = text;
  div.appendChild(body);
  box.appendChild(div);
  box.scrollTop = box.scrollHeight;
}

async function sendChat(text) {
  const msg = text.trim();
  if (!msg) return;
  appendChatMessage("user", msg);
  $("chatInput").value = "";

  try {
    const res = await api("/api/chat", {
      method: "POST",
      body: JSON.stringify({ message: msg }),
    });
    const bot = res.bot;
    appendChatMessage(
      "bot",
      bot.reply,
      `Intent: ${bot.intent} • ${(bot.confidence * 100).toFixed(0)}% conf`
    );
    if (bot.db_modified) {
      await refreshState();
    }
  } catch (err) {
    appendChatMessage("bot", "Error contacting C core: " + err.message);
  }
}

$("chatForm").addEventListener("submit", (e) => {
  e.preventDefault();
  sendChat($("chatInput").value);
});

document.querySelectorAll(".chip").forEach((chip) => {
  chip.addEventListener("click", () => sendChat(chip.dataset.msg));
});

/* Boot */
(async function init() {
  $("txDate").value = new Date().toISOString().slice(0, 10);
  await refreshState();
  try {
    const hello = await api("/api/chat", {
      method: "POST",
      body: JSON.stringify({ message: "hello" }),
    });
    appendChatMessage("bot", hello.bot.reply, `C Advisor Ready • Intent: ${hello.bot.intent}`);
  } catch (_) {}
})();
