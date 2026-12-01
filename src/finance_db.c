#include "finance_db.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir((p), 0755)
#endif

static const char *CATEGORY_NAMES[NUM_CATEGORIES] = {
    "Food & Dining",
    "Rent & Housing",
    "Transport",
    "Utilities",
    "Entertainment",
    "Shopping",
    "Health",
    "Education",
    "Savings & SIP",
    "Other"
};

static const BudgetBucket CATEGORY_BUCKETS[NUM_CATEGORIES] = {
    BUCKET_NEEDS,    /* Food & Dining */
    BUCKET_NEEDS,    /* Rent & Housing */
    BUCKET_NEEDS,    /* Transport */
    BUCKET_NEEDS,    /* Utilities */
    BUCKET_WANTS,    /* Entertainment */
    BUCKET_WANTS,    /* Shopping */
    BUCKET_NEEDS,    /* Health */
    BUCKET_NEEDS,    /* Education */
    BUCKET_SAVINGS,  /* Savings & SIP */
    BUCKET_WANTS     /* Other */
};

static const double DEFAULT_BUDGETS[NUM_CATEGORIES] = {
    6000.0,  /* Food & Dining */
    9000.0,  /* Rent & Housing */
    2500.0,  /* Transport */
    2000.0,  /* Utilities */
    2000.0,  /* Entertainment */
    3000.0,  /* Shopping */
    1500.0,  /* Health */
    2500.0,  /* Education */
    6000.0,  /* Savings & SIP */
    1500.0   /* Other */
};

