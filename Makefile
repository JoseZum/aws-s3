CC = gcc
CFLAGS = -Wall -Wextra -O2 -std=c11 -D_DEFAULT_SOURCE
SRC = src
BIN = bin
COMMON = $(SRC)/netutil.c $(SRC)/protocol.c $(SRC)/pathutil.c $(SRC)/bucket.c

all: $(BIN)/aws-s3 $(BIN)/aws-s3_server

$(BIN):
	mkdir -p $(BIN)

$(BIN)/aws-s3: $(SRC)/client.c $(COMMON) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $(SRC)/client.c $(COMMON)

$(BIN)/aws-s3_server: $(SRC)/server.c $(COMMON) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $(SRC)/server.c $(COMMON)

clean:
	rm -rf $(BIN)

.PHONY: all clean
