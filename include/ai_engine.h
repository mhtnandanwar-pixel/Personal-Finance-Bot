#ifndef AI_ENGINE_H
#define AI_ENGINE_H

#include "finance_types.h"

#define MAX_NB_VOCAB 1024
#define MAX_WORD_LEN 32

typedef struct {
    char vocab[MAX_NB_VOCAB][MAX_WORD_LEN];
    int vocab_size;
    int word_counts[NUM_CATEGORIES][MAX_NB_VOCAB];
    int total_words_in_class[NUM_CATEGORIES];
    int doc_counts[NUM_CATEGORIES];
    int total_docs;
} NBClassifier;

void nb_init(NBClassifier *nb, const FinanceDB *db);
void nb_train_sample(NBClassifier *nb, CategoryId cat, const char *text, int weight);
void nb_classify(const NBClassifier *nb, const char *text, ClassificationResult *out);

void compute_regression_forecast(const FinanceDB *db, RegressionForecast *out);
void detect_anomalies(const FinanceDB *db, AnomalyReport *out);
void analyze_financial_health(const FinanceDB *db, HealthReport *out);

double risk_expected_annual_return(RiskProfile risk);
void compute_goal_plan(const FinanceDB *db, const FinancialGoal *goal,
                       double available_monthly_surplus, GoalPlan *out);
double calculate_emi(double principal, double annual_rate_pct, int months);

#endif /* AI_ENGINE_H */
