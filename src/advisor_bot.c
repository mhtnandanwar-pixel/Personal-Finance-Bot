#include "advisor_bot.h"
#include "finance_db.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    INTENT_GREETING = 0,
    INTENT_HELP,
    INTENT_ADD_EXPENSE,
    INTENT_ADD_INCOME,
    INTENT_AFFORD_GOAL,
    INTENT_HEALTH_CHECK,
    INTENT_FORECAST,
    INTENT_ANOMALY,
    INTENT_BUDGET_ADVICE,
    INTENT_INVEST_SIP,
    INTENT_EMERGENCY_FUND,
    INTENT_CATEGORY_BREAKDOWN,
    INTENT_EMI_DEBT,
    INTENT_UNKNOWN
} BotIntent;

static void to_lower_copy(char *dst, const char *src, size_t max_len) {
    size_t i = 0;
    if (!src) { dst[0] = '\0'; return; }
    while (src[i] && i + 1 < max_len) {
        dst[i] = (char)tolower((unsigned char)src[i]);
        i++;
    }
    dst[i] = '\0';
}

static int has_word_or_phrase(const char *lower_msg, const char *phrase) {
    return strstr(lower_msg, phrase) != NULL;
}

static int extract_numbers(const char *msg, double *nums, int max_nums) {
    int count = 0;
    const char *p = msg;
    while (*p && count < max_nums) {
        if (isdigit((unsigned char)*p)) {
            char *endptr = NULL;
            double val = strtod(p, &endptr);
            if (endptr != p) {
                nums[count++] = val;
                p = endptr;
                continue;
            }
        }
        p++;
    }
    return count;
}

static void extract_clean_description(const char *msg, char *out_desc, size_t max_len) {
    static const char *NOISE[] = {
        "spent", "spend", "paid", "pay", "add", "log", "expense", "income",
        "received", "earned", "bought", "rs", "inr", "rupees", "for", "on", "at", "to", "my", "a", "an"
    };
    char buf[MAX_DESC_LEN];
    size_t out_pos = 0;
    const char *p = msg;

    out_desc[0] = '\0';
    while (*p && out_pos + 2 < max_len) {
        char tok[64];
        size_t tlen = 0;
        int is_num = 1;
        int is_noise = 0;
        size_t i;

        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p) break;

        while (*p && !isspace((unsigned char)*p) && tlen + 1 < sizeof(tok)) {
            char c = *p++;
            if (isalnum((unsigned char)c) || c == '&' || c == '-') {
                tok[tlen++] = c;
                if (!isdigit((unsigned char)c) && c != '.') is_num = 0;
            }
        }
        tok[tlen] = '\0';
        if (tlen == 0 || is_num) continue;

        to_lower_copy(buf, tok, sizeof(buf));
        for (i = 0; i < sizeof(NOISE) / sizeof(NOISE[0]); ++i) {
            if (strcmp(buf, NOISE[i]) == 0) {
                is_noise = 1;
                break;
            }
        }
        if (is_noise) continue;

        if (out_pos > 0 && out_pos + 1 < max_len) {
            out_desc[out_pos++] = ' ';
        }
        for (i = 0; tok[i] && out_pos + 1 < max_len; ++i) {
            out_desc[out_pos++] = tok[i];
        }
    }
    out_desc[out_pos] = '\0';
    if (!out_desc[0]) {
        strncpy(out_desc, "General transaction", max_len - 1);
        out_desc[max_len - 1] = '\0';
    }
}

