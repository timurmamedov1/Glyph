LANG = g++
FLAGS = -std=c++17 -Wall -Wextra -Werror -g
# asan + ubsan, plus GC_STRESS so the gc runs on every allocation. a missing
# root turns into a use-after-free that asan catches right away
SANFLAGS = -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -DGC_STRESS
SRC = src/main.cpp
# headers are listed so editing one triggers a rebuild, everything lives in them
HEADERS = $(wildcard src/*.h)
TARGET = glyph

$(TARGET): $(SRC) $(HEADERS)
	$(LANG) $(FLAGS) -o $(TARGET) $(SRC)

test: $(TARGET)
	./run_tests.sh

gc_test: tests/gc_test.cpp $(HEADERS)
	$(LANG) $(FLAGS) -o gc_test tests/gc_test.cpp

# checks the heap directly: garbage gets freed, live closures survive
gctest: gc_test
	./gc_test

glyph_san: $(SRC) $(HEADERS)
	$(LANG) $(FLAGS) $(SANFLAGS) -o glyph_san $(SRC)

# reruns every test program against the sanitizer build
sanitize: glyph_san
	GLYPH=./glyph_san ./run_tests.sh

# catches uninitialized reads asan misses, plus leaks. linux only
VALGRIND = valgrind -q --error-exitcode=1 --leak-check=full --show-leak-kinds=definite,indirect --errors-for-leak-kinds=definite,indirect --track-origins=yes

valgrind: $(TARGET) gc_test
	RUNNER="$(VALGRIND)" ./run_tests.sh
	$(VALGRIND) ./gc_test

# peak memory, closures in thousands: make bench closures=1000
closures ?= 200

bench: $(TARGET)
	CLOSURES=$(closures) ./bench/peak_mem.sh

clean:
	rm -f $(TARGET) gc_test glyph_san

.PHONY: test gctest sanitize valgrind bench clean
