# Airlink OS - userspace build (static binaries, no external libraries besides libc + libm)
CC      ?= gcc
CFLAGS  := -O2 -std=gnu11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Iuserspace/include
LDFLAGS := -static
LDLIBS  := -lm

OBJ     := build/obj
BIN     := build/bin
LIBOBJ  := $(OBJ)/gfx.o $(OBJ)/input.o $(OBJ)/util.o
TARGETS := $(BIN)/airlink-dm $(BIN)/airlink-session

all: $(TARGETS)

$(OBJ) $(BIN):
	mkdir -p $@

$(OBJ)/%.o: userspace/lib/%.c | $(OBJ)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/dm_main.o: userspace/apps/dm/main.c | $(OBJ)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ)/session_%.o: userspace/apps/session/%.c | $(OBJ)
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN)/airlink-dm: $(OBJ)/dm_main.o $(LIBOBJ) | $(BIN)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

SESSION_OBJ := $(OBJ)/session_main.o $(OBJ)/session_term.o $(OBJ)/session_files.o $(OBJ)/session_settings.o
$(BIN)/airlink-session: $(SESSION_OBJ) $(LIBOBJ) | $(BIN)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

clean:
	rm -rf build/obj build/bin

.PHONY: all clean
