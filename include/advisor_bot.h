#ifndef ADVISOR_BOT_H
#define ADVISOR_BOT_H

#include "ai_engine.h"
#include "finance_types.h"

void bot_process_message(FinanceDB *db, NBClassifier *nb,
                         const char *user_message, BotResponse *out);

#endif /* ADVISOR_BOT_H */
