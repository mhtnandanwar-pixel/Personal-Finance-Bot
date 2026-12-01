#include "ai_engine.h"
#include "finance_db.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    CategoryId cat;
    const char *text;
} SeedSample;

static const SeedSample NB_CORPUS[] = {
    /* Food & Dining */
    {CAT_FOOD, "swiggy zomato food order dinner lunch breakfast biryani pizza burger"},
    {CAT_FOOD, "groceries vegetables fruits milk bread supermarket dmart reliance fresh"},
    {CAT_FOOD, "cafe coffee starbucks tea snacks canteen mess tiffin restaurant dining"},
    {CAT_FOOD, "dominos kfc mcdonalds bakery ice cream dessert party dinner"},

    /* Rent & Housing */
    {CAT_RENT, "house flat apartment hostel pg room rent monthly lease"},
    {CAT_RENT, "society maintenance security deposit brokerage housing"},
    {CAT_RENT, "furniture mattress bed cleaning maid rent"},

    /* Transport */
    {CAT_TRANSPORT, "uber ola rapido cab auto rickshaw taxi ride commute"},
    {CAT_TRANSPORT, "metro card bus pass train irctc railway ticket flight"},
    {CAT_TRANSPORT, "petrol diesel fuel bike service parking toll highway"},

    /* Utilities */
    {CAT_UTILITIES, "electricity power bill water gas cylinder piped gas"},
    {CAT_UTILITIES, "wifi broadband internet fiber jio airtel vi recharge postpaid mobile"},
    {CAT_UTILITIES, "dth cable utility bill phone recharge"},

    /* Entertainment */
    {CAT_ENTERTAINMENT, "movie cinema pvr inox bookmyshow concert event tickets"},
    {CAT_ENTERTAINMENT, "netflix prime video hotstar spotify youtube premium ott subscription"},
    {CAT_ENTERTAINMENT, "gaming steam playstation bowling outing weekend fun"},

    /* Shopping */
    {CAT_SHOPPING, "amazon flipkart myntra ajio meesho online shopping order"},
    {CAT_SHOPPING, "clothes shirt jeans shoes sneakers jacket watch bag"},
    {CAT_SHOPPING, "electronics headphones earphones mouse keyboard gadget laptop accessory"},

    /* Health */
    {CAT_HEALTH, "pharmacy medicine tablets medical store apollo medplus"},
    {CAT_HEALTH, "doctor clinic hospital checkup dentist blood test lab"},
    {CAT_HEALTH, "gym fitness membership protein vitamins health insurance"},

    /* Education */
    {CAT_EDUCATION, "college tuition exam fees library lab notebook stationery"},
    {CAT_EDUCATION, "books textbook course udemy coursera certification workshop"},
    {CAT_EDUCATION, "study material printing xerox project hardware"},

    /* Savings & SIP */
    {CAT_SAVINGS, "sip mutual fund nifty index equity elss investment"},
    {CAT_SAVINGS, "fixed deposit fd recurring deposit rd ppf nps savings"},
    {CAT_SAVINGS, "stocks zerodha groww gold etf emergency fund transfer"},

    /* Other */
    {CAT_OTHER, "gift donation charity misc miscellaneous cash withdrawal"}
};

static int is_stop_word(const char *w) {
    static const char *STOPS[] = {
        "the", "and", "for", "with", "from", "this", "that", "into",
        "paid", "spent", "bought", "rs", "inr", "bill", "monthly"
    };
    size_t i;
    for (i = 0; i < sizeof(STOPS) / sizeof(STOPS[0]); ++i) {
        if (strcmp(w, STOPS[i]) == 0) return 1;
    }
    return 0;
}

static int find_or_add_word(NBClassifier *nb, const char *word, int add_if_missing) {
    int i;
    for (i = 0; i < nb->vocab_size; ++i) {
        if (strcmp(nb->vocab[i], word) == 0) return i;
    }
    if (!add_if_missing || nb->vocab_size >= MAX_NB_VOCAB) return -1;
    {
        size_t wlen = strlen(word);
        if (wlen >= MAX_WORD_LEN) wlen = MAX_WORD_LEN - 1;
        memcpy(nb->vocab[nb->vocab_size], word, wlen);
        nb->vocab[nb->vocab_size][wlen] = '\0';
    }
    return nb->vocab_size++;
}

