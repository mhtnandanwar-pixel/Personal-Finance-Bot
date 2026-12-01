#include "ai_engine.h"
#include "finance_db.h"
#include "json_bridge.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

static FinanceDB g_db;
static NBClassifier g_nb;
static int g_initialized = 0;
static char *g_resp_buf = NULL;
static size_t g_resp_cap = 0;

EMSCRIPTEN_KEEPALIVE
int wasm_init(void) {
    if (g_initialized) {
        db_free(&g_db);
        g_initialized = 0;
    }
    if (db_init(&g_db, "data") != 0) {
        return -1;
    }
    nb_init(&g_nb, &g_db);
    g_initialized = 1;
    return 0;
}

EMSCRIPTEN_KEEPALIVE
const char *wasm_command(const char *cmd_line) {
    char line_buf[2048];
    FILE *fp;
    long sz;

    if (!g_initialized) {
        if (wasm_init() != 0) {
            return "{\"ok\":false,\"error\":\"WASM init failed\"}";
        }
    }

    if (!cmd_line) {
        return "{\"ok\":false,\"error\":\"Null command\"}";
    }

    strncpy(line_buf, cmd_line, sizeof(line_buf) - 1);
    line_buf[sizeof(line_buf) - 1] = '\0';

    fp = fopen("/_wasm_resp.json", "wb+");
    if (!fp) {
        return "{\"ok\":false,\"error\":\"Failed to open response buffer\"}";
    }

    json_bridge_dispatch(&g_db, &g_nb, line_buf, fp);

    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    if (sz < 0) sz = 0;
    fseek(fp, 0, SEEK_SET);

    if ((size_t)sz + 1 > g_resp_cap) {
        size_t new_cap = (size_t)sz + 1024;
        char *tmp = (char *)realloc(g_resp_buf, new_cap);
        if (!tmp) {
            fclose(fp);
            return "{\"ok\":false,\"error\":\"Out of memory\"}";
        }
        g_resp_buf = tmp;
        g_resp_cap = new_cap;
    }

    if (sz > 0) {
        size_t n = fread(g_resp_buf, 1, (size_t)sz, fp);
        g_resp_buf[n] = '\0';
    } else {
        strcpy(g_resp_buf, "{\"ok\":false,\"error\":\"Empty response\"}");
    }

    fclose(fp);
    return g_resp_buf;
}