static void safe_copy(char *dst, const char *src, size_t dst_size) {
    if (!dst || dst_size == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    strncpy(dst, src, dst_size - 1);
    dst[dst_size - 1] = '\0';
}

static int str_icontains(const char *haystack, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return 1;
    for (; *haystack; ++haystack) {
        size_t i = 0;
        while (i < nlen && haystack[i] &&
               tolower((unsigned char)haystack[i]) == tolower((unsigned char)needle[i])) {
            ++i;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

const char *category_name(CategoryId cat) {
    if (cat < 0 || cat >= NUM_CATEGORIES) return "Other";
    return CATEGORY_NAMES[cat];
}

BudgetBucket category_bucket(CategoryId cat) {
    if (cat < 0 || cat >= NUM_CATEGORIES) return BUCKET_WANTS;
    return CATEGORY_BUCKETS[cat];
}

const char *bucket_name(BudgetBucket b) {
    switch (b) {
        case BUCKET_NEEDS:   return "Needs";
        case BUCKET_WANTS:   return "Wants";
        case BUCKET_SAVINGS: return "Savings";
        default:             return "Other";
    }
}

CategoryId category_from_string(const char *str) {
    int i;
    if (!str) return CAT_OTHER;
    for (i = 0; i < NUM_CATEGORIES; ++i) {
        if (str_icontains(str, CATEGORY_NAMES[i])) {
            return (CategoryId)i;
        }
    }
    if (str_icontains(str, "food") || str_icontains(str, "dining")) return CAT_FOOD;
    if (str_icontains(str, "rent") || str_icontains(str, "housing")) return CAT_RENT;
    if (str_icontains(str, "transport") || str_icontains(str, "travel")) return CAT_TRANSPORT;
    if (str_icontains(str, "util")) return CAT_UTILITIES;
    if (str_icontains(str, "entertain")) return CAT_ENTERTAINMENT;
    if (str_icontains(str, "shop")) return CAT_SHOPPING;
    if (str_icontains(str, "health") || str_icontains(str, "med")) return CAT_HEALTH;
    if (str_icontains(str, "edu") || str_icontains(str, "college")) return CAT_EDUCATION;
    if (str_icontains(str, "sav") || str_icontains(str, "sip") || str_icontains(str, "invest")) return CAT_SAVINGS;
    return CAT_OTHER;
}

const char *risk_profile_name(RiskProfile r) {
    switch (r) {
        case RISK_CONSERVATIVE: return "Conservative";
        case RISK_MODERATE:     return "Moderate";
        case RISK_AGGRESSIVE:   return "Aggressive";
        default:                return "Moderate";
    }
}

RiskProfile risk_profile_from_string(const char *str) {
    if (!str) return RISK_MODERATE;
    if (str_icontains(str, "conserv") || str_icontains(str, "low")) return RISK_CONSERVATIVE;
    if (str_icontains(str, "aggress") || str_icontains(str, "high")) return RISK_AGGRESSIVE;
    return RISK_MODERATE;
}

void get_today_date(char *buf, int buf_size) {
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (lt) {
        snprintf(buf, (size_t)buf_size, "%04d-%02d-%02d",
                 lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday);
    } else {
        safe_copy(buf, "2026-01-15", (size_t)buf_size);
    }
}

static void get_offset_date(int months_ago, int day, char *buf, int buf_size) {
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    int year = 2026;
    int month = 1;
    if (lt) {
        year = lt->tm_year + 1900;
        month = lt->tm_mon + 1;
    }
    month -= months_ago;
    while (month <= 0) {
        month += 12;
        year -= 1;
    }
    if (month > 12) month = 12;
    if (day < 1) day = 1;
    if (day > 28) day = 28;
    if (year < 1900) year = 1900;
    if (year > 9999) year = 9999;
    snprintf(buf, (size_t)buf_size, "%04d-%02d-%02d", year, month, day);
}

static void sanitize_csv_text(char *dst, const char *src, size_t max_len) {
    size_t i = 0;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    while (*src && i + 1 < max_len) {
        char c = *src++;
        if (c == '|' || c == '\n' || c == '\r') c = ' ';
        dst[i++] = c;
    }
    dst[i] = '\0';
}

int db_init(FinanceDB *db, const char *data_dir) {
    int i;
    memset(db, 0, sizeof(*db));
    safe_copy(db->data_dir, data_dir ? data_dir : "data", MAX_PATH_LEN);
    MKDIR(db->data_dir);

    db->tx_capacity = 64;
    db->transactions = (Transaction *)calloc((size_t)db->tx_capacity, sizeof(Transaction));
    db->next_tx_id = 1;

    db->goal_capacity = 16;
    db->goals = (FinancialGoal *)calloc((size_t)db->goal_capacity, sizeof(FinancialGoal));
    db->next_goal_id = 1;

    safe_copy(db->profile.name, "Mohit", MAX_NAME_LEN);
    db->profile.monthly_income = 32000.0;
    db->profile.monthly_savings_target = 7000.0;
    db->profile.emergency_fund = 45000.0;
    db->profile.monthly_debt_emi = 2500.0;
    db->profile.risk_profile = RISK_MODERATE;
    safe_copy(db->profile.currency, "INR", sizeof(db->profile.currency));

    for (i = 0; i < NUM_CATEGORIES; ++i) {
        db->category_budgets[i] = DEFAULT_BUDGETS[i];
    }

    if (!db->transactions || !db->goals) return -1;

    if (db_load(db) != 0) {
        db_seed_sample_data(db);
        db_save(db);
    }
    return 0;
}

void db_free(FinanceDB *db) {
    if (!db) return;
    free(db->transactions);
    free(db->goals);
    db->transactions = NULL;
    db->goals = NULL;
    db->tx_count = 0;
    db->goal_count = 0;
}

int db_add_transaction(FinanceDB *db, const char *date, TransactionType type,
                       CategoryId category, double amount,
                       const char *description, double ai_confidence) {
    Transaction *t;
    if (!db || amount <= 0.0) return -1;

    if (db->tx_count >= db->tx_capacity) {
        int new_cap = db->tx_capacity * 2;
        Transaction *tmp = (Transaction *)realloc(db->transactions, (size_t)new_cap * sizeof(Transaction));
        if (!tmp) return -1;
        db->transactions = tmp;
        db->tx_capacity = new_cap;
    }

    t = &db->transactions[db->tx_count++];
    memset(t, 0, sizeof(*t));
    t->id = db->next_tx_id++;
    if (date && strlen(date) >= 10) {
        safe_copy(t->date, date, MAX_DATE_LEN);
    } else {
        get_today_date(t->date, MAX_DATE_LEN);
    }
    t->type = type;
    t->category = (category >= 0 && category < NUM_CATEGORIES) ? category : CAT_OTHER;
    t->amount = amount;
    sanitize_csv_text(t->description, description, MAX_DESC_LEN);
    t->ai_confidence = ai_confidence;
    return t->id;
}

int db_delete_transaction(FinanceDB *db, int tx_id) {
    int i;
    for (i = 0; i < db->tx_count; ++i) {
        if (db->transactions[i].id == tx_id) {
            int j;
            for (j = i; j + 1 < db->tx_count; ++j) {
                db->transactions[j] = db->transactions[j + 1];
            }
            db->tx_count--;
            return 0;
        }
    }
    return -1;
}

int db_add_goal(FinanceDB *db, const char *name, double target_amount,
                double current_saved, int target_months) {
    FinancialGoal *g;
    if (!db || target_amount <= 0.0 || target_months <= 0) return -1;

    if (db->goal_count >= db->goal_capacity) {
        int new_cap = db->goal_capacity * 2;
        FinancialGoal *tmp = (FinancialGoal *)realloc(db->goals, (size_t)new_cap * sizeof(FinancialGoal));
        if (!tmp) return -1;
        db->goals = tmp;
        db->goal_capacity = new_cap;
    }

    g = &db->goals[db->goal_count++];
    memset(g, 0, sizeof(*g));
    g->id = db->next_goal_id++;
    sanitize_csv_text(g->name, name, MAX_NAME_LEN);
    g->target_amount = target_amount;
    g->current_saved = current_saved < 0.0 ? 0.0 : current_saved;
    g->target_months = target_months;
    return g->id;
}

int db_delete_goal(FinanceDB *db, int goal_id) {
    int i;
    for (i = 0; i < db->goal_count; ++i) {
        if (db->goals[i].id == goal_id) {
            int j;
            for (j = i; j + 1 < db->goal_count; ++j) {
                db->goals[j] = db->goals[j + 1];
            }
            db->goal_count--;
            return 0;
        }
    }
    return -1;
}

int db_update_goal_saved(FinanceDB *db, int goal_id, double new_saved) {
    int i;
    for (i = 0; i < db->goal_count; ++i) {
        if (db->goals[i].id == goal_id) {
            db->goals[i].current_saved = new_saved < 0.0 ? 0.0 : new_saved;
            return 0;
        }
    }
    return -1;
}

void db_update_profile(FinanceDB *db, const char *name, double monthly_income,
                       double savings_target, double emergency_fund,
                       double monthly_debt_emi, RiskProfile risk) {
    if (!db) return;
    if (name && name[0]) sanitize_csv_text(db->profile.name, name, MAX_NAME_LEN);
    if (monthly_income > 0.0) db->profile.monthly_income = monthly_income;
    if (savings_target >= 0.0) db->profile.monthly_savings_target = savings_target;
    if (emergency_fund >= 0.0) db->profile.emergency_fund = emergency_fund;
    if (monthly_debt_emi >= 0.0) db->profile.monthly_debt_emi = monthly_debt_emi;
    db->profile.risk_profile = risk;
}

void db_set_budget(FinanceDB *db, CategoryId cat, double limit) {
    if (!db || cat < 0 || cat >= NUM_CATEGORIES || limit < 0.0) return;
    db->category_budgets[cat] = limit;
}

int db_save(const FinanceDB *db) {
    char path[MAX_PATH_LEN + 64];
    FILE *fp;
    int i;

    MKDIR(db->data_dir);

    /* 1. Save profile + budgets */
    snprintf(path, sizeof(path), "%s/profile.dat", db->data_dir);
    fp = fopen(path, "w");
    if (!fp) return -1;
    fprintf(fp, "name|%s\n", db->profile.name);
    fprintf(fp, "monthly_income|%.2f\n", db->profile.monthly_income);
    fprintf(fp, "monthly_savings_target|%.2f\n", db->profile.monthly_savings_target);
    fprintf(fp, "emergency_fund|%.2f\n", db->profile.emergency_fund);
    fprintf(fp, "monthly_debt_emi|%.2f\n", db->profile.monthly_debt_emi);
    fprintf(fp, "risk_profile|%d\n", (int)db->profile.risk_profile);
    fprintf(fp, "currency|%s\n", db->profile.currency);
    for (i = 0; i < NUM_CATEGORIES; ++i) {
        fprintf(fp, "budget_%d|%.2f\n", i, db->category_budgets[i]);
    }
    fclose(fp);

    /* 2. Save transactions */
    snprintf(path, sizeof(path), "%s/transactions.csv", db->data_dir);
    fp = fopen(path, "w");
    if (!fp) return -1;
    fprintf(fp, "id|date|type|category|amount|description|ai_confidence\n");
    for (i = 0; i < db->tx_count; ++i) {
        const Transaction *t = &db->transactions[i];
        fprintf(fp, "%d|%s|%d|%d|%.2f|%s|%.4f\n",
                t->id, t->date, (int)t->type, (int)t->category,
                t->amount, t->description, t->ai_confidence);
    }
    fclose(fp);

    /* 3. Save goals */
    snprintf(path, sizeof(path), "%s/goals.csv", db->data_dir);
    fp = fopen(path, "w");
    if (!fp) return -1;
    fprintf(fp, "id|name|target_amount|current_saved|target_months\n");
    for (i = 0; i < db->goal_count; ++i) {
        const FinancialGoal *g = &db->goals[i];
        fprintf(fp, "%d|%s|%.2f|%.2f|%d\n",
                g->id, g->name, g->target_amount, g->current_saved, g->target_months);
    }
    fclose(fp);

    return 0;
}

int db_load(FinanceDB *db) {
    char path[MAX_PATH_LEN + 64];
    char line[512];
    FILE *fp;
    int max_tx_id = 0;
    int max_goal_id = 0;

    snprintf(path, sizeof(path), "%s/profile.dat", db->data_dir);
    fp = fopen(path, "r");
    if (!fp) return -1;

    while (fgets(line, sizeof(line), fp)) {
        char *sep = strchr(line, '|');
        char *nl;
        if (!sep) continue;
        *sep = '\0';
        sep++;
        nl = strpbrk(sep, "\r\n");
        if (nl) *nl = '\0';

        if (strcmp(line, "name") == 0) safe_copy(db->profile.name, sep, MAX_NAME_LEN);
        else if (strcmp(line, "monthly_income") == 0) db->profile.monthly_income = atof(sep);
        else if (strcmp(line, "monthly_savings_target") == 0) db->profile.monthly_savings_target = atof(sep);
        else if (strcmp(line, "emergency_fund") == 0) db->profile.emergency_fund = atof(sep);
        else if (strcmp(line, "monthly_debt_emi") == 0) db->profile.monthly_debt_emi = atof(sep);
        else if (strcmp(line, "risk_profile") == 0) db->profile.risk_profile = (RiskProfile)atoi(sep);
        else if (strcmp(line, "currency") == 0) safe_copy(db->profile.currency, sep, sizeof(db->profile.currency));
        else if (strncmp(line, "budget_", 7) == 0) {
            int idx = atoi(line + 7);
            if (idx >= 0 && idx < NUM_CATEGORIES) db->category_budgets[idx] = atof(sep);
        }
    }
    fclose(fp);

    db->tx_count = 0;
    snprintf(path, sizeof(path), "%s/transactions.csv", db->data_dir);
    fp = fopen(path, "r");
    if (fp) {
        int first = 1;
        while (fgets(line, sizeof(line), fp)) {
            char *nl = strpbrk(line, "\r\n");
            char *f1, *f2, *f3, *f4, *f5, *f6, *f7;
            if (nl) *nl = '\0';
            if (first) { first = 0; continue; }
            if (!line[0]) continue;

            f1 = line;
            f2 = strchr(f1, '|'); if (!f2) continue; *f2++ = '\0';
            f3 = strchr(f2, '|'); if (!f3) continue; *f3++ = '\0';
            f4 = strchr(f3, '|'); if (!f4) continue; *f4++ = '\0';
            f5 = strchr(f4, '|'); if (!f5) continue; *f5++ = '\0';
            f6 = strchr(f5, '|'); if (!f6) continue; *f6++ = '\0';
            f7 = strchr(f6, '|');
            if (f7) *f7++ = '\0';

            {
                int id = atoi(f1);
                TransactionType type = (TransactionType)atoi(f3);
                CategoryId cat = (CategoryId)atoi(f4);
                double amt = atof(f5);
                double conf = f7 ? atof(f7) : 1.0;
                int added_id = db_add_transaction(db, f2, type, cat, amt, f6, conf);
                if (added_id > 0) {
                    db->transactions[db->tx_count - 1].id = id;
                    if (id > max_tx_id) max_tx_id = id;
                }
            }
        }
        fclose(fp);
    }
    db->next_tx_id = max_tx_id + 1;

    db->goal_count = 0;
    snprintf(path, sizeof(path), "%s/goals.csv", db->data_dir);
    fp = fopen(path, "r");
    if (fp) {
        int first = 1;
        while (fgets(line, sizeof(line), fp)) {
            char *nl = strpbrk(line, "\r\n");
            char *f1, *f2, *f3, *f4, *f5;
            if (nl) *nl = '\0';
            if (first) { first = 0; continue; }
            if (!line[0]) continue;

            f1 = line;
            f2 = strchr(f1, '|'); if (!f2) continue; *f2++ = '\0';
            f3 = strchr(f2, '|'); if (!f3) continue; *f3++ = '\0';
            f4 = strchr(f3, '|'); if (!f4) continue; *f4++ = '\0';
            f5 = strchr(f4, '|'); if (!f5) continue; *f5++ = '\0';

            {
                int id = atoi(f1);
                int added_id = db_add_goal(db, f2, atof(f3), atof(f4), atoi(f5));
                if (added_id > 0) {
                    db->goals[db->goal_count - 1].id = id;
                    if (id > max_goal_id) max_goal_id = id;
                }
            }
        }
        fclose(fp);
    }
    db->next_goal_id = max_goal_id + 1;

    return 0;
}

void db_seed_sample_data(FinanceDB *db) {
    char d[16];
    db->tx_count = 0;
    db->next_tx_id = 1;
    db->goal_count = 0;
    db->next_goal_id = 1;

    /* 3 months ago */
    get_offset_date(3, 1, d, sizeof(d));
    db_add_transaction(db, d, TX_INCOME, CAT_OTHER, 30000.0, "Monthly internship & allowance", 1.0);
    get_offset_date(3, 3, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_RENT, 8000.0, "Hostel room rent", 1.0);
    get_offset_date(3, 7, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_FOOD, 1850.0, "Mess & weekly groceries", 0.96);
    get_offset_date(3, 12, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_UTILITIES, 1150.0, "WiFi broadband and mobile recharge", 0.95);
    get_offset_date(3, 16, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_TRANSPORT, 1200.0, "Metro card recharge and bus pass", 0.94);
    get_offset_date(3, 21, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_EDUCATION, 1400.0, "Data structures textbook", 0.92);
    get_offset_date(3, 25, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_ENTERTAINMENT, 850.0, "Movie tickets and snacks", 0.91);
    get_offset_date(3, 27, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_SAVINGS, 5000.0, "Nifty 50 index mutual fund SIP", 0.98);

    /* 2 months ago */
    get_offset_date(2, 1, d, sizeof(d));
    db_add_transaction(db, d, TX_INCOME, CAT_OTHER, 32000.0, "Monthly stipend and tutoring", 1.0);
    get_offset_date(2, 2, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_RENT, 8000.0, "Hostel room rent", 1.0);
    get_offset_date(2, 6, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_FOOD, 2300.0, "Groceries and Swiggy dinner", 0.95);
    get_offset_date(2, 10, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_UTILITIES, 1300.0, "Electricity and WiFi bill", 0.96);
    get_offset_date(2, 14, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_TRANSPORT, 1450.0, "Uber cab and metro commute", 0.94);
    get_offset_date(2, 19, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_SHOPPING, 1900.0, "Amazon wireless mouse and shirt", 0.90);
    get_offset_date(2, 24, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_HEALTH, 650.0, "Pharmacy vitamins and checkup", 0.93);
    get_offset_date(2, 27, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_SAVINGS, 5500.0, "Monthly index SIP deposit", 0.98);

    /* 1 month ago */
    get_offset_date(1, 1, d, sizeof(d));
    db_add_transaction(db, d, TX_INCOME, CAT_OTHER, 32000.0, "Monthly stipend", 1.0);
    get_offset_date(1, 3, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_RENT, 8500.0, "PG room rent & maintenance", 1.0);
    get_offset_date(1, 7, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_FOOD, 2800.0, "Zomato orders and cafe coffee", 0.94);
    get_offset_date(1, 11, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_UTILITIES, 1450.0, "Electricity and mobile postpaid bill", 0.95);
    get_offset_date(1, 15, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_TRANSPORT, 1650.0, "Fuel and Ola rides to campus", 0.93);
    get_offset_date(1, 18, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_ENTERTAINMENT, 1400.0, "Netflix subscription and gaming", 0.94);
    get_offset_date(1, 22, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_EDUCATION, 1600.0, "Machine learning online course", 0.95);
    get_offset_date(1, 26, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_SAVINGS, 5500.0, "Mutual fund SIP", 0.98);

    /* Current month (includes an intentional spending anomaly for Z-score demo!) */
    get_offset_date(0, 1, d, sizeof(d));
    db_add_transaction(db, d, TX_INCOME, CAT_OTHER, 32000.0, "Monthly stipend", 1.0);
    get_offset_date(0, 2, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_RENT, 8500.0, "PG room rent", 1.0);
    get_offset_date(0, 4, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_FOOD, 1950.0, "Weekly groceries and lunch", 0.95);
    get_offset_date(0, 5, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_FOOD, 4800.0, "Birthday group dinner party at restaurant", 0.91);
    get_offset_date(0, 8, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_UTILITIES, 1520.0, "Broadband WiFi and electricity bill", 0.96);
    get_offset_date(0, 10, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_TRANSPORT, 1400.0, "Metro pass and auto commute", 0.94);
    get_offset_date(0, 12, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_SHOPPING, 2950.0, "Flipkart sneakers and headphones", 0.92);
    get_offset_date(0, 14, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_ENTERTAINMENT, 1100.0, "Weekend movie and Spotify", 0.93);
    get_offset_date(0, 15, d, sizeof(d));
    db_add_transaction(db, d, TX_EXPENSE, CAT_SAVINGS, 6000.0, "Monthly SIP investment", 0.99);

    /* Seed realistic goals */
    db_add_goal(db, "AI/ML Workstation Laptop", 75000.0, 22000.0, 10);
    db_add_goal(db, "6-Month Emergency Reserve", 110000.0, 45000.0, 14);
    db_add_goal(db, "Tech Conference & Certification", 18000.0, 6500.0, 4);
}

void db_reset_to_sample(FinanceDB *db) {
    int i;
    safe_copy(db->profile.name, "Mohit", MAX_NAME_LEN);
    db->profile.monthly_income = 32000.0;
    db->profile.monthly_savings_target = 7000.0;
    db->profile.emergency_fund = 45000.0;
    db->profile.monthly_debt_emi = 2500.0;
    db->profile.risk_profile = RISK_MODERATE;
    safe_copy(db->profile.currency, "INR", sizeof(db->profile.currency));
    for (i = 0; i < NUM_CATEGORIES; ++i) {
        db->category_budgets[i] = DEFAULT_BUDGETS[i];
    }
    db_seed_sample_data(db);
    db_save(db);
}