static int tokenize_text(const char *text, char tokens[][MAX_WORD_LEN], int max_tokens) {
    char buf[MAX_WORD_LEN];
    int count = 0;
    int len = 0;
    const char *p = text;

    if (!text) return 0;
    while (*p && count < max_tokens) {
        unsigned char c = (unsigned char)*p++;
        if (isalnum(c)) {
            if (len < MAX_WORD_LEN - 1) {
                buf[len++] = (char)tolower(c);
            }
        } else if (len > 0) {
            buf[len] = '\0';
            if (len >= 2 && !is_stop_word(buf)) {
                strcpy(tokens[count++], buf);
            }
            len = 0;
        }
    }
    if (len > 0 && count < max_tokens) {
        buf[len] = '\0';
        if (len >= 2 && !is_stop_word(buf)) {
            strcpy(tokens[count++], buf);
        }
    }
    return count;
}

void nb_train_sample(NBClassifier *nb, CategoryId cat, const char *text, int weight) {
    char tokens[64][MAX_WORD_LEN];
    int n_tokens, i;

    if (!nb || cat < 0 || cat >= NUM_CATEGORIES || !text || weight <= 0) return;

    n_tokens = tokenize_text(text, tokens, 64);
    if (n_tokens == 0) return;

    nb->doc_counts[cat] += weight;
    nb->total_docs += weight;

    for (i = 0; i < n_tokens; ++i) {
        int idx = find_or_add_word(nb, tokens[i], 1);
        if (idx >= 0) {
            nb->word_counts[cat][idx] += weight;
            nb->total_words_in_class[cat] += weight;
        }
    }
}

void nb_init(NBClassifier *nb, const FinanceDB *db) {
    size_t i;
    memset(nb, 0, sizeof(*nb));

    /* Base domain knowledge corpus */
    for (i = 0; i < sizeof(NB_CORPUS) / sizeof(NB_CORPUS[0]); ++i) {
        nb_train_sample(nb, NB_CORPUS[i].cat, NB_CORPUS[i].text, 3);
    }

    /* Online learning from user's historical labeled transactions */
    if (db) {
        int j;
        for (j = 0; j < db->tx_count; ++j) {
            const Transaction *t = &db->transactions[j];
            if (t->type == TX_EXPENSE) {
                nb_train_sample(nb, t->category, t->description, 1);
            }
        }
    }
}

void nb_classify(const NBClassifier *nb, const char *text, ClassificationResult *out) {
    char tokens[64][MAX_WORD_LEN];
    int n_tokens, c, i;
    double log_probs[NUM_CATEGORIES];
    double max_log = -1e30;
    double sum_exp = 0.0;
    const double alpha = 1.0;
    int matched_tokens = 0;

    memset(out, 0, sizeof(*out));
    out->predicted_category = CAT_OTHER;
    out->confidence = 0.20;

    if (!nb || !text || !text[0]) return;

    n_tokens = tokenize_text(text, tokens, 64);
    if (n_tokens == 0 || nb->total_docs == 0) return;

    for (i = 0; i < n_tokens; ++i) {
        int idx = find_or_add_word((NBClassifier *)nb, tokens[i], 0);
        if (idx >= 0) matched_tokens++;
    }
    if (matched_tokens == 0) {
        for (c = 0; c < NUM_CATEGORIES; ++c) {
            out->probabilities[c] = 1.0 / NUM_CATEGORIES;
        }
        out->predicted_category = CAT_OTHER;
        out->confidence = 0.25;
        return;
    }

    for (c = 0; c < NUM_CATEGORIES; ++c) {
        double prior = (double)(nb->doc_counts[c] + 1) / (double)(nb->total_docs + NUM_CATEGORIES);
        double lp = log(prior);
        double denom = (double)nb->total_words_in_class[c] + alpha * (double)(nb->vocab_size > 0 ? nb->vocab_size : 1);

        for (i = 0; i < n_tokens; ++i) {
            int idx = find_or_add_word((NBClassifier *)nb, tokens[i], 0);
            int wcount = (idx >= 0) ? nb->word_counts[c][idx] : 0;
            lp += log(((double)wcount + alpha) / denom);
        }

        log_probs[c] = lp;
        if (lp > max_log) max_log = lp;
    }

    for (c = 0; c < NUM_CATEGORIES; ++c) {
        double e = exp(log_probs[c] - max_log);
        out->probabilities[c] = e;
        sum_exp += e;
    }

    if (sum_exp > 0.0) {
        int best_cat = 0;
        double best_prob = -1.0;
        for (c = 0; c < NUM_CATEGORIES; ++c) {
            out->probabilities[c] /= sum_exp;
            if (out->probabilities[c] > best_prob) {
                best_prob = out->probabilities[c];
                best_cat = c;
            }
        }
        out->predicted_category = (CategoryId)best_cat;
        out->confidence = best_prob;
    }
}

