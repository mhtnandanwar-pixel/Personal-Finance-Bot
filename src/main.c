#include "advisor_bot.h"
#include "ai_engine.h"
#include "finance_db.h"
#include "json_bridge.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define RMDIR(p) _rmdir(p)
#else
#include <unistd.h>
#define RMDIR(p) rmdir(p)
#endif

static void trim_newline(char *s) {
    char *nl = strpbrk(s, "\r\n");
    if (nl) *nl = '\0';
}

static int run_self_tests(void) {
    FinanceDB db;
    NBClassifier nb;
    ClassificationResult cls;
    RegressionForecast rf;
    AnomalyReport anom;
    HealthReport health;
    BotResponse bot;
    double emi;

    printf("Running C Core AI & Finance Engine Self-Tests...\n");

    /* Use isolated scratch directory for tests */
    if (db_init(&db, "data_test_tmp") != 0) {
        fprintf(stderr, "FAIL: db_init\n");
        return 1;
    }
    db_reset_to_sample(&db);
    nb_init(&nb, &db);

    /* 1. Naive Bayes Text Classification */
    nb_classify(&nb, "ordered biryani from swiggy", &cls);
    printf("  [Test 1] Naive Bayes ('swiggy biryani') -> %s (%.1f%%)\n",
           category_name(cls.predicted_category), cls.confidence * 100.0);
    assert(cls.predicted_category == CAT_FOOD);

    nb_classify(&nb, "uber cab ride to college", &cls);
    printf("  [Test 2] Naive Bayes ('uber cab') -> %s (%.1f%%)\n",
           category_name(cls.predicted_category), cls.confidence * 100.0);
    assert(cls.predicted_category == CAT_TRANSPORT);

    nb_classify(&nb, "electricity and wifi broadband bill", &cls);
    printf("  [Test 3] Naive Bayes ('wifi electricity') -> %s (%.1f%%)\n",
           category_name(cls.predicted_category), cls.confidence * 100.0);
    assert(cls.predicted_category == CAT_UTILITIES);

    /* 2. OLS Linear Regression */
    compute_regression_forecast(&db, &rf);
    printf("  [Test 4] OLS Regression (%d months): slope=%.2f, R^2=%.3f, next=%.2f\n",
           rf.month_count, rf.slope, rf.r_squared, rf.next_month_prediction);
    assert(rf.month_count >= 4);
    assert(rf.next_month_prediction > 0.0);

    /* 3. Z-Score Anomaly Detection */
    detect_anomalies(&db, &anom);
    printf("  [Test 5] Z-Score Anomalies detected: %d\n", anom.count);
    assert(anom.count >= 1);
    assert(anom.items[0].z_score >= 1.60);

    /* 4. Financial Health Score */
    analyze_financial_health(&db, &health);
    printf("  [Test 6] Financial Health Score: %d/100 (Grade %s)\n",
           health.health_score, health.grade);
    assert(health.health_score >= 0 && health.health_score <= 100);

    /* 5. EMI Calculation */
    emi = calculate_emi(100000.0, 12.0, 12);
    printf("  [Test 7] EMI(100000, 12%%, 12m) = %.2f\n", emi);
    assert(fabs(emi - 8884.88) < 1.0);

    /* 6. Bot NLP Expense Logging */
    {
        int prev_count = db.tx_count;
        bot_process_message(&db, &nb, "spent 380 on zomato burger", &bot);
        printf("  [Test 8] Bot NLP Intent=%s, LoggedTx=#%d\n",
               bot.intent, bot.logged_tx_id);
        assert(bot.db_modified == 1);
        assert(db.tx_count == prev_count + 1);
    }

    db_free(&db);
    remove("data_test_tmp/profile.dat");
    remove("data_test_tmp/transactions.csv");
    remove("data_test_tmp/goals.csv");
    RMDIR("data_test_tmp");

    printf("ALL 8 C ENGINE TESTS PASSED!\n");
    return 0;
}

static void run_cli_chat(FinanceDB *db, NBClassifier *nb) {
    char input[512];
    BotResponse resp;

    printf("\n--- AI Advisor Chat Mode (type 'back' to return to menu) ---\n");
    bot_process_message(db, nb, "hello", &resp);
    printf("\n[Bot]: %s\n", resp.reply);

    while (1) {
        printf("\nYou > ");
        fflush(stdout);
        if (!fgets(input, sizeof(input), stdin)) break;
        trim_newline(input);
        if (!input[0]) continue;
        if (strcmp(input, "back") == 0 || strcmp(input, "exit") == 0) break;

        bot_process_message(db, nb, input, &resp);
        printf("\n[Bot | Intent: %s (%.0f%%)]\n%s\n",
               resp.intent, resp.confidence * 100.0, resp.reply);
    }
}

