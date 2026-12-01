#ifndef FINANCE_TYPES_H
#define FINANCE_TYPES_H

#define MAX_NAME_LEN        64
#define MAX_DESC_LEN        128
#define MAX_DATE_LEN        16
#define MAX_PATH_LEN        256
#define MAX_REPLY_LEN       2048
#define MAX_ANOMALIES       16
#define MAX_MONTHLY_POINTS  36

typedef enum {
    TX_EXPENSE = 0,
    TX_INCOME  = 1
} TransactionType;

typedef enum {
    CAT_FOOD = 0,
    CAT_RENT,
    CAT_TRANSPORT,
    CAT_UTILITIES,
    CAT_ENTERTAINMENT,
    CAT_SHOPPING,
    CAT_HEALTH,
    CAT_EDUCATION,
    CAT_SAVINGS,
    CAT_OTHER,
    NUM_CATEGORIES
} CategoryId;

typedef enum {
    RISK_CONSERVATIVE = 0,
    RISK_MODERATE     = 1,
    RISK_AGGRESSIVE   = 2
} RiskProfile;

typedef enum {
    BUCKET_NEEDS   = 0,
    BUCKET_WANTS   = 1,
    BUCKET_SAVINGS = 2
} BudgetBucket;

typedef struct {
    char name[MAX_NAME_LEN];
    double monthly_income;
    double monthly_savings_target;
    double emergency_fund;
    double monthly_debt_emi;
    RiskProfile risk_profile;
    char currency[8];
} UserProfile;

typedef struct {
    int id;
    char date[MAX_DATE_LEN];       /* YYYY-MM-DD */
    TransactionType type;
    CategoryId category;
    double amount;
    char description[MAX_DESC_LEN];
    double ai_confidence;          /* 0.0 - 1.0 if AI-classified */
} Transaction;

typedef struct {
    int id;
    char name[MAX_NAME_LEN];
    double target_amount;
    double current_saved;
    int target_months;
} FinancialGoal;

typedef struct {
    UserProfile profile;
    Transaction *transactions;
    int tx_count;
    int tx_capacity;
    int next_tx_id;

    FinancialGoal *goals;
    int goal_count;
    int goal_capacity;
    int next_goal_id;

    double category_budgets[NUM_CATEGORIES];
    char data_dir[MAX_PATH_LEN];
} FinanceDB;

typedef struct {
    CategoryId predicted_category;
    double confidence;
    double probabilities[NUM_CATEGORIES];
} ClassificationResult;

typedef struct {
    char month[8]; /* YYYY-MM */
    double total_expense;
    double total_income;
} MonthlyPoint;

typedef struct {
    MonthlyPoint history[MAX_MONTHLY_POINTS];
    int month_count;
    double slope;
    double intercept;
    double r_squared;
    double next_month_prediction;
    double month2_prediction;
    double month3_prediction;
    CategoryId fastest_growing_cat;
    double fastest_growing_slope;
} RegressionForecast;

typedef struct {
    int tx_id;
    char date[MAX_DATE_LEN];
    CategoryId category;
    double amount;
    double category_mean;
    double category_stddev;
    double z_score;
    char description[MAX_DESC_LEN];
} AnomalyAlert;

typedef struct {
    AnomalyAlert items[MAX_ANOMALIES];
    int count;
} AnomalyReport;

typedef struct {
    char active_month[8];
    double effective_income;
    double total_expenses;
    double needs_amount;
    double wants_amount;
    double savings_amount;
    double needs_pct;
    double wants_pct;
    double savings_pct;
    double savings_rate;
    double emergency_months;
    double debt_to_income_pct;
    double monthly_surplus;
    int health_score;          /* 0 - 100 */
    char grade[4];             /* A+, A, B, C, D, F */
    double category_totals[NUM_CATEGORIES];
    char advice_summary[512];
} HealthReport;

typedef struct {
    int goal_id;
    char name[MAX_NAME_LEN];
    double target_amount;
    double current_saved;
    int target_months;
    double expected_annual_return;
    double projected_existing_fv;
    double required_monthly_sip;
    double progress_pct;
    int is_feasible;
} GoalPlan;

typedef struct {
    char intent[48];
    double confidence;
    char reply[MAX_REPLY_LEN];
    int db_modified;
    int logged_tx_id;
} BotResponse;

#endif /* FINANCE_TYPES_H */
