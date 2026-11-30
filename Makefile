# RetroTalk - 90년대 감성 GUI 메신저
# Copyright (c) 2026 류동엽, 강동우
# SPDX-License-Identifier: MIT

CC          ?= gcc
PKG_CONFIG  ?= pkg-config
CFLAGS      ?= -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wpedantic -O2 -g
CPPFLAGS    += -Iinclude
DEPFLAGS    := -MMD -MP
LDFLAGS     ?=

GTK_CFLAGS   := $(shell $(PKG_CONFIG) --cflags gtk4)
GTK_LIBS     := $(shell $(PKG_CONFIG) --libs gtk4)
SQLITE_CFLAGS:= $(shell $(PKG_CONFIG) --cflags sqlite3)
SQLITE_LIBS  := $(shell $(PKG_CONFIG) --libs sqlite3)
SSL_CFLAGS   := $(shell $(PKG_CONFIG) --cflags openssl)
SSL_LIBS     := $(shell $(PKG_CONFIG) --libs openssl)

BUILD        := build
COMMON_SRC   := $(wildcard src/common/*.c)
SERVER_SRC   := $(wildcard src/server/*.c)
CLIENT_SRC   := $(wildcard src/client/*.c)
COMMON_OBJ   := $(patsubst src/%.c,$(BUILD)/%.o,$(COMMON_SRC))
SERVER_OBJ   := $(patsubst src/%.c,$(BUILD)/%.o,$(SERVER_SRC))
CLIENT_OBJ   := $(patsubst src/%.c,$(BUILD)/%.o,$(CLIENT_SRC))

SERVER_BIN   := $(BUILD)/retrotalk-server
CLIENT_BIN   := $(BUILD)/retrotalk-client

.PHONY: all server client clean test run-server run-client stats install

all: server client

server: $(SERVER_BIN)
client: $(CLIENT_BIN)

$(SERVER_BIN): $(COMMON_OBJ) $(SERVER_OBJ)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) $(SQLITE_LIBS) $(SSL_LIBS) -lpthread

$(CLIENT_BIN): $(COMMON_OBJ) $(CLIENT_OBJ)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) $(GTK_LIBS) $(SSL_LIBS) -lpthread

build/common/%.o: src/common/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) $(SQLITE_CFLAGS) $(SSL_CFLAGS) -c $< -o $@

build/server/%.o: src/server/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) $(SQLITE_CFLAGS) $(SSL_CFLAGS) -c $< -o $@

build/client/%.o: src/client/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) $(GTK_CFLAGS) $(SSL_CFLAGS) -Wno-deprecated-declarations -Wno-pedantic -c $< -o $@

-include $(COMMON_OBJ:.o=.d) $(SERVER_OBJ:.o=.d) $(CLIENT_OBJ:.o=.d)

# ---- tests ---------------------------------------------------------------
$(BUILD)/test_protocol: tests/test_protocol.c $(BUILD)/common/protocol.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ -o $@

$(BUILD)/test_crypto: tests/test_crypto.c $(BUILD)/common/crypto.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SSL_CFLAGS) $^ -o $@ $(SSL_LIBS) -lpthread

$(BUILD)/test_db: tests/test_db.c $(BUILD)/server/db.o $(BUILD)/common/crypto.o $(BUILD)/common/util.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SQLITE_CFLAGS) $(SSL_CFLAGS) $^ -o $@ $(SQLITE_LIBS) $(SSL_LIBS) -lpthread

test: $(BUILD)/test_protocol $(BUILD)/test_crypto $(BUILD)/test_db $(SERVER_BIN)
	./$(BUILD)/test_protocol
	./$(BUILD)/test_crypto
	./$(BUILD)/test_db
	python3 tests/integration_test.py

# ---- convenience ---------------------------------------------------------
run-server: $(SERVER_BIN)
	./$(SERVER_BIN)

run-client: $(CLIENT_BIN)
	./$(CLIENT_BIN)

stats:
	@echo "소스 줄 수 (include + src):"
	@find include src -name '*.c' -o -name '*.h' | xargs wc -l | tail -1
	@echo "테스트/문서:"
	@find tests docs -type f \( -name '*.py' -o -name '*.c' -o -name '*.md' \) | xargs wc -l | tail -1

install: all
	install -d $(DESTDIR)/usr/local/bin
	install -m 0755 $(SERVER_BIN) $(DESTDIR)/usr/local/bin/
	install -m 0755 $(CLIENT_BIN) $(DESTDIR)/usr/local/bin/

clean:
	rm -rf $(BUILD) data