static int compare_monthly_points(const void *a, const void *b) {
    const MonthlyPoint *ma = (const MonthlyPoint *)a;
    const MonthlyPoint *mb = (const MonthlyPoint *)b;
    return strcmp(ma->month, mb->month);
}

static void fit_ols(const double *y, int n, double *slope, double *intercept, double *r2) {
    int i;
    double sum_x = 0.0, sum_y = 0.0, sum_xx = 0.0, sum_xy = 0.0;
    double mean_x, mean_y, denom;
    double ss_tot = 0.0, ss_res = 0.0;

    if (n <= 0) {
        *slope = 0.0; *intercept = 0.0; *r2 = 0.0;
        return;
    }
    if (n == 1) {
        *slope = 0.0; *intercept = y[0]; *r2 = 1.0;
        return;
    }

    for (i = 0; i < n; ++i) {
        double x = (double)i;
        sum_x += x;
        sum_y += y[i];
        sum_xx += x * x;
        sum_xy += x * y[i];
    }

    mean_x = sum_x / n;
    mean_y = sum_y / n;
    denom = sum_xx - (sum_x * sum_x) / n;

    if (fabs(denom) < 1e-9) {
        *slope = 0.0;
        *intercept = mean_y;
        *r2 = 0.0;
        return;
    }

    *slope = (sum_xy - (sum_x * sum_y) / n) / denom;
    *intercept = mean_y - (*slope) * mean_x;

    for (i = 0; i < n; ++i) {
        double pred = (*slope) * (double)i + (*intercept);
        double diff_tot = y[i] - mean_y;
        double diff_res = y[i] - pred;
        ss_tot += diff_tot * diff_tot;
        ss_res += diff_res * diff_res;
    }

    if (ss_tot < 1e-9) {
        *r2 = 1.0;
    } else {
        *r2 = 1.0 - (ss_res / ss_tot);
        if (*r2 < 0.0) *r2 = 0.0;
        if (*r2 > 1.0) *r2 = 1.0;
    }
}