static BotIntent classify_intent(const char *lower_msg, int num_count, double *conf_out) {
    int scores[INTENT_UNKNOWN + 1];
    int best = INTENT_UNKNOWN;
    int best_score = 0;
    int i;

    memset(scores, 0, sizeof(scores));

    /* Expense logging */
    if (num_count >= 1 && (has_word_or_phrase(lower_msg, "spent") ||
                           has_word_or_phrase(lower_msg, "paid") ||
                           has_word_or_phrase(lower_msg, "bought") ||
                           has_word_or_phrase(lower_msg, "add expense") ||
                           has_word_or_phrase(lower_msg, "log expense"))) {
        scores[INTENT_ADD_EXPENSE] += 10;
    }

    /* Income logging */
    if (num_count >= 1 && (has_word_or_phrase(lower_msg, "received") ||
                           has_word_or_phrase(lower_msg, "earned") ||
                           has_word_or_phrase(lower_msg, "salary") ||
                           has_word_or_phrase(lower_msg, "stipend") ||
                           has_word_or_phrase(lower_msg, "add income"))) {
        scores[INTENT_ADD_INCOME] += 10;
    }

    /* Affordability / goal simulation */
    if (num_count >= 1 && (has_word_or_phrase(lower_msg, "afford") ||
                           has_word_or_phrase(lower_msg, "buy") ||
                           has_word_or_phrase(lower_msg, "save for"))) {
        scores[INTENT_AFFORD_GOAL] += 9;
    }

    /* Health score */
    if (has_word_or_phrase(lower_msg, "health") || has_word_or_phrase(lower_msg, "score") ||
        has_word_or_phrase(lower_msg, "status") || has_word_or_phrase(lower_msg, "summary") ||
        has_word_or_phrase(lower_msg, "how am i")) {
        scores[INTENT_HEALTH_CHECK] += 7;
    }

    /* Forecast / Regression */
    if (has_word_or_phrase(lower_msg, "forecast") || has_word_or_phrase(lower_msg, "predict") ||
        has_word_or_phrase(lower_msg, "next month") || has_word_or_phrase(lower_msg, "regression") ||
        has_word_or_phrase(lower_msg, "trend") || has_word_or_phrase(lower_msg, "future")) {
        scores[INTENT_FORECAST] += 8;
    }

    /* Anomaly */
    if (has_word_or_phrase(lower_msg, "anomal") || has_word_or_phrase(lower_msg, "unusual") ||
        has_word_or_phrase(lower_msg, "outlier") || has_word_or_phrase(lower_msg, "spike") ||
        has_word_or_phrase(lower_msg, "z-score") || has_word_or_phrase(lower_msg, "weird")) {
        scores[INTENT_ANOMALY] += 8;
    }

    /* Budget & Saving advice */
    if (has_word_or_phrase(lower_msg, "budget") || has_word_or_phrase(lower_msg, "50/30/20") ||
        has_word_or_phrase(lower_msg, "50 30 20") || has_word_or_phrase(lower_msg, "overspend") ||
        has_word_or_phrase(lower_msg, "save more") || has_word_or_phrase(lower_msg, "cut") ||
        has_word_or_phrase(lower_msg, "reduce")) {
        scores[INTENT_BUDGET_ADVICE] += 7;
    }

    /* Investment & SIP */
    if (has_word_or_phrase(lower_msg, "invest") || has_word_or_phrase(lower_msg, "sip") ||
        has_word_or_phrase(lower_msg, "mutual") || has_word_or_phrase(lower_msg, "goal") ||
        has_word_or_phrase(lower_msg, "portfolio") || has_word_or_phrase(lower_msg, "stock")) {
        scores[INTENT_INVEST_SIP] += 7;
    }

    /* Emergency fund */
    if (has_word_or_phrase(lower_msg, "emergency") || has_word_or_phrase(lower_msg, "runway") ||
        has_word_or_phrase(lower_msg, "safety")) {
        scores[INTENT_EMERGENCY_FUND] += 8;
    }

    /* Category breakdown */
    if (has_word_or_phrase(lower_msg, "categor") || has_word_or_phrase(lower_msg, "breakdown") ||
        has_word_or_phrase(lower_msg, "where did") || has_word_or_phrase(lower_msg, "top spend")) {
        scores[INTENT_CATEGORY_BREAKDOWN] += 7;
    }

    /* EMI / Debt */
    if (has_word_or_phrase(lower_msg, "emi") || has_word_or_phrase(lower_msg, "loan") ||
        has_word_or_phrase(lower_msg, "debt")) {
        scores[INTENT_EMI_DEBT] += 8;
    }

    /* Help */
    if (has_word_or_phrase(lower_msg, "help") || has_word_or_phrase(lower_msg, "what can you") ||
        has_word_or_phrase(lower_msg, "commands")) {
        scores[INTENT_HELP] += 6;
    }

    /* Greeting */
    if (has_word_or_phrase(lower_msg, "hello") || has_word_or_phrase(lower_msg, "hey") ||
        strcmp(lower_msg, "hi") == 0 || strncmp(lower_msg, "hi ", 3) == 0 ||
        has_word_or_phrase(lower_msg, "good morning") || has_word_or_phrase(lower_msg, "good evening")) {
        scores[INTENT_GREETING] += 5;
    }

    for (i = 0; i < INTENT_UNKNOWN; ++i) {
        if (scores[i] > best_score) {
            best_score = scores[i];
            best = i;
        }
    }

    *conf_out = (best_score > 0) ? fmin(0.98, 0.65 + best_score * 0.03) : 0.35;
    return (BotIntent)best;
}

