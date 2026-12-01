#ifndef FINANCE_DB_H
#define FINANCE_DB_H

#include "finance_types.h"

const char *category_name(CategoryId cat);
BudgetBucket category_bucket(CategoryId cat);
const char *bucket_name(BudgetBucket b);
CategoryId category_from_string(const char *str);
const char *risk_profile_name(RiskProfile r);
RiskProfile risk_profile_from_string(const char *str);
void get_today_date(char *buf, int buf_size);

int db_init(FinanceDB *db, const char *data_dir);
void db_free(FinanceDB *db);
int db_load(FinanceDB *db);
int db_save(const FinanceDB *db);
void db_seed_sample_data(FinanceDB *db);
void db_reset_to_sample(FinanceDB *db);

int db_add_transaction(FinanceDB *db, const char *date, TransactionType type,
                       CategoryId category, double amount,
                       const char *description, double ai_confidence);
int db_delete_transaction(FinanceDB *db, int tx_id);

int db_add_goal(FinanceDB *db, const char *name, double target_amount,
                double current_saved, int target_months);
int db_delete_goal(FinanceDB *db, int goal_id);
int db_update_goal_saved(FinanceDB *db, int goal_id, double new_saved);

void db_update_profile(FinanceDB *db, const char *name, double monthly_income,
                       double savings_target, double emergency_fund,
                       double monthly_debt_emi, RiskProfile risk);
void db_set_budget(FinanceDB *db, CategoryId cat, double limit);

#endif /* FINANCE_DB_H */