static void run_cli_menu(FinanceDB *db, NBClassifier *nb) {
    char line[256];
    int running = 1;

    printf("============================================================\n");
    printf("   AI Personal Finance Advisor Bot (Pure C Core Engine)\n");
    printf("============================================================\n");

    while (running) {
        int choice = 0;
        printf("\n--- Main Menu ---\n");
        printf("1. Talk to AI Advisor Bot (Chat Mode)\n");
        printf("2. Add Expense (with Naive Bayes Auto-Categorization)\n");
        printf("3. View Financial Health & 50/30/20 Report\n");
        printf("4. View OLS Linear Regression Spending Forecast\n");
        printf("5. Run Z-Score Anomaly Detection\n");
        printf("6. View Goals & Monthly SIP Plan\n");
        printf("7. List Recent Transactions\n");
        printf("0. Exit\n");
        printf("Choose option: ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin)) break;
        choice = atoi(line);

        switch (choice) {
            case 1:
                run_cli_chat(db, nb);
                break;
            case 2: {
                char desc[MAX_DESC_LEN];
                char today[MAX_DATE_LEN];
                double amt;
                ClassificationResult cls;
                int id;

                printf("Enter description (e.g., 'Swiggy lunch'): ");
                fflush(stdout);
                if (!fgets(desc, sizeof(desc), stdin)) break;
                trim_newline(desc);

                printf("Enter amount (Rs.): ");
                fflush(stdout);
                if (!fgets(line, sizeof(line), stdin)) break;
                amt = atof(line);

                nb_classify(nb, desc, &cls);
                get_today_date(today, sizeof(today));
                id = db_add_transaction(db, today, TX_EXPENSE, cls.predicted_category,
                                        amt, desc, cls.confidence);
                if (id > 0) {
                    nb_train_sample(nb, cls.predicted_category, desc, 1);
                    db_save(db);
                    printf("Added #%d | Category: %s (%.1f%% AI confidence)\n",
                           id, category_name(cls.predicted_category), cls.confidence * 100.0);
                } else {
                    printf("Invalid amount.\n");
                }
                break;
            }
            case 3: {
                HealthReport hr;
                analyze_financial_health(db, &hr);
                printf("\n[Financial Health Report - %s]\n", hr.active_month);
                printf("Score: %d / 100 (Grade %s)\n", hr.health_score, hr.grade);
                printf("Income: Rs. %.2f | Expenses: Rs. %.2f | Surplus: Rs. %.2f\n",
                       hr.effective_income, hr.total_expenses, hr.monthly_surplus);
                printf("50/30/20 -> Needs: %.1f%% | Wants: %.1f%% | Savings: %.1f%%\n",
                       hr.needs_pct, hr.wants_pct, hr.savings_pct);
                printf("Emergency Runway: %.1f months | Debt-to-Income: %.1f%%\n",
                       hr.emergency_months, hr.debt_to_income_pct);
                printf("Advice: %s\n", hr.advice_summary);
                break;
            }
            case 4: {
                RegressionForecast rf;
                int i;
                compute_regression_forecast(db, &rf);
                printf("\n[OLS Linear Regression Forecast]\n");
                for (i = 0; i < rf.month_count; ++i) {
                    printf("  %s : Rs. %.2f\n", rf.history[i].month, rf.history[i].total_expense);
                }
                printf("Slope: %+.2f/mo | R^2: %.3f\n", rf.slope, rf.r_squared);
                printf("Next Month Prediction: Rs. %.2f\n", rf.next_month_prediction);
                printf("Fastest Growing: %s (%+.2f/mo)\n",
                       category_name(rf.fastest_growing_cat), rf.fastest_growing_slope);
                break;
            }
            case 5: {
                AnomalyReport anom;
                int i;
                detect_anomalies(db, &anom);
                printf("\n[Z-Score Anomaly Detection (%d flagged)]\n", anom.count);
                for (i = 0; i < anom.count; ++i) {
                    const AnomalyAlert *a = &anom.items[i];
                    printf("  #%d [%s] Rs. %.2f (%s: %s) | z=%.2f (avg Rs. %.2f)\n",
                           a->tx_id, a->date, a->amount, category_name(a->category),
                           a->description, a->z_score, a->category_mean);
                }
                break;
            }
            case 6: {
                HealthReport hr;
                int i;
                analyze_financial_health(db, &hr);
                printf("\n[Financial Goals & SIP Planner]\n");
                for (i = 0; i < db->goal_count; ++i) {
                    GoalPlan gp;
                    compute_goal_plan(db, &db->goals[i], hr.savings_amount, &gp);
                    printf("  - %s: Rs. %.0f / %.0f (%.1f%%) | Need SIP Rs. %.0f/mo (%d mo) [%s]\n",
                           gp.name, gp.current_saved, gp.target_amount, gp.progress_pct,
                           gp.required_monthly_sip, gp.target_months,
                           gp.is_feasible ? "Feasible" : "Stretched");
                }
                break;
            }
            case 7: {
                int i, shown = 0;
                printf("\n[Recent Transactions]\n");
                for (i = db->tx_count - 1; i >= 0 && shown < 12; --i, ++shown) {
                    const Transaction *t = &db->transactions[i];
                    printf("  #%d | %s | %-7s | %-15s | Rs. %8.2f | %s\n",
                           t->id, t->date, t->type == TX_INCOME ? "INCOME" : "EXPENSE",
                           category_name(t->category), t->amount, t->description);
                }
                break;
            }
            case 0:
                running = 0;
                break;
            default:
                printf("Invalid choice.\n");
                break;
        }
    }
}

int main(int argc, char *argv[]) {
    const char *data_dir = "data";
    int mode_server = 0;
    int mode_test = 0;
    int i;
    FinanceDB db;
    NBClassifier nb;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--server") == 0) mode_server = 1;
        else if (strcmp(argv[i], "--test") == 0) mode_test = 1;
        else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc) data_dir = argv[++i];
    }

    if (mode_test) {
        return run_self_tests();
    }

    if (db_init(&db, data_dir) != 0) {
        fprintf(stderr, "Failed to initialize database.\n");
        return 1;
    }
    nb_init(&nb, &db);

    if (mode_server) {
        run_server_loop(&db, &nb);
    } else {
        run_cli_menu(&db, &nb);
    }

    db_free(&db);
    return 0;
}