static const char *intent_label(BotIntent intent) {
    switch (intent) {
        case INTENT_GREETING:           return "GREETING";
        case INTENT_HELP:               return "HELP";
        case INTENT_ADD_EXPENSE:        return "LOG_EXPENSE_NLP";
        case INTENT_ADD_INCOME:         return "LOG_INCOME_NLP";
        case INTENT_AFFORD_GOAL:        return "GOAL_AFFORDABILITY";
        case INTENT_HEALTH_CHECK:       return "FINANCIAL_HEALTH";
        case INTENT_FORECAST:           return "OLS_REGRESSION_FORECAST";
        case INTENT_ANOMALY:            return "ZSCORE_ANOMALY_CHECK";
        case INTENT_BUDGET_ADVICE:      return "BUDGET_OPTIMIZER";
        case INTENT_INVEST_SIP:         return "INVESTMENT_SIP_ADVISOR";
        case INTENT_EMERGENCY_FUND:     return "EMERGENCY_RUNWAY";
        case INTENT_CATEGORY_BREAKDOWN: return "CATEGORY_BREAKDOWN";
        case INTENT_EMI_DEBT:           return "DEBT_EMI_ANALYSIS";
        default:                        return "FALLBACK";
    }
}

void bot_process_message(FinanceDB *db, NBClassifier *nb,
                         const char *user_message, BotResponse *out) {
    char lower_msg[512];
    double nums[6];
    int num_count;
    double conf = 0.0;
    BotIntent intent;
    HealthReport health;

    memset(out, 0, sizeof(*out));
    if (!db || !nb || !user_message) return;

    to_lower_copy(lower_msg, user_message, sizeof(lower_msg));
    num_count = extract_numbers(user_message, nums, 6);
    intent = classify_intent(lower_msg, num_count, &conf);

    strcpy(out->intent, intent_label(intent));
    out->confidence = conf;
    out->db_modified = 0;
    out->logged_tx_id = 0;

    analyze_financial_health(db, &health);

    switch (intent) {
        case INTENT_GREETING:
            snprintf(out->reply, MAX_REPLY_LEN,
                     "Hello %s! I am your C-powered AI Personal Finance Advisor.\n"
                     "Current Snapshot (%s): Health Score %d/100 (Grade %s) | Savings Rate %.1f%% | Surplus Rs. %.0f.\n\n"
                     "Try asking me:\n"
                     "- \"spent 450 on swiggy pizza\" (auto-categorizes via Naive Bayes)\n"
                     "- \"how is my financial health\"\n"
                     "- \"forecast next month\" (OLS Linear Regression)\n"
                     "- \"check anomalies\" (Z-score outlier detection)\n"
                     "- \"can i afford a 50000 laptop in 8 months\"",
                     db->profile.name, health.active_month, health.health_score,
                     health.grade, health.savings_rate, health.monthly_surplus);
            break;

        case INTENT_HELP:
            snprintf(out->reply, MAX_REPLY_LEN,
                     "Here is what my C AI Engine can do:\n"
                     "1. Natural-Language Expense Logging: \"spent 320 on uber cab\"\n"
                     "2. Income Logging: \"received 5000 freelance\"\n"
                     "3. Financial Health & 50/30/20 Audit: \"health score\"\n"
                     "4. Expense Forecasting (OLS Regression): \"forecast next month\"\n"
                     "5. Outlier Detection (Z-Score): \"check anomalies\"\n"
                     "6. Budget & Cost-Cutting Advice: \"how can i save more\"\n"
                     "7. SIP & Portfolio Allocation: \"investment advice\"\n"
                     "8. Affordability Check: \"can i afford 40000 bike in 10 months\"");
            break;

        case INTENT_ADD_EXPENSE: {
            double amount = nums[0];
            char desc[MAX_DESC_LEN];
            char today[16];
            ClassificationResult cls;
            int tx_id;

            extract_clean_description(user_message, desc, sizeof(desc));
            nb_classify(nb, desc, &cls);
            get_today_date(today, sizeof(today));

            tx_id = db_add_transaction(db, today, TX_EXPENSE, cls.predicted_category,
                                       amount, desc, cls.confidence);
            if (tx_id > 0) {
                nb_train_sample(nb, cls.predicted_category, desc, 1);
                db_save(db);
                out->db_modified = 1;
                out->logged_tx_id = tx_id;

                analyze_financial_health(db, &health);
                {
                    double cat_spent = health.category_totals[cls.predicted_category];
                    double cat_limit = db->category_budgets[cls.predicted_category];
                    AnomalyReport anom;
                    int flagged = 0, k;
                    detect_anomalies(db, &anom);
                    for (k = 0; k < anom.count; ++k) {
                        if (anom.items[k].tx_id == tx_id) {
                            flagged = 1;
                            break;
                        }
                    }

                    snprintf(out->reply, MAX_REPLY_LEN,
                             "Logged Expense #%d: Rs. %.2f for \"%s\".\n"
                             "AI Naive Bayes Category: %s (%.1f%% confidence).\n"
                             "%s Budget Status: Rs. %.0f / Rs. %.0f used this month.%s%s",
                             tx_id, amount, desc,
                             category_name(cls.predicted_category), cls.confidence * 100.0,
                             category_name(cls.predicted_category), cat_spent, cat_limit,
                             (cat_limit > 0.0 && cat_spent > cat_limit)
                                 ? "\n[Alert] This category has exceeded its monthly budget!"
                                 : "",
                             flagged
                                 ? "\n[Z-Score Anomaly] This amount is unusually high compared to your history!"
                                 : "");
                }
            } else {
                snprintf(out->reply, MAX_REPLY_LEN,
                         "Please specify a valid positive amount, e.g. \"spent 250 on coffee\".");
            }
            break;
        }

        case INTENT_ADD_INCOME: {
            double amount = nums[0];
            char desc[MAX_DESC_LEN];
            char today[16];
            int tx_id;

            extract_clean_description(user_message, desc, sizeof(desc));
            get_today_date(today, sizeof(today));
            tx_id = db_add_transaction(db, today, TX_INCOME, CAT_OTHER, amount, desc, 1.0);
            if (tx_id > 0) {
                db_save(db);
                out->db_modified = 1;
                out->logged_tx_id = tx_id;
                analyze_financial_health(db, &health);
                snprintf(out->reply, MAX_REPLY_LEN,
                         "Logged Income #%d: +Rs. %.2f (\"%s\").\n"
                         "Updated active month income: Rs. %.0f | Monthly surplus: Rs. %.0f.",
                         tx_id, amount, desc, health.effective_income, health.monthly_surplus);
            } else {
                snprintf(out->reply, MAX_REPLY_LEN, "Could not log income. Please provide a positive amount.");
            }
            break;
        }

        case INTENT_AFFORD_GOAL: {
            double target = nums[0];
            int months = (num_count >= 2 && nums[1] >= 1.0) ? (int)nums[1] : 12;
            FinancialGoal temp_goal;
            GoalPlan plan;
            double investable = health.savings_amount;

            memset(&temp_goal, 0, sizeof(temp_goal));
            strcpy(temp_goal.name, "Custom Goal");
            temp_goal.target_amount = target;
            temp_goal.current_saved = 0.0;
            temp_goal.target_months = months;

            compute_goal_plan(db, &temp_goal, investable, &plan);
            snprintf(out->reply, MAX_REPLY_LEN,
                     "Goal Feasibility Analysis (at %.1f%% p.a. %s-risk return):\n"
                     "- Target Corpus: Rs. %.0f in %d months\n"
                     "- Required Monthly SIP: Rs. %.0f / month\n"
                     "- Your Current Monthly Savings Capacity: Rs. %.0f / month\n\n"
                     "Verdict: %s",
                     plan.expected_annual_return, risk_profile_name(db->profile.risk_profile),
                     target, months, plan.required_monthly_sip, investable,
                     plan.is_feasible
                         ? "FEASIBLE! You can comfortably fund this without cutting essentials."
                         : "STRETCHED! Consider extending the timeline or trimming Wants spending first.");
            break;
        }

        case INTENT_HEALTH_CHECK:
            snprintf(out->reply, MAX_REPLY_LEN,
                     "Financial Health Report (%s):\n"
                     "- Composite Score: %d / 100 (Grade %s)\n"
                     "- Effective Income: Rs. %.0f | Consumption Expenses: Rs. %.0f\n"
                     "- 50/30/20 Breakdown: Needs %.1f%% (target <=50%%) | Wants %.1f%% (<=30%%) | Savings %.1f%% (>=20%%)\n"
                     "- Emergency Runway: %.1f months (target 6.0 months)\n"
                     "- Debt-to-Income (EMI): %.1f%%\n\n"
                     "Advisor Takeaway: %s",
                     health.active_month, health.health_score, health.grade,
                     health.effective_income, health.total_expenses,
                     health.needs_pct, health.wants_pct, health.savings_pct,
                     health.emergency_months, health.debt_to_income_pct,
                     health.advice_summary);
            break;

        case INTENT_FORECAST: {
            RegressionForecast rf;
            compute_regression_forecast(db, &rf);
            if (rf.month_count < 2) {
                snprintf(out->reply, MAX_REPLY_LEN,
                         "Need at least 2 months of expense history for Linear Regression. Currently have %d month(s).",
                         rf.month_count);
            } else {
                snprintf(out->reply, MAX_REPLY_LEN,
                         "OLS Linear Regression Spending Forecast (%d months analyzed):\n"
                         "- Monthly Trend Slope: %+.0f Rs./month (R^2 = %.2f)\n"
                         "- Next Month Predicted Spending: Rs. %.0f\n"
                         "- 2-Month / 3-Month Outlook: Rs. %.0f / Rs. %.0f\n"
                         "- Fastest Growing Category: %s (%+.0f Rs./month)\n\n"
                         "Insight: %s",
                         rf.month_count, rf.slope, rf.r_squared,
                         rf.next_month_prediction, rf.month2_prediction, rf.month3_prediction,
                         category_name(rf.fastest_growing_cat), rf.fastest_growing_slope,
                         rf.slope > 500.0
                             ? "Your monthly burn is creeping upward. Put a cap on your fastest-growing category."
                             : "Your spending trajectory is well controlled.");
            }
            break;
        }

        case INTENT_ANOMALY: {
            AnomalyReport anom;
            detect_anomalies(db, &anom);
            if (anom.count == 0) {
                snprintf(out->reply, MAX_REPLY_LEN,
                         "Z-Score Anomaly Scan Complete: No unusual spending spikes detected (all z < 1.60).");
            } else {
                int pos = snprintf(out->reply, MAX_REPLY_LEN,
                                   "Z-Score Anomaly Detector flagged %d unusual transaction(s):\n",
                                   anom.count);
                int k, limit = anom.count < 4 ? anom.count : 4;
                for (k = 0; k < limit && pos < MAX_REPLY_LEN - 120; ++k) {
                    const AnomalyAlert *a = &anom.items[k];
                    pos += snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos),
                                    "- [%s] Rs. %.0f (%s: \"%s\") | z = %.2f (category avg Rs. %.0f)\n",
                                    a->date, a->amount, category_name(a->category),
                                    a->description, a->z_score, a->category_mean);
                }
            }
            break;
        }

        case INTENT_BUDGET_ADVICE: {
            int pos = snprintf(out->reply, MAX_REPLY_LEN,
                               "Budget & 50/30/20 Optimization (%s):\n", health.active_month);
            int c, over_count = 0;
            for (c = 0; c < NUM_CATEGORIES && pos < MAX_REPLY_LEN - 120; ++c) {
                double spent = health.category_totals[c];
                double limit = db->category_budgets[c];
                if (c != CAT_SAVINGS && limit > 0.0 && spent > limit) {
                    over_count++;
                    pos += snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos),
                                    "- OVER BUDGET: %s spent Rs. %.0f vs limit Rs. %.0f (+Rs. %.0f over)\n",
                                    category_name((CategoryId)c), spent, limit, spent - limit);
                }
            }
            if (over_count == 0) {
                pos += snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos),
                                "- All expense categories are currently within budget!\n");
            }
            snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos),
                     "- Needs: %.1f%% (Rs. %.0f) | Wants: %.1f%% (Rs. %.0f)\n"
                     "Action Tip: Automate Rs. %.0f into SIP right on payday so savings happen before discretionary spending.",
                     health.needs_pct, health.needs_amount,
                     health.wants_pct, health.wants_amount,
                     db->profile.monthly_savings_target);
            break;
        }

        case INTENT_INVEST_SIP: {
            const char *alloc;
            int pos, i;
            if (db->profile.risk_profile == RISK_CONSERVATIVE) {
                alloc = "70% Debt/FD/Liquid Fund | 20% Nifty 50 Index | 10% Gold ETF";
            } else if (db->profile.risk_profile == RISK_AGGRESSIVE) {
                alloc = "50% Nifty/Flexi-Cap | 25% Mid/Small-Cap | 15% Debt | 10% Gold";
            } else {
                alloc = "55% Nifty 50 / Flexi-Cap Equity | 35% Debt / PPF | 10% Gold ETF";
            }

            pos = snprintf(out->reply, MAX_REPLY_LEN,
                           "Investment & SIP Strategy (%s Risk, ~%.1f%% expected p.a.):\n"
                           "- Recommended Asset Split: %s\n"
                           "- Available Monthly Savings Capacity: Rs. %.0f\n",
                           risk_profile_name(db->profile.risk_profile),
                           risk_expected_annual_return(db->profile.risk_profile) * 100.0,
                           alloc, health.savings_amount);

            if (db->goal_count > 0) {
                pos += snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos), "\nActive Goal SIPs:\n");
                for (i = 0; i < db->goal_count && pos < MAX_REPLY_LEN - 120; ++i) {
                    GoalPlan gp;
                    compute_goal_plan(db, &db->goals[i], health.savings_amount, &gp);
                    pos += snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos),
                                    "- %s (%.0f%% funded): Need Rs. %.0f/mo for %d months\n",
                                    gp.name, gp.progress_pct, gp.required_monthly_sip, gp.target_months);
                }
            }
            break;
        }

        case INTENT_EMERGENCY_FUND: {
            double monthly_burn = health.needs_amount + db->profile.monthly_debt_emi;
            double target_fund = monthly_burn * 6.0;
            double gap = target_fund - db->profile.emergency_fund;
            if (gap < 0.0) gap = 0.0;
            snprintf(out->reply, MAX_REPLY_LEN,
                     "Emergency Runway Check:\n"
                     "- Current Emergency Fund: Rs. %.0f\n"
                     "- Monthly Essential Burn (Needs + EMI): Rs. %.0f\n"
                     "- Coverage: %.1f months (Recommended: 6.0 months = Rs. %.0f)\n"
                     "- Remaining Gap: Rs. %.0f\n"
                     "Tip: Keep this in a high-yield savings account or Liquid Mutual Fund, not volatile stocks.",
                     db->profile.emergency_fund, monthly_burn,
                     health.emergency_months, target_fund, gap);
            break;
        }

        case INTENT_CATEGORY_BREAKDOWN: {
            int pos = snprintf(out->reply, MAX_REPLY_LEN,
                               "Category Breakdown (%s | Total Consumption: Rs. %.0f):\n",
                               health.active_month, health.total_expenses);
            int c;
            for (c = 0; c < NUM_CATEGORIES && pos < MAX_REPLY_LEN - 90; ++c) {
                double val = health.category_totals[c];
                if (val > 0.0) {
                    double pct = health.total_expenses > 0.0 ? (val / health.total_expenses) * 100.0 : 0.0;
                    pos += snprintf(out->reply + pos, (size_t)(MAX_REPLY_LEN - pos),
                                    "- %s: Rs. %.0f (%.1f%% of spending)\n",
                                    category_name((CategoryId)c), val, pct);
                }
            }
            break;
        }

        case INTENT_EMI_DEBT: {
            double sample_emi = calculate_emi(100000.0, 10.5, 24);
            snprintf(out->reply, MAX_REPLY_LEN,
                     "Debt & EMI Health Check:\n"
                     "- Current Monthly EMI: Rs. %.0f (%.1f%% of income)\n"
                     "- Safe Limit: Keep total EMIs below 20%% (ideally <=15%%) of monthly income.\n"
                     "- Reference Benchmark: Every Rs. 1,00,000 loan at 10.5%% for 24 months costs Rs. %.0f/mo EMI.\n"
                     "Status: %s",
                     db->profile.monthly_debt_emi, health.debt_to_income_pct, sample_emi,
                     health.debt_to_income_pct <= 15.0
                         ? "Healthy! Your debt load is well within safe limits."
                         : "Elevated debt load. Prioritize prepaying high-interest loans before risky investments.");
            break;
        }

        default:
            snprintf(out->reply, MAX_REPLY_LEN,
                     "I didn't quite catch that, %s. Your Financial Health Score is %d/100 (%s).\n"
                     "Try asking about \"health score\", \"forecast\", \"anomalies\", \"budget advice\", \"sip\", "
                     "or log an expense like \"spent 250 on coffee\".",
                     db->profile.name, health.health_score, health.grade);
            break;
    }
}