void compute_regression_forecast(const FinanceDB *db, RegressionForecast *out) {
    int i, m, c;
    double y_vals[MAX_MONTHLY_POINTS];
    double cat_monthly[NUM_CATEGORIES][MAX_MONTHLY_POINTS];

    memset(out, 0, sizeof(*out));
    memset(cat_monthly, 0, sizeof(cat_monthly));
    out->fastest_growing_cat = CAT_OTHER;
    out->fastest_growing_slope = 0.0;

    if (!db || db->tx_count == 0) return;

    /* Aggregate consumption expenses (excl. CAT_SAVINGS) and income per YYYY-MM */
    for (i = 0; i < db->tx_count; ++i) {
        const Transaction *t = &db->transactions[i];
        char ym[8];
        int found = -1;
        if (strlen(t->date) < 7) continue;
        memcpy(ym, t->date, 7);
        ym[7] = '\0';

        for (m = 0; m < out->month_count; ++m) {
            if (strcmp(out->history[m].month, ym) == 0) {
                found = m;
                break;
            }
        }
        if (found < 0) {
            if (out->month_count >= MAX_MONTHLY_POINTS) continue;
            found = out->month_count++;
            strcpy(out->history[found].month, ym);
        }

        if (t->type == TX_INCOME) {
            out->history[found].total_income += t->amount;
        } else if (t->category != CAT_SAVINGS) {
            out->history[found].total_expense += t->amount;
        }
    }

    qsort(out->history, (size_t)out->month_count, sizeof(MonthlyPoint), compare_monthly_points);

    /* Re-aggregate per-category sums in sorted month order */
    for (i = 0; i < db->tx_count; ++i) {
        const Transaction *t = &db->transactions[i];
        char ym[8];
        if (t->type != TX_EXPENSE || strlen(t->date) < 7) continue;
        memcpy(ym, t->date, 7);
        ym[7] = '\0';
        for (m = 0; m < out->month_count; ++m) {
            if (strcmp(out->history[m].month, ym) == 0) {
                cat_monthly[t->category][m] += t->amount;
                break;
            }
        }
    }

    for (m = 0; m < out->month_count; ++m) {
        y_vals[m] = out->history[m].total_expense;
    }

    fit_ols(y_vals, out->month_count, &out->slope, &out->intercept, &out->r_squared);

    if (out->month_count > 0) {
        int n = out->month_count;
        out->next_month_prediction = out->slope * (double)n + out->intercept;
        out->month2_prediction = out->slope * (double)(n + 1) + out->intercept;
        out->month3_prediction = out->slope * (double)(n + 2) + out->intercept;
        if (out->next_month_prediction < 0.0) out->next_month_prediction = 0.0;
        if (out->month2_prediction < 0.0) out->month2_prediction = 0.0;
        if (out->month3_prediction < 0.0) out->month3_prediction = 0.0;
    }

    /* Identify fastest growing non-savings category */
    if (out->month_count >= 2) {
        double best_slope = 0.0;
        CategoryId best_cat = CAT_FOOD;
        for (c = 0; c < NUM_CATEGORIES; ++c) {
            double c_slope, c_int, c_r2;
            if (c == CAT_SAVINGS) continue;
            fit_ols(cat_monthly[c], out->month_count, &c_slope, &c_int, &c_r2);
            if (c_slope > best_slope) {
                best_slope = c_slope;
                best_cat = (CategoryId)c;
            }
        }
        out->fastest_growing_cat = best_cat;
        out->fastest_growing_slope = best_slope;
    }
}

static int compare_anomalies_desc(const void *a, const void *b) {
    const AnomalyAlert *aa = (const AnomalyAlert *)a;
    const AnomalyAlert *ab = (const AnomalyAlert *)b;
    if (ab->z_score > aa->z_score) return 1;
    if (ab->z_score < aa->z_score) return -1;
    return 0;
}

void detect_anomalies(const FinanceDB *db, AnomalyReport *out) {
    int c, i;
    memset(out, 0, sizeof(*out));
    if (!db || db->tx_count == 0) return;

    for (c = 0; c < NUM_CATEGORIES; ++c) {
        double sum = 0.0, mean = 0.0, var_sum = 0.0, stddev = 0.0;
        int n = 0;

        if (c == CAT_SAVINGS) continue;

        for (i = 0; i < db->tx_count; ++i) {
            const Transaction *t = &db->transactions[i];
            if (t->type == TX_EXPENSE && t->category == (CategoryId)c) {
                sum += t->amount;
                n++;
            }
        }
        if (n < 3) continue;

        mean = sum / (double)n;
        for (i = 0; i < db->tx_count; ++i) {
            const Transaction *t = &db->transactions[i];
            if (t->type == TX_EXPENSE && t->category == (CategoryId)c) {
                double d = t->amount - mean;
                var_sum += d * d;
            }
        }
        stddev = sqrt(var_sum / (double)(n - 1));
        if (stddev < 1.0) continue;

        for (i = 0; i < db->tx_count; ++i) {
            const Transaction *t = &db->transactions[i];
            if (t->type == TX_EXPENSE && t->category == (CategoryId)c) {
                double z = (t->amount - mean) / stddev;
                if (z >= 1.60 && out->count < MAX_ANOMALIES) {
                    AnomalyAlert *a = &out->items[out->count++];
                    a->tx_id = t->id;
                    strcpy(a->date, t->date);
                    a->category = t->category;
                    a->amount = t->amount;
                    a->category_mean = mean;
                    a->category_stddev = stddev;
                    a->z_score = z;
                    strcpy(a->description, t->description);
                }
            }
        }
    }

    if (out->count > 1) {
        qsort(out->items, (size_t)out->count, sizeof(AnomalyAlert), compare_anomalies_desc);
    }
}

