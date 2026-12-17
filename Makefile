# ------------------------------------------------------------------------------
# Makefile
# Rémi Attab (remi.attab@gmail.com), 11 Jun 2023
# FreeBSD-style copyright and disclaimer apply
# ------------------------------------------------------------------------------

# -----------------------------------------------------------------------------
# config
# -----------------------------------------------------------------------------

PREFIX ?= build
TEST ?= utils geom map assets session ui ux panels editor engine
TEST_ARGS ?=

FUZZ_ITERS ?= 2000
FUZZ_ARGS ?= --fuzz --seed random --iters $(FUZZ_ITERS)

AFL_CC ?= afl-gcc-fast
AFL_ENV := $(AFL_ENV) AFL_SKIP_CPUFREQ=1
AFL_ENV := $(AFL_ENV) LIBGL_ALWAYS_SOFTWARE=1
AFL_ENV := $(AFL_ENV) LP_NUM_THREADS=1
AFL_ENV := $(AFL_ENV) ASAN_OPTIONS=abort_on_error=1:symbolize=0:detect_leaks=0
AFL_ENV := $(AFL_ENV) UBSAN_OPTIONS=abort_on_error=1:halt_on_error=1
AFL_ARGS ?=
unexport AFL_ARGS
AFL_TIMEOUT_ux_fuzz := 3000
AFL_TIMEOUT_render_fuzz := 1000+
AFL_TIMEOUT_script_fuzz := 500+
AFL_TIMEOUT_image_fuzz := 500+
AFL_TIMEOUT ?= $(or $(AFL_TIMEOUT_$(CASE)),100+)
CASE ?=

DEPS = glfw3 opengl freetype2 egl libpng libwebp libturbojpeg

WARN_CFLAGS := $(WARN_CFLAGS) -Wall
WARN_CFLAGS := $(WARN_CFLAGS) -Wextra
WARN_CFLAGS := $(WARN_CFLAGS) -Werror
WARN_CFLAGS := $(WARN_CFLAGS) -Wundef
WARN_CFLAGS := $(WARN_CFLAGS) -Wcast-align
WARN_CFLAGS := $(WARN_CFLAGS) -Wwrite-strings
WARN_CFLAGS := $(WARN_CFLAGS) -Wunreachable-code
WARN_CFLAGS := $(WARN_CFLAGS) -Wformat=2
WARN_CFLAGS := $(WARN_CFLAGS) -Winit-self
WARN_CFLAGS := $(WARN_CFLAGS) -Wlogical-op
WARN_CFLAGS := $(WARN_CFLAGS) -Wduplicated-cond
WARN_CFLAGS := $(WARN_CFLAGS) -Wduplicated-branches
WARN_CFLAGS := $(WARN_CFLAGS) -Wnull-dereference
WARN_CFLAGS := $(WARN_CFLAGS) -Wshadow
WARN_CFLAGS := $(WARN_CFLAGS) -Wmissing-prototypes
WARN_CFLAGS := $(WARN_CFLAGS) -Wtrampolines
WARN_CFLAGS := $(WARN_CFLAGS) -Wno-format-truncation
WARN_CFLAGS := $(WARN_CFLAGS) -Wno-address-of-packed-member

BASE_CFLAGS := $(CFLAGS)
BASE_CFLAGS := $(BASE_CFLAGS) -ggdb
BASE_CFLAGS := $(BASE_CFLAGS) -march=native
BASE_CFLAGS := $(BASE_CFLAGS) -pipe
BASE_CFLAGS := $(BASE_CFLAGS) -std=gnu23
BASE_CFLAGS := $(BASE_CFLAGS) -D_GNU_SOURCE
BASE_CFLAGS := $(BASE_CFLAGS) -lm
BASE_CFLAGS := $(BASE_CFLAGS) -pthread
BASE_CFLAGS := $(BASE_CFLAGS) -Isrc
BASE_CFLAGS := $(BASE_CFLAGS) -Isrc/engine
BASE_CFLAGS := $(BASE_CFLAGS) --embed-dir=.
BASE_CFLAGS := $(BASE_CFLAGS) $(foreach dep,$(DEPS),$(shell pkg-config --cflags $(dep)))
BASE_CFLAGS := $(BASE_CFLAGS) -fstrict-flex-arrays=3
BASE_CFLAGS := $(BASE_CFLAGS) $(WARN_CFLAGS)

CFLAGS := $(BASE_CFLAGS)
CFLAGS := $(CFLAGS) -O3
CFLAGS := $(CFLAGS) -D_FORTIFY_SOURCE=3
CFLAGS := $(CFLAGS) -ftrivial-auto-var-init=zero

