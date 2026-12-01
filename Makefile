# make          -> compile dynamic-listing-tool (binaire statique, aucune dependance)
# make dynamic  -> version liee dynamiquement a libncursesw (plus petite)
CC      ?= gcc
CFLAGS  ?= -O2 -Wall -Wextra
SRC      = dynamic-listing-tool.c
BIN      = dynamic-listing-tool

$(BIN): $(SRC)
	$(CC) $(CFLAGS) -static -o $@ $< -lncursesw -ltinfo
	strip $@

dynamic: $(SRC)
	$(CC) $(CFLAGS) -o $(BIN) $< -lncursesw

clean:
	rm -f $(BIN)

.PHONY: dynamic clean
