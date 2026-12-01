# FinC AI — Personal Finance Advisor Bot (Pure C99 Core + Web GUI)

A college-level AI & ML project built with **100% pure C99** for the core foundation, AI/ML algorithms, conversational bot, and persistence layer, paired with a lightweight local web GUI communicating with the compiled C executable over a `stdin`/`stdout` JSON-line IPC bridge.

## Architecture

```
+------------------------------------------+
|           Browser GUI (HTML/CSS/JS)      |
+------------------------------------------+
                     |  HTTP / JSON
                     v
+------------------------------------------+
|   Thin Node.js Bridge (gui/server.js)    |
+------------------------------------------+
                     |  stdin / stdout JSON-line IPC (--server)
                     v
+------------------------------------------+
|     Compiled C99 Core (finance_core.exe) |
|  - finance_db.c  : Dynamic arrays + CSV  |
|  - ai_engine.c   : Naive Bayes, OLS,     |
|                    Z-Score, 50/30/20,    |
|                    SIP & EMI Math        |
|  - advisor_bot.c : NLP Intent + Entities |
|  - json_bridge.c : JSON Serializer/IPC   |
+------------------------------------------+
```

## AI & ML Algorithms Implemented from Scratch in C

1. **Multinomial Naive Bayes Expense Classifier (`nb_classify`)**:
   - Tokenizes raw transaction descriptions (e.g., `"swiggy biryani"`, `"uber cab"`, `"wifi bill"`).
   - Uses Laplace-smoothed log-likelihoods + log-sum-exp softmax to predict spending category and confidence %.
   - Supports **online incremental learning**: newly logged transactions immediately update the C classifier's word counts.
2. **Ordinary Least Squares (OLS) Linear Regression (`compute_regression_forecast`)**:
   - Aggregates monthly consumption expenses across `YYYY-MM` buckets.
   - Fits $y = mx + b$, computes $R^2$, forecasts the next 3 months, and identifies the fastest-growing spending category.
3. **Z-Score Statistical Anomaly Detection (`detect_anomalies`)**:
   - Computes per-category mean ($\mu$) and sample standard deviation ($\sigma$).
   - Flags outlier expenses with $z \ge 1.60$.
4. **Financial Health Score & 50/30/20 Audit (`analyze_financial_health`)**:
   - Evaluates Savings Rate, Needs ($\le 50\%$), Wants ($\le 30\%$), Emergency Runway (6-month target), and Debt-to-Income ($\le 15\%$) into a composite `0–100` score and letter grade (`A+` to `F`).
5. **Goal SIP & Amortized EMI Calculators (`compute_goal_plan`, `calculate_emi`)**:
   - Computes exact monthly SIP required to achieve target goals based on risk appetite (`Conservative 7.0%`, `Moderate 11.5%`, `Aggressive 14.5%`) and tests feasibility against monthly surplus.
6. **Conversational NLP Advisor (`bot_process_message`)**:
   - Recognizes 13 intents including natural-language expense/income logging (`"spent 380 on zomato burger"`), goal affordability (`"can i afford 50000 laptop in 10 months"`), health checks, regression forecasts, and anomaly scans.

## How to Build & Run

### 1. Build the C Core
```bat
build.bat
```

### 2. Run C Core Unit Tests
```bat
bin\finance_core.exe --test
```

### 3. Run in Pure C Console Mode (No GUI needed)
```bat
bin\finance_core.exe
```

### 4. Launch Local GUI + Native C Core
```bat
run.bat
```
Then open `http://127.0.0.1:3456` if it does not open automatically.

### 5. Build & Host as a Shareable Website (WebAssembly + GitHub Pages / Vercel)
```bat
build_wasm.bat
```
This compiles the exact same C99 core (`src/*.c`) via Emscripten into `docs/finance_core.wasm` + `docs/finance_core.js` alongside the static UI (`docs/index.html`, `docs/styles.css`, `docs/app.js`).
- **GitHub Pages**: Push to GitHub → *Settings → Pages → Deploy from branch (`main` / `/docs`)* → share your live `https://<username>.github.io/<repo>/` URL!
- **Vercel / Netlify / Cloudflare Pages**: Deploy the `docs/` folder directly.
- Each visitor runs the compiled C99 engine inside their browser with automatic `localStorage` persistence.
