# ------------------------------------------------------------------------------
# Makefile
# Rémi Attab (remi.attab@gmail.com), 11 Jun 2023
# FreeBSD-style copyright and disclaimer apply
# ------------------------------------------------------------------------------

# -----------------------------------------------------------------------------
# config
# -----------------------------------------------------------------------------

PREFIX ?= build
TEST ?= ring

DEPS = glfw3 opengl freetype2

CFLAGS := $(CFLAGS) -ggdb -O3 -march=native -pipe -std=gnu23 -D_GNU_SOURCE -lm -pthread
CFLAGS := $(CFLAGS) -Isrc -Isrc/engine --embed-dir=.
CFLAGS := $(CFLAGS) $(foreach dep,$(DEPS),$(shell pkg-config --cflags $(dep)))
CFLAGS := $(CFLAGS) -Wall -Wextra
CFLAGS := $(CFLAGS) -Wundef
CFLAGS := $(CFLAGS) -Wcast-align
CFLAGS := $(CFLAGS) -Wwrite-strings
CFLAGS := $(CFLAGS) -Wunreachable-code
CFLAGS := $(CFLAGS) -Wformat=2
CFLAGS := $(CFLAGS) -Winit-self
CFLAGS := $(CFLAGS) -Wno-format-truncation
CFLAGS := $(CFLAGS) -Wno-implicit-fallthrough
CFLAGS := $(CFLAGS) -Wno-address-of-packed-member

SAN_CFLAGS := $(CFLAGS) -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all

LIBS := $(foreach dep,$(DEPS),$(shell pkg-config --libs $(dep)))

VALGRIND_FLAGS := $(VALGRIND_FLAGS) --quiet
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --leak-check=full
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --track-origins=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --trace-children=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --error-exitcode=1
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --suppressions=locus.supp

OBJECTS_LOCUS := common utils editor ui ux engine


# -----------------------------------------------------------------------------
# top
# -----------------------------------------------------------------------------

.PHONY: all
all: shaders locus test

.PHONY: clean
clean:
	@echo -e "\e[32m[clean]\e[0m"
	@rm -rf --preserve-root -- $(PREFIX)
	@mkdir -p $(PREFIX)/obj/
	@mkdir -p $(PREFIX)/shaders/
	@mkdir -p $(PREFIX)/test/
	@mkdir -p $(PREFIX)/san/obj/
	@mkdir -p $(PREFIX)/san/test/

$(shell mkdir -p $(PREFIX)/obj/)
-include $(wildcard $(PREFIX)/obj/*.d)

$(PREFIX)/obj/%.o: src/%.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)

$(PREFIX)/obj/%-main.o: src/%/main.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)


# -----------------------------------------------------------------------------
# shaders
# -----------------------------------------------------------------------------

$(shell mkdir -p $(PREFIX)/shaders/)
SHADERS := $(foreach shader,$(wildcard res/shaders/*),$(PREFIX)/shaders/$(notdir $(shader)).glsl)
shaders: $(SHADERS)

$(PREFIX)/shaders/%.glsl: res/shaders/%
	@echo -e "\e[32m[shader]\e[0m $<"
	@glslang --quiet --glsl-version 430 -l $<
	@touch $@

$(PREFIX)/obj/engine.o: $(SHADERS)


# -----------------------------------------------------------------------------
# locus
# -----------------------------------------------------------------------------

$(PREFIX)/liblocus.a: $(foreach obj,$(OBJECTS_LOCUS),$(PREFIX)/obj/$(obj).o)
	@echo -e "\e[32m[ar]\e[0m $@"
	@ar rcs $@ $^

$(PREFIX)/locus: $(PREFIX)/obj/locus-main.o $(PREFIX)/obj/locus.o $(PREFIX)/liblocus.a
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(CFLAGS)

.PHONY: locus
locus: $(PREFIX)/locus

.PHONY: run
run: $(PREFIX)/locus
	@echo -e "\e[32m[run]\e[0m $<"
	@$(PREFIX)/locus


# -----------------------------------------------------------------------------
# test
# -----------------------------------------------------------------------------

$(shell mkdir -p $(PREFIX)/test/)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/obj/test-$(test).o)
$(PREFIX)/obj/test-%.o: test/%_test.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/test/$(test))
$(PREFIX)/test/%: $(PREFIX)/obj/test-%.o $(PREFIX)/liblocus.a
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(CFLAGS)

test-%: $(PREFIX)/test/%
	@echo -e "\e[32m[test]\e[0m $@"
	@$< $(PREFIX)

.PHONY: test
test: $(foreach test,$(TEST),test-$(test))

valgrind-%: $(PREFIX)/test/%
	@echo -e "\e[32m[test]\e[0m $@"
	@valgrind $(VALGRIND_FLAGS) $<

valgrind-run: $(PREFIX)/locus
	@echo -e "\e[32m[run]\e[0m $@"
	@valgrind $(VALGRIND_FLAGS) $(PREFIX)/locus

.PHONY: valgrind
valgrind: $(foreach test,$(TEST),valgrind-$(test))


# -----------------------------------------------------------------------------
# san
# -----------------------------------------------------------------------------

$(shell mkdir -p $(PREFIX)/san/obj/ $(PREFIX)/san/test/)
-include $(wildcard $(PREFIX)/san/obj/*.d)

$(PREFIX)/san/obj/%.o: src/%.c
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(SAN_CFLAGS)

$(PREFIX)/san/obj/engine.o: $(SHADERS)

$(PREFIX)/san/liblocus.a: $(foreach obj,$(OBJECTS_LOCUS),$(PREFIX)/san/obj/$(obj).o)
	@echo -e "\e[32m[ar]\e[0m $@"
	@ar rcs $@ $^

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/san/obj/test-$(test).o)
$(PREFIX)/san/obj/test-%.o: test/%_test.c
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(SAN_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/san/test/$(test))
$(PREFIX)/san/test/%: $(PREFIX)/san/obj/test-%.o $(PREFIX)/san/liblocus.a
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(SAN_CFLAGS)

san-%: $(PREFIX)/san/test/%
	@echo -e "\e[32m[san]\e[0m $@"
	@$< $(PREFIX)

.PHONY: san
san: $(foreach test,$(TEST),san-$(test))


# -----------------------------------------------------------------------------
# analyze & check
# -----------------------------------------------------------------------------

ANALYZE_SRCS := \
	src/locus/main.c \
	src/locus.c \
	$(foreach obj,$(OBJECTS_LOCUS),src/$(obj).c) \
	$(wildcard test/*_test.c)

.PHONY: analyze
analyze:
	@for src in $(ANALYZE_SRCS); do \
		echo -e "\e[32m[analyze]\e[0m $$src"; \
		$(CC) -fanalyzer -fsyntax-only $$src $(CFLAGS) || exit 1; \
	done

.PHONY: check
check: all san valgrind analyze