SAN_CFLAGS := $(BASE_CFLAGS)
SAN_CFLAGS := $(SAN_CFLAGS) -O1
SAN_CFLAGS := $(SAN_CFLAGS) -fsanitize=address,undefined
SAN_CFLAGS := $(SAN_CFLAGS) -fno-omit-frame-pointer
SAN_CFLAGS := $(SAN_CFLAGS) -fno-sanitize-recover=all

AFL_CFLAGS := $(SAN_CFLAGS)

# Valgrind's VEX decoder lacks AVX-512 / x86-64-v4 support (KDE Bug 383010),
# so cap valgrind builds at AVX2 (-march=x86-64-v3 overrides -march=native).
VG_CFLAGS := $(CFLAGS)
VG_CFLAGS := $(VG_CFLAGS) -march=x86-64-v3

LIBS := $(foreach dep,$(DEPS),$(shell pkg-config --libs $(dep)))

VALGRIND_FLAGS := $(VALGRIND_FLAGS) --quiet
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --leak-check=full
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --track-origins=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --trace-children=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --error-exitcode=1
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --suppressions=locus.supp
VALGRIND_TEST_ARGS ?= --timeout 30000

OBJECTS_LOCUS := common utils geom map assets session ui ux panels editor engine
OBJECTS_NO_ENGINE := common utils geom
OBJECTS_NO_UI := common utils geom map assets session engine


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
	@mkdir -p $(PREFIX)/afl/obj/
	@mkdir -p $(PREFIX)/afl/test/
	@mkdir -p $(PREFIX)/vg/obj/
	@mkdir -p $(PREFIX)/vg/test/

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
SHADER_EXTS := vert frag geom comp
SHADER_SRCS := $(wildcard $(foreach ext,$(SHADER_EXTS),res/shaders/*.$(ext)))
SHADERS := $(foreach shader,$(SHADER_SRCS),$(PREFIX)/shaders/$(notdir $(shader)).glsl)
shaders: $(SHADERS)

$(PREFIX)/shaders/%.glsl: res/shaders/%
	@echo -e "\e[32m[shader]\e[0m $<"
	@glslang --quiet --glsl-version 450 -l $<
	@touch $@

$(PREFIX)/obj/engine.o: $(SHADERS)


# -----------------------------------------------------------------------------
# icons
# -----------------------------------------------------------------------------

ifneq ($(filter icons icons-fetch,$(MAKECMDGOALS)),)
ICON_STAMPS := $(shell python3 scripts/update-icons.py stamps)
endif

res/icons/upstream/%.stamp:
	@echo -e "\e[32m[icons]\e[0m fetch $(basename $*)"
	@python3 scripts/update-icons.py fetch --source $(basename $*)

.PHONY: icons-fetch
icons-fetch: $(ICON_STAMPS)

.PHONY: icons
icons: $(ICON_STAMPS)
	@echo -e "\e[32m[icons]\e[0m build"
	@python3 scripts/update-icons.py build


# -----------------------------------------------------------------------------
# cmds
# -----------------------------------------------------------------------------

.PHONY: cmds
cmds:
	@echo -e "\e[32m[cmds]\e[0m build"
	@python3 scripts/update-cmds.py

.PHONY: cmds-check
cmds-check:
	@echo -e "\e[32m[cmds]\e[0m check"
	@python3 scripts/update-cmds.py --check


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

$(PREFIX)/obj/test.o: test/test.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/obj/test-$(test).o)
$(PREFIX)/obj/test-%.o: test/%_test.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/test/$(test))
$(PREFIX)/test/%: $(PREFIX)/obj/test-%.o $(PREFIX)/obj/test.o $(PREFIX)/liblocus.a
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(CFLAGS)

# White-box exception strictly for engine (test/engine_test.c includes src/engine.c).
$(PREFIX)/obj/test-engine.o: $(SHADERS)
$(PREFIX)/test/engine: $(PREFIX)/obj/test-engine.o $(PREFIX)/obj/test.o $(foreach obj,$(OBJECTS_NO_ENGINE),$(PREFIX)/obj/$(obj).o)
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(CFLAGS)

$(PREFIX)/test/session: $(PREFIX)/obj/test-session.o $(PREFIX)/obj/test.o $(foreach obj,$(OBJECTS_NO_UI),$(PREFIX)/obj/$(obj).o)
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(CFLAGS)

test-%: $(PREFIX)/test/%
	@echo -e "\e[32m[test]\e[0m $@"
	@$< $(TEST_ARGS)

.PHONY: test
test: $(foreach test,$(TEST),test-$(test))


# -----------------------------------------------------------------------------
# valgrind
# -----------------------------------------------------------------------------

$(shell mkdir -p $(PREFIX)/vg/obj/ $(PREFIX)/vg/test/)
-include $(wildcard $(PREFIX)/vg/obj/*.d)

$(PREFIX)/vg/obj/%.o: src/%.c
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(VG_CFLAGS)

$(PREFIX)/vg/obj/%-main.o: src/%/main.c
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(VG_CFLAGS)

$(PREFIX)/vg/obj/engine.o: $(SHADERS)

$(PREFIX)/vg/liblocus.a: $(foreach obj,$(OBJECTS_LOCUS),$(PREFIX)/vg/obj/$(obj).o)
	@echo -e "\e[32m[ar]\e[0m $@"
	@ar rcs $@ $^

$(PREFIX)/vg/locus: $(PREFIX)/vg/obj/locus-main.o $(PREFIX)/vg/obj/locus.o $(PREFIX)/vg/liblocus.a
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(VG_CFLAGS)

$(PREFIX)/vg/obj/test.o: test/test.c
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(VG_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/vg/obj/test-$(test).o)
$(PREFIX)/vg/obj/test-%.o: test/%_test.c
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(VG_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/vg/test/$(test))
$(PREFIX)/vg/test/%: $(PREFIX)/vg/obj/test-%.o $(PREFIX)/vg/obj/test.o $(PREFIX)/vg/liblocus.a
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(VG_CFLAGS)

# White-box exception strictly for engine (test/engine_test.c includes src/engine.c).
$(PREFIX)/vg/obj/test-engine.o: $(SHADERS)
$(PREFIX)/vg/test/engine: $(PREFIX)/vg/obj/test-engine.o $(PREFIX)/vg/obj/test.o $(foreach obj,$(OBJECTS_NO_ENGINE),$(PREFIX)/vg/obj/$(obj).o)
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(VG_CFLAGS)

$(PREFIX)/vg/test/session: $(PREFIX)/vg/obj/test-session.o $(PREFIX)/vg/obj/test.o $(foreach obj,$(OBJECTS_NO_UI),$(PREFIX)/vg/obj/$(obj).o)
	@echo -e "\e[32m[vg]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(VG_CFLAGS)

valgrind-%: $(PREFIX)/vg/test/%
	@echo -e "\e[32m[test]\e[0m $@"
	@valgrind $(VALGRIND_FLAGS) $< $(VALGRIND_TEST_ARGS) $(TEST_ARGS)

valgrind-run: $(PREFIX)/vg/locus
	@echo -e "\e[32m[run]\e[0m $@"
	@valgrind $(VALGRIND_FLAGS) $(PREFIX)/vg/locus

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

$(PREFIX)/san/obj/test.o: test/test.c
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(SAN_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/san/obj/test-$(test).o)
$(PREFIX)/san/obj/test-%.o: test/%_test.c
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(SAN_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/san/test/$(test))
$(PREFIX)/san/test/%: $(PREFIX)/san/obj/test-%.o $(PREFIX)/san/obj/test.o $(PREFIX)/san/liblocus.a
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(SAN_CFLAGS)

# White-box exception strictly for engine (test/engine_test.c includes src/engine.c).
$(PREFIX)/san/obj/test-engine.o: $(SHADERS)
$(PREFIX)/san/test/engine: $(PREFIX)/san/obj/test-engine.o $(PREFIX)/san/obj/test.o $(foreach obj,$(OBJECTS_NO_ENGINE),$(PREFIX)/san/obj/$(obj).o)
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(SAN_CFLAGS)

$(PREFIX)/san/test/session: $(PREFIX)/san/obj/test-session.o $(PREFIX)/san/obj/test.o $(foreach obj,$(OBJECTS_NO_UI),$(PREFIX)/san/obj/$(obj).o)
	@echo -e "\e[32m[san]\e[0m $@"
	@$(CC) -o $@ $^ $(LIBS) $(SAN_CFLAGS)

san-%: $(PREFIX)/san/test/%
	@echo -e "\e[32m[san]\e[0m $@"
	@$< $(TEST_ARGS)

.PHONY: san
san: $(foreach test,$(TEST),san-$(test))


# -----------------------------------------------------------------------------
# fuzz
# -----------------------------------------------------------------------------

fuzz-%: $(PREFIX)/test/%
	@echo -e "\e[32m[fuzz]\e[0m $@"
	@$< $(FUZZ_ARGS) $(TEST_ARGS)

.PHONY: fuzz
fuzz: $(foreach test,$(TEST),fuzz-$(test))

fuzz-san-%: $(PREFIX)/san/test/%
	@echo -e "\e[32m[fuzz-san]\e[0m $@"
	@$< $(FUZZ_ARGS) $(TEST_ARGS)

.PHONY: fuzz-san
fuzz-san: $(foreach test,$(TEST),fuzz-san-$(test))

.PHONY: fuzz-list
fuzz-list: $(foreach test,$(TEST),$(PREFIX)/test/$(test))
	@for mod in $(TEST); do \
		cases=$$($(PREFIX)/test/$$mod -l --fuzz $(TEST_ARGS)); \
		if [ -n "$$cases" ]; then \
			echo -e "\e[32m[fuzz]\e[0m $$mod"; \
			printf '  %s\n' $$cases; \
		fi; \
	done


# -----------------------------------------------------------------------------
# afl
# -----------------------------------------------------------------------------

$(shell mkdir -p $(PREFIX)/afl/obj/ $(PREFIX)/afl/test/)
-include $(wildcard $(PREFIX)/afl/obj/*.d)

$(PREFIX)/afl/obj/%.o: src/%.c
	@echo -e "\e[32m[afl]\e[0m $@"
	@$(AFL_CC) -MMD -MP -c -o $@ $< $(AFL_CFLAGS)

$(PREFIX)/afl/obj/engine.o: $(SHADERS)

$(PREFIX)/afl/liblocus.a: $(foreach obj,$(OBJECTS_LOCUS),$(PREFIX)/afl/obj/$(obj).o)
	@echo -e "\e[32m[ar]\e[0m $@"
	@ar rcs $@ $^

$(PREFIX)/afl/obj/test.o: test/test.c
	@echo -e "\e[32m[afl]\e[0m $@"
	@$(AFL_CC) -MMD -MP -c -o $@ $< $(AFL_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/afl/obj/test-$(test).o)
$(PREFIX)/afl/obj/test-%.o: test/%_test.c
	@echo -e "\e[32m[afl]\e[0m $@"
	@$(AFL_CC) -MMD -MP -c -o $@ $< $(AFL_CFLAGS)

.PRECIOUS: $(foreach test,$(TEST),$(PREFIX)/afl/test/$(test))
$(PREFIX)/afl/test/%: $(PREFIX)/afl/obj/test-%.o $(PREFIX)/afl/obj/test.o $(PREFIX)/afl/liblocus.a
	@echo -e "\e[32m[afl]\e[0m $@"
	@$(AFL_CC) -o $@ $^ $(LIBS) $(AFL_CFLAGS)

# White-box exception strictly for engine (test/engine_test.c includes src/engine.c).
$(PREFIX)/afl/obj/test-engine.o: $(SHADERS)
$(PREFIX)/afl/test/engine: $(PREFIX)/afl/obj/test-engine.o $(PREFIX)/afl/obj/test.o $(foreach obj,$(OBJECTS_NO_ENGINE),$(PREFIX)/afl/obj/$(obj).o)
	@echo -e "\e[32m[afl]\e[0m $@"
	@$(AFL_CC) -o $@ $^ $(LIBS) $(AFL_CFLAGS)

$(PREFIX)/afl/test/session: $(PREFIX)/afl/obj/test-session.o $(PREFIX)/afl/obj/test.o $(foreach obj,$(OBJECTS_NO_UI),$(PREFIX)/afl/obj/$(obj).o)
	@echo -e "\e[32m[afl]\e[0m $@"
	@$(AFL_CC) -o $@ $^ $(LIBS) $(AFL_CFLAGS)

.PHONY: afl-build
afl-build: $(foreach test,$(TEST),$(PREFIX)/afl/test/$(test))

.PHONY: afl-setup
afl-setup:
	@echo -e "\e[32m[afl]\e[0m configuring kernel.core_pattern=core (resets on reboot)"
	@sudo sysctl -w kernel.core_pattern=core

afl-%: $(PREFIX)/afl/test/%
	@if [ -z "$(CASE)" ]; then \
		echo "error: CASE=<test_case> is required (e.g. make afl-utils CASE=token_fuzz)" >&2; \
		exit 2; \
	fi
	@mkdir -p $(PREFIX)/afl/out/$(CASE)
	@./scripts/afl-seeds.sh $(CASE) $(PREFIX)/afl/in/$(CASE)
	@echo -e "\e[32m[afl]\e[0m $@ ($(CASE))"
	@$(AFL_ENV) afl-fuzz -i $(PREFIX)/afl/in/$(CASE) -o $(PREFIX)/afl/out/$(CASE) $(if $(filter -t -t%,$(AFL_ARGS)),,$(if $(AFL_TIMEOUT),-t $(AFL_TIMEOUT))) $(AFL_ARGS) -- $< --afl -x $(CASE)


# -----------------------------------------------------------------------------
# analyze & check
# -----------------------------------------------------------------------------

ANALYZE_SRCS := \
	src/locus/main.c \
	src/locus.c \
	$(foreach obj,$(OBJECTS_LOCUS),src/$(obj).c) \
	test/test.c \
	$(wildcard test/*_test.c)

.PHONY: analyze
analyze:
	@for src in $(ANALYZE_SRCS); do \
		echo -e "\e[32m[analyze]\e[0m $$src"; \
		$(CC) -fanalyzer -fsyntax-only $$src $(CFLAGS) || exit 1; \
	done

.PHONY: check
check: cmds-check all san valgrind analyze