void analyze_financial_health(const FinanceDB *db, HealthReport *out) {
    int i;
    char latest_month[8] = "";
    double month_income = 0.0;
    double explicit_sip = 0.0;
    double score = 0.0;
    double s_pts, n_pts, w_pts, e_pts, d_pts;

    memset(out, 0, sizeof(*out));
    if (!db) return;

    /* Find latest YYYY-MM across transactions */
    for (i = 0; i < db->tx_count; ++i) {
        const Transaction *t = &db->transactions[i];
        char ym[8];
        if (strlen(t->date) < 7) continue;
        memcpy(ym, t->date, 7);
        ym[7] = '\0';
        if (strcmp(ym, latest_month) > 0) {
            strcpy(latest_month, ym);
        }
    }

    if (!latest_month[0]) {
        char today[16];
        get_today_date(today, sizeof(today));
        memcpy(latest_month, today, 7);
        latest_month[7] = '\0';
    }
    strcpy(out->active_month, latest_month);

    for (i = 0; i < db->tx_count; ++i) {
        const Transaction *t = &db->transactions[i];
        if (strncmp(t->date, latest_month, 7) != 0) continue;

        if (t->type == TX_INCOME) {
            month_income += t->amount;
        } else {
            out->category_totals[t->category] += t->amount;
            if (t->category == CAT_SAVINGS) {
                explicit_sip += t->amount;
            } else {
                out->total_expenses += t->amount;
                if (category_bucket(t->category) == BUCKET_NEEDS) {
                    out->needs_amount += t->amount;
                } else {
                    out->wants_amount += t->amount;
                }
            }
        }
    }

    out->effective_income = (month_income > 0.0) ? month_income : db->profile.monthly_income;
    if (out->effective_income <= 0.0) out->effective_income = 1.0;

    out->monthly_surplus = out->effective_income - out->total_expenses - explicit_sip - db->profile.monthly_debt_emi;
    out->savings_amount = out->effective_income - out->total_expenses - db->profile.monthly_debt_emi;
    if (out->savings_amount < 0.0) out->savings_amount = 0.0;

    out->needs_pct = (out->needs_amount / out->effective_income) * 100.0;
    out->wants_pct = (out->wants_amount / out->effective_income) * 100.0;
    out->savings_pct = (out->savings_amount / out->effective_income) * 100.0;
    out->savings_rate = out->savings_pct;

    {
        double monthly_burn = out->needs_amount + db->profile.monthly_debt_emi;
        if (monthly_burn < 1000.0) monthly_burn = out->effective_income * 0.5;
        out->emergency_months = db->profile.emergency_fund / monthly_burn;
    }

    out->debt_to_income_pct = (db->profile.monthly_debt_emi / out->effective_income) * 100.0;

    /* Composite 0-100 Score */
    /* 1. Savings Rate (35 pts: >=20% gets full 35) */
    s_pts = (out->savings_rate / 20.0) * 35.0;
    if (s_pts > 35.0) s_pts = 35.0;
    if (s_pts < 0.0) s_pts = 0.0;

    /* 2. Needs control (25 pts: <=50% gets full 25, decays to 0 at 85%) */
    if (out->needs_pct <= 50.0) n_pts = 25.0;
    else if (out->needs_pct >= 85.0) n_pts = 0.0;
    else n_pts = 25.0 * (85.0 - out->needs_pct) / 35.0;

    /* 3. Wants control (15 pts: <=30% gets full 15, decays to 0 at 55%) */
    if (out->wants_pct <= 30.0) w_pts = 15.0;
    else if (out->wants_pct >= 55.0) w_pts = 0.0;
    else w_pts = 15.0 * (55.0 - out->wants_pct) / 25.0;

    /* 4. Emergency fund (15 pts: >=6 months gets full 15) */
    e_pts = (out->emergency_months / 6.0) * 15.0;
    if (e_pts > 15.0) e_pts = 15.0;
    if (e_pts < 0.0) e_pts = 0.0;

    /* 5. Debt ratio (10 pts: <=15% gets full 10, decays to 0 at 45%) */
    if (out->debt_to_income_pct <= 15.0) d_pts = 10.0;
    else if (out->debt_to_income_pct >= 45.0) d_pts = 0.0;
    else d_pts = 10.0 * (45.0 - out->debt_to_income_pct) / 30.0;

    score = s_pts + n_pts + w_pts + e_pts + d_pts;
    out->health_score = (int)(score + 0.5);
    if (out->health_score > 100) out->health_score = 100;
    if (out->health_score < 0) out->health_score = 0;

    if (out->health_score >= 90) strcpy(out->grade, "A+");
    else if (out->health_score >= 80) strcpy(out->grade, "A");
    else if (out->health_score >= 70) strcpy(out->grade, "B");
    else if (out->health_score >= 55) strcpy(out->grade, "C");
    else if (out->health_score >= 40) strcpy(out->grade, "D");
    else strcpy(out->grade, "F");

    /* Concise primary advice */
    if (out->savings_rate < 20.0) {
        snprintf(out->advice_summary, sizeof(out->advice_summary),
                 "Savings rate is %.1f%% (target 20%%+). Trim discretionary spending or boost SIP by Rs. %.0f/mo.",
                 out->savings_rate, (out->effective_income * 0.20) - out->savings_amount);
    } else if (out->emergency_months < 6.0) {
        snprintf(out->advice_summary, sizeof(out->advice_summary),
                 "Strong %.1f%% savings rate! Priority next: grow emergency fund from %.1f to 6.0 months.",
                 out->savings_rate, out->emergency_months);
    } else if (out->needs_pct > 55.0) {
        snprintf(out->advice_summary, sizeof(out->advice_summary),
                 "Needs take %.1f%% of income (50%% benchmark). Review Food & Rent optimization.",
                 out->needs_pct);
    } else {
        snprintf(out->advice_summary, sizeof(out->advice_summary),
                 "Excellent balance! Keep channeling surplus into %s-risk SIP goals.",
                 risk_profile_name(db->profile.risk_profile));
    }
}

