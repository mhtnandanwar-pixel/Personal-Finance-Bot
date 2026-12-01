CC = gcc
CFLAGS = -std=c99 -O2 -Wall -Wextra -Iinclude
LDFLAGS = -lm
SRCS = src/finance_db.c src/ai_engine.c src/advisor_bot.c src/json_bridge.c src/main.c
TARGET = bin/finance_core.exe

all: $(TARGET)

$(TARGET): $(SRCS)
	@mkdir -p bin
	$(CC) $(CFLAGS) $(SRCS) $(LDFLAGS) -o $(TARGET)

test: $(TARGET)
	./$(TARGET) --test

cli: $(TARGET)
	./$(TARGET)

gui: $(TARGET)
	node gui/server.js --open

clean:
	rm -rf bin data_test_tmp
