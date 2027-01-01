# make            the server for this computer, build/link-server
# make test       the tests
# make windows    build/link-host.dll for the program in app/, made on Linux
# make example    the example of a menu, build/example
CC ?= cc
FLAGS := -std=gnu11 -O2 -Wall -Wextra $(CFLAGS)
LINK := $(wildcard link/*.c)
HEADERS := $(wildcard link/*.h server/*.h tests/*.h)

build/link-server: $(LINK) $(wildcard server/*.c) $(HEADERS)
	@mkdir -p build
	$(CC) $(FLAGS) $(filter %.c,$^) -o $@

build/example: $(LINK) example/menu.c $(HEADERS)
	@mkdir -p build
	$(CC) $(FLAGS) $(filter %.c,$^) -o $@ -lm

build/tests: $(LINK) server/host.c $(wildcard tests/*.c) $(HEADERS)
	@mkdir -p build
	$(CC) $(FLAGS) -g -DLINK_EVENTS=8 -fsanitize=address,undefined $(filter %.c,$^) -o $@ -lm

test: build/tests
	build/tests

example: build/example

windows:
	sh server/windows/build.sh build

clean:
	rm -rf build

.PHONY: test example windows clean
