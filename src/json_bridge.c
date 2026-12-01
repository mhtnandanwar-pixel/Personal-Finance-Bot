#include "json_bridge.h"
#include "advisor_bot.h"
#include "finance_db.h"
#include <stdlib.h>
#include <string.h>

void print_json_escaped(FILE *out, const char *s) {
    fputc('"', out);
    if (s) {
        while (*s) {
            unsigned char c = (unsigned char)*s++;
            switch (c) {
                case '"':  fputs("\\\"", out); break;
                case '\\': fputs("\\\\", out); break;
                case '\b': fputs("\\b", out); break;
                case '\f': fputs("\\f", out); break;
                case '\n': fputs("\\n", out); break;
                case '\r': fputs("\\r", out); break;
                case '\t': fputs("\\t", out); break;
                default:
                    if (c < 0x20) {
                        fprintf(out, "\\u%04x", c);
                    } else {
                        fputc(c, out);
                    }
                    break;
            }
        }
    }
    fputc('"', out);
}

void print_full_state_json(FILE *out, const FinanceDB *db, const NBClassifier *nb) {
    HealthReport health;
    RegressionForecast forecast;
    AnomalyReport anomalies;
    int i;

    analyze_financial_health(db, &health);
    compute_regression_forecast(db, &forecast);
    detect_anomalies(db, &anomalies);

    fprintf(out, "{\"ok\":true,\"nb_vocab_size\":%d", nb ? nb->vocab_size : 0);

    /* Profile */
    fputs(",\"profile\":{\"name\":", out);
    print_json_escaped(out, db->profile.name);
    fprintf(out, ",\"monthly_income\":%.2f,\"monthly_savings_target\":%.2f,"
                 "\"emergency_fund\":%.2f,\"monthly_debt_emi\":%.2f,"
                 "\"risk_profile\":%d,\"risk_name\":",
            db->profile.monthly_income, db->profile.monthly_savings_target,
            db->profile.emergency_fund, db->profile.monthly_debt_emi,
            (int)db->profile.risk_profile);
    print_json_escaped(out, risk_profile_name(db->profile.risk_profile));
    fputs(",\"currency\":", out);
    print_json_escaped(out, db->profile.currency);
    fputc('}', out);

    /* Categories metadata + budgets */
    fputs(",\"categories\":[", out);
    for (i = 0; i < NUM_CATEGORIES; ++i) {
        if (i > 0) fputc(',', out);
        fprintf(out, "{\"id\":%d,\"name\":", i);
        print_json_escaped(out, category_name((CategoryId)i));
        fputs(",\"bucket\":", out);
        print_json_escaped(out, bucket_name(category_bucket((CategoryId)i)));
        fprintf(out, ",\"budget\":%.2f,\"spent\":%.2f}",
                db->category_budgets[i], health.category_totals[i]);
    }
    fputc(']', out);

    /* Health */
    fputs(",\"health\":{\"active_month\":", out);
    print_json_escaped(out, health.active_month);
    fprintf(out, ",\"effective_income\":%.2f,\"total_expenses\":%.2f,"
                 "\"needs_amount\":%.2f,\"wants_amount\":%.2f,\"savings_amount\":%.2f,"
                 "\"needs_pct\":%.2f,\"wants_pct\":%.2f,\"savings_pct\":%.2f,"
                 "\"savings_rate\":%.2f,\"emergency_months\":%.2f,"
                 "\"debt_to_income_pct\":%.2f,\"monthly_surplus\":%.2f,"
                 "\"health_score\":%d,\"grade\":",
            health.effective_income, health.total_expenses,
            health.needs_amount, health.wants_amount, health.savings_amount,
            health.needs_pct, health.wants_pct, health.savings_pct,
            health.savings_rate, health.emergency_months,
            health.debt_to_income_pct, health.monthly_surplus,
            health.health_score);
    print_json_escaped(out, health.grade);
    fputs(",\"advice_summary\":", out);
    print_json_escaped(out, health.advice_summary);
    fputc('}', out);

    /* Forecast */
    fprintf(out, ",\"forecast\":{\"slope\":%.2f,\"intercept\":%.2f,\"r_squared\":%.4f,"
                 "\"next_month\":%.2f,\"month2\":%.2f,\"month3\":%.2f,"
                 "\"fastest_growing_cat\":",
            forecast.slope, forecast.intercept, forecast.r_squared,
            forecast.next_month_prediction, forecast.month2_prediction, forecast.month3_prediction);
    print_json_escaped(out, category_name(forecast.fastest_growing_cat));
    fprintf(out, ",\"fastest_growing_slope\":%.2f,\"history\":[", forecast.fastest_growing_slope);
    for (i = 0; i < forecast.month_count; ++i) {
        if (i > 0) fputc(',', out);
        fputs("{\"month\":", out);
        print_json_escaped(out, forecast.history[i].month);
        fprintf(out, ",\"expense\":%.2f,\"income\":%.2f}",
                forecast.history[i].total_expense, forecast.history[i].total_income);
    }
    fputs("]}", out);

    /* Anomalies */
    fputs(",\"anomalies\":[", out);
    for (i = 0; i < anomalies.count; ++i) {
        const AnomalyAlert *a = &anomalies.items[i];
        if (i > 0) fputc(',', out);
        fprintf(out, "{\"tx_id\":%d,\"date\":", a->tx_id);
        print_json_escaped(out, a->date);
        fputs(",\"category\":", out);
        print_json_escaped(out, category_name(a->category));
        fprintf(out, ",\"amount\":%.2f,\"mean\":%.2f,\"stddev\":%.2f,\"z_score\":%.2f,\"description\":",
                a->amount, a->category_mean, a->category_stddev, a->z_score);
        print_json_escaped(out, a->description);
        fputc('}', out);
    }
    fputc(']', out);

    /* Transactions (newest first) */
    fputs(",\"transactions\":[", out);
    for (i = db->tx_count - 1; i >= 0; --i) {
        const Transaction *t = &db->transactions[i];
        if (i < db->tx_count - 1) fputc(',', out);
        fprintf(out, "{\"id\":%d,\"date\":", t->id);
        print_json_escaped(out, t->date);
        fprintf(out, ",\"type\":%d,\"type_name\":", (int)t->type);
        print_json_escaped(out, t->type == TX_INCOME ? "Income" : "Expense");
        fprintf(out, ",\"category_id\":%d,\"category\":", (int)t->category);
        print_json_escaped(out, category_name(t->category));
        fprintf(out, ",\"amount\":%.2f,\"description\":", t->amount);
        print_json_escaped(out, t->description);
        fprintf(out, ",\"ai_confidence\":%.4f}", t->ai_confidence);
    }
    fputc(']', out);

    /* Goals with C-computed SIP plans */
    fputs(",\"goals\":[", out);
    for (i = 0; i < db->goal_count; ++i) {
        GoalPlan gp;
        compute_goal_plan(db, &db->goals[i], health.savings_amount, &gp);
        if (i > 0) fputc(',', out);
        fprintf(out, "{\"id\":%d,\"name\":", gp.goal_id);
        print_json_escaped(out, gp.name);
        fprintf(out, ",\"target_amount\":%.2f,\"current_saved\":%.2f,\"target_months\":%d,"
                     "\"expected_return\":%.2f,\"projected_existing_fv\":%.2f,"
                     "\"required_monthly_sip\":%.2f,\"progress_pct\":%.2f,\"is_feasible\":%s}",
                gp.target_amount, gp.current_saved, gp.target_months,
                gp.expected_annual_return, gp.projected_existing_fv,
                gp.required_monthly_sip, gp.progress_pct,
                gp.is_feasible ? "true" : "false");
    }
    fputc(']', out);

    fputs("}\n", out);
    fflush(out);
}