double risk_expected_annual_return(RiskProfile risk) {
    switch (risk) {
        case RISK_CONSERVATIVE: return 0.070;
        case RISK_MODERATE:     return 0.115;
        case RISK_AGGRESSIVE:   return 0.145;
        default:                return 0.115;
    }
}

void compute_goal_plan(const FinanceDB *db, const FinancialGoal *goal,
                       double available_monthly_surplus, GoalPlan *out) {
    double annual_rate, monthly_rate, compound, shortfall;
    int n;

    memset(out, 0, sizeof(*out));
    if (!db || !goal) return;

    out->goal_id = goal->id;
    strcpy(out->name, goal->name);
    out->target_amount = goal->target_amount;
    out->current_saved = goal->current_saved;
    out->target_months = goal->target_months > 0 ? goal->target_months : 1;

    annual_rate = risk_expected_annual_return(db->profile.risk_profile);
    out->expected_annual_return = annual_rate * 100.0;
    monthly_rate = annual_rate / 12.0;
    n = out->target_months;

    compound = pow(1.0 + monthly_rate, (double)n);
    out->projected_existing_fv = goal->current_saved * compound;

    shortfall = goal->target_amount - out->projected_existing_fv;
    if (shortfall <= 0.0) {
        out->required_monthly_sip = 0.0;
    } else if (monthly_rate > 1e-9) {
        out->required_monthly_sip = (shortfall * monthly_rate) / (compound - 1.0);
    } else {
        out->required_monthly_sip = shortfall / (double)n;
    }

    out->progress_pct = (goal->current_saved / goal->target_amount) * 100.0;
    if (out->progress_pct > 100.0) out->progress_pct = 100.0;

    out->is_feasible = (out->required_monthly_sip <= available_monthly_surplus + 1e-6) ? 1 : 0;
}

double calculate_emi(double principal, double annual_rate_pct, int months) {
    double r, factor;
    if (principal <= 0.0 || months <= 0) return 0.0;
    if (annual_rate_pct <= 0.0) return principal / (double)months;
    r = (annual_rate_pct / 100.0) / 12.0;
    factor = pow(1.0 + r, (double)months);
    return (principal * r * factor) / (factor - 1.0);
}
