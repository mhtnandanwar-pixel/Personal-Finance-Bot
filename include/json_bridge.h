#ifndef JSON_BRIDGE_H
#define JSON_BRIDGE_H

#include "ai_engine.h"
#include "finance_types.h"
#include <stdio.h>

void print_json_escaped(FILE *out, const char *s);
void print_full_state_json(FILE *out, const FinanceDB *db, const NBClassifier *nb);
int json_bridge_dispatch(FinanceDB *db, NBClassifier *nb, char *line, FILE *out);
int run_server_loop(FinanceDB *db, NBClassifier *nb);

#endif /* JSON_BRIDGE_H */