static int split_tabs(char *line, char *fields[], int max_fields) {
    int count = 0;
    char *p = line;
    while (p && count < max_fields) {
        fields[count++] = p;
        p = strchr(p, '\t');
        if (p) *p++ = '\0';
    }
    return count;
}

int json_bridge_dispatch(FinanceDB *db, NBClassifier *nb, char *line, FILE *out) {
    char *nl = strpbrk(line, "\r\n");
    char *fields[10];
    int nfields;
    const char *cmd;

    if (nl) *nl = '\0';
    if (!line[0]) return 0;

    nfields = split_tabs(line, fields, 10);
    cmd = fields[0];

    if (strcmp(cmd, "QUIT") == 0) {
        fputs("{\"ok\":true,\"bye\":true}\n", out);
        fflush(out);
        return 1;
    } else if (strcmp(cmd, "STATE") == 0) {
        print_full_state_json(out, db, nb);
    } else if (strcmp(cmd, "CHAT") == 0 && nfields >= 2) {
        BotResponse resp;
        bot_process_message(db, nb, fields[1], &resp);
        fputs("{\"ok\":true,\"bot\":{\"intent\":", out);
        print_json_escaped(out, resp.intent);
        fprintf(out, ",\"confidence\":%.4f,\"db_modified\":%s,\"logged_tx_id\":%d,\"reply\":",
                resp.confidence, resp.db_modified ? "true" : "false", resp.logged_tx_id);
        print_json_escaped(out, resp.reply);
        fputs("}}\n", out);
        fflush(out);
    } else if (strcmp(cmd, "CLASSIFY") == 0 && nfields >= 2) {
        ClassificationResult cls;
        int i;
        nb_classify(nb, fields[1], &cls);
        fprintf(out, "{\"ok\":true,\"category_id\":%d,\"category\":", (int)cls.predicted_category);
        print_json_escaped(out, category_name(cls.predicted_category));
        fprintf(out, ",\"confidence\":%.4f,\"probabilities\":[", cls.confidence);
        for (i = 0; i < NUM_CATEGORIES; ++i) {
            if (i > 0) fputc(',', out);
            fprintf(out, "%.4f", cls.probabilities[i]);
        }
        fputs("]}\n", out);
        fflush(out);
    } else if (strcmp(cmd, "ADD_TX") == 0 && nfields >= 6) {
        const char *date = fields[1];
        TransactionType type = (TransactionType)atoi(fields[2]);
        int cat_arg = atoi(fields[3]);
        double amount = atof(fields[4]);
        const char *desc = fields[5];
        CategoryId cat = (CategoryId)cat_arg;
        double conf = 1.0;
        int id;

        if (type == TX_EXPENSE && (cat_arg < 0 || cat_arg >= NUM_CATEGORIES)) {
            ClassificationResult cls;
            nb_classify(nb, desc, &cls);
            cat = cls.predicted_category;
            conf = cls.confidence;
        }
        id = db_add_transaction(db, date, type, cat, amount, desc, conf);
        if (id > 0) {
            if (type == TX_EXPENSE) {
                nb_train_sample(nb, cat, desc, 1);
            }
            db_save(db);
            fprintf(out, "{\"ok\":true,\"id\":%d,\"category_id\":%d,\"category\":", id, (int)cat);
            print_json_escaped(out, category_name(cat));
            fprintf(out, ",\"confidence\":%.4f}\n", conf);
        } else {
            fputs("{\"ok\":false,\"error\":\"Invalid transaction parameters\"}\n", out);
        }
        fflush(out);
    } else if (strcmp(cmd, "DEL_TX") == 0 && nfields >= 2) {
        int id = atoi(fields[1]);
        if (db_delete_transaction(db, id) == 0) {
            db_save(db);
            fputs("{\"ok\":true}\n", out);
        } else {
            fputs("{\"ok\":false,\"error\":\"Transaction not found\"}\n", out);
        }
        fflush(out);
    } else if (strcmp(cmd, "ADD_GOAL") == 0 && nfields >= 5) {
        int id = db_add_goal(db, fields[1], atof(fields[2]), atof(fields[3]), atoi(fields[4]));
        if (id > 0) {
            db_save(db);
            fprintf(out, "{\"ok\":true,\"id\":%d}\n", id);
        } else {
            fputs("{\"ok\":false,\"error\":\"Invalid goal parameters\"}\n", out);
        }
        fflush(out);
    } else if (strcmp(cmd, "UPDATE_GOAL") == 0 && nfields >= 3) {
        if (db_update_goal_saved(db, atoi(fields[1]), atof(fields[2])) == 0) {
            db_save(db);
            fputs("{\"ok\":true}\n", out);
        } else {
            fputs("{\"ok\":false,\"error\":\"Goal not found\"}\n", out);
        }
        fflush(out);
    } else if (strcmp(cmd, "DEL_GOAL") == 0 && nfields >= 2) {
        if (db_delete_goal(db, atoi(fields[1])) == 0) {
            db_save(db);
            fputs("{\"ok\":true}\n", out);
        } else {
            fputs("{\"ok\":false,\"error\":\"Goal not found\"}\n", out);
        }
        fflush(out);
    } else if (strcmp(cmd, "UPDATE_PROFILE") == 0 && nfields >= 7) {
        db_update_profile(db, fields[1], atof(fields[2]), atof(fields[3]),
                          atof(fields[4]), atof(fields[5]), (RiskProfile)atoi(fields[6]));
        db_save(db);
        fputs("{\"ok\":true}\n", out);
        fflush(out);
    } else if (strcmp(cmd, "SET_BUDGET") == 0 && nfields >= 3) {
        db_set_budget(db, (CategoryId)atoi(fields[1]), atof(fields[2]));
        db_save(db);
        fputs("{\"ok\":true}\n", out);
        fflush(out);
    } else if (strcmp(cmd, "CALC_EMI") == 0 && nfields >= 4) {
        double p = atof(fields[1]);
        double r = atof(fields[2]);
        int m = atoi(fields[3]);
        double emi = calculate_emi(p, r, m);
        double total_pay = emi * (double)m;
        double total_int = total_pay - p;
        if (total_int < 0.0) total_int = 0.0;
        fprintf(out, "{\"ok\":true,\"emi\":%.2f,\"total_payable\":%.2f,\"total_interest\":%.2f}\n",
                emi, total_pay, total_int);
        fflush(out);
    } else if (strcmp(cmd, "RESET_DEMO") == 0) {
        db_reset_to_sample(db);
        nb_init(nb, db);
        fputs("{\"ok\":true}\n", out);
        fflush(out);
    } else {
        fputs("{\"ok\":false,\"error\":\"Unknown or malformed command\"}\n", out);
        fflush(out);
    }
    return 0;
}

int run_server_loop(FinanceDB *db, NBClassifier *nb) {
    char line[2048];
    while (fgets(line, sizeof(line), stdin)) {
        if (json_bridge_dispatch(db, nb, line, stdout) != 0) {
            break;
        }
    }
    return 0;
}
