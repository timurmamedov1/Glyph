CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Werror -g
# asan + ubsan, plus GC_STRESS so the gc runs on every allocation. a missing
# root turns into a use-after-free that asan catches right away
SANFLAGS = -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -DGC_STRESS
# writes a .d file per object listing the headers it included, so editing
# a header rebuilds only what uses it
DEPFLAGS = -MMD -MP
TARGET = glyph

SRCS = $(wildcard src/*.cpp)
OBJS = $(SRCS:src/%.cpp=build/obj/%.o)
SAN_OBJS = $(SRCS:src/%.cpp=build/san/%.o)
# everything but main, so gc_test links the real interpreter
LIB_OBJS = $(filter-out build/obj/main.o,$(OBJS))

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

build/obj/%.o: src/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

build/san/%.o: src/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $(DEPFLAGS) -c $< -o $@

build/tests/gc_test.o: tests/gc_test.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -c $< -o $@

test: $(TARGET)
	./run_tests.sh

gc_test: build/tests/gc_test.o $(LIB_OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

# checks the heap directly: garbage gets freed, live objects survive
gctest: gc_test
	./gc_test

glyph_san: $(SAN_OBJS)
	$(CXX) $(CXXFLAGS) $(SANFLAGS) -o $@ $^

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
	rm -rf build $(TARGET) gc_test glyph_san

-include $(OBJS:.o=.d) $(SAN_OBJS:.o=.d) build/tests/gc_test.d

.PHONY: test gctest sanitize valgrind bench clean
