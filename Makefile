# ------------------------------------------------------------------------------
# Makefile
# Rémi Attab (remi.attab@gmail.com), 11 Jun 2023
# FreeBSD-style copyright and disclaimer apply
# ------------------------------------------------------------------------------

# -----------------------------------------------------------------------------
# config
# -----------------------------------------------------------------------------

PREFIX ?= build
TEST ?= utils geom map io assets session ui chrome panels editor engine
TEST_ARGS ?=
BENCH ?= utils geom map io assets ui engine editor
BENCH_ARGS ?=
MAP ?=
PERF_ARGS ?=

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
AFL_ROUND_ARGS ?=
AFL_TIMEOUT_chrome_fuzz := 3000
AFL_TIMEOUT_light_oracle_fuzz := 3000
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
BASE_CFLAGS := $(BASE_CFLAGS) -pthread
BASE_CFLAGS := $(BASE_CFLAGS) -Isrc
BASE_CFLAGS := $(BASE_CFLAGS) -Isrc/engine
BASE_CFLAGS := $(BASE_CFLAGS) --embed-dir=.
BASE_CFLAGS := $(BASE_CFLAGS) $(shell pkg-config --cflags $(DEPS))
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

LIBS := $(shell pkg-config --libs $(DEPS)) -lm

VALGRIND_FLAGS := $(VALGRIND_FLAGS) --quiet
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --leak-check=full
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --track-origins=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --trace-children=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --error-exitcode=1
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --suppressions=locus.supp
VALGRIND_TEST_ARGS ?= --timeout 90000

VG_LD_SO := /usr/lib/ld-linux-x86-64.so.2
VG_DEBUGINFO := $(PREFIX)/vg/debuginfo
VG_LD_DEBUG := $(VG_DEBUGINFO)/usr/lib/ld-linux-x86-64.so.2.debug

OBJECTS_LOCUS := common utils geom map io assets session ui chrome panels editor engine
OBJECTS_NO_ENGINE := common utils geom
OBJECTS_NO_UI := common utils geom map io assets session engine


# -----------------------------------------------------------------------------
# top
# -----------------------------------------------------------------------------

.PHONY: all
all: shaders locus test bench-build

.PHONY: clean
clean:
	@echo -e "\e[32m[clean]\e[0m"
	@rm -rf --preserve-root -- $(PREFIX)


# -----------------------------------------------------------------------------
# shaders
# -----------------------------------------------------------------------------

SHADER_EXTS := vert frag geom comp
SHADER_SRCS := $(wildcard $(foreach ext,$(SHADER_EXTS),res/shaders/*.$(ext)))
SHADERS := $(foreach shader,$(SHADER_SRCS),$(PREFIX)/shaders/$(notdir $(shader)).glsl)

$(PREFIX)/shaders:
	@mkdir -p $@

$(PREFIX)/shaders/%.glsl: res/shaders/% | $(PREFIX)/shaders
	@echo -e "\e[32m[shader]\e[0m $<"
	@glslang --quiet --glsl-version 450 -l $<
	@touch $@

.PHONY: shaders
shaders: $(SHADERS)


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

.PHONY: style-check
style-check:
	@echo -e "\e[32m[style]\e[0m check"
	@python3 scripts/csym.py --self-test
	@python3 scripts/check-style.py

.PHONY: style-audit
style-audit:
	@echo -e "\e[32m[style]\e[0m audit"
	@python3 scripts/check-style.py --changed

.PHONY: smells
smells:
	@echo -e "\e[32m[smells]\e[0m report"
	@python3 scripts/check-smells.py

.PHONY: smells-audit
smells-audit:
	@echo -e "\e[32m[smells]\e[0m audit"
	@python3 scripts/check-smells.py --changed


# -----------------------------------------------------------------------------
# flavors
# -----------------------------------------------------------------------------

# $(call build_flavor,dir,tag,cc_var,cflags_var)
define build_flavor
-include $$(wildcard $(1)/obj/*.d)

$(1)/obj $(1)/test $(1)/bench:
	@mkdir -p $$@

$(1)/obj/%.o: src/%.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

$(1)/obj/%-main.o: src/%/main.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

$(1)/obj/engine.o $(1)/obj/test-engine.o: $$(SHADERS)

$(1)/liblocus.a: $$(foreach obj,$$(OBJECTS_LOCUS),$(1)/obj/$$(obj).o)
	@echo -e "\e[32m[ar]\e[0m $$@"
	@ar rcs $$@ $$^

$(1)/locus: $(1)/obj/locus-main.o $(1)/obj/locus.o $(1)/liblocus.a
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -o $$@ $$^ $$(LIBS) $$($(4))

$(1)/obj/test.o: test/test.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

.PRECIOUS: $$(foreach test,$$(TEST),$(1)/obj/test-$$(test).o $(1)/test/$$(test))
$(1)/obj/test-%.o: test/%_test.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

$(1)/test/%: $(1)/obj/test-%.o $(1)/obj/test.o $(1)/liblocus.a | $(1)/test
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -o $$@ $$^ $$(LIBS) $$($(4))

# White-box exception strictly for engine (test/engine_test.c includes src/engine.c).
$(1)/test/engine: $(1)/obj/test-engine.o $(1)/obj/test.o $$(foreach obj,$$(OBJECTS_NO_ENGINE),$(1)/obj/$$(obj).o) | $(1)/test
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -o $$@ $$^ $$(LIBS) $$($(4))

# Pure headless link check for session (forbids ui/chrome/panels/editor).
$(1)/test/session: $(1)/obj/test-session.o $(1)/obj/test.o $$(foreach obj,$$(OBJECTS_NO_UI),$(1)/obj/$$(obj).o) | $(1)/test
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -o $$@ $$^ $$(LIBS) $$($(4))

# Pure headless link check for io (forbids assets/engine/ui/chrome).
$(1)/test/io: $(1)/obj/test-io.o $(1)/obj/test.o $$(foreach obj,$$(OBJECTS_NO_ENGINE),$(1)/obj/$$(obj).o) $(1)/obj/map.o $(1)/obj/io.o | $(1)/test
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -o $$@ $$^ $$(LIBS) $$($(4))

$(1)/obj/bench.o: bench/bench.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

$(1)/obj/bench-scenes.o: bench/scenes.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

.PRECIOUS: $$(foreach b,$$(BENCH),$(1)/obj/bench-$$(b).o $(1)/bench/$$(b))
$(1)/obj/bench-%.o: bench/%.c | $(1)/obj
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -MMD -MP -c -o $$@ $$< $$($(4))

$(1)/bench/%: $(1)/obj/bench-%.o $(1)/obj/bench.o $(1)/obj/bench-scenes.o $(1)/liblocus.a | $(1)/bench
	@echo -e "\e[32m[$(2)]\e[0m $$@"
	@$$($(3)) -o $$@ $$^ $$(LIBS) $$($(4))
endef

$(eval $(call build_flavor,$(PREFIX),build,CC,CFLAGS))
$(eval $(call build_flavor,$(PREFIX)/vg,vg,CC,VG_CFLAGS))
$(eval $(call build_flavor,$(PREFIX)/san,san,CC,SAN_CFLAGS))
$(eval $(call build_flavor,$(PREFIX)/afl,afl,AFL_CC,AFL_CFLAGS))


# -----------------------------------------------------------------------------
# locus
# -----------------------------------------------------------------------------

.PHONY: locus
locus: $(PREFIX)/locus

.PHONY: run
run: $(PREFIX)/locus
	@echo -e "\e[32m[run]\e[0m $<"
	@$(PREFIX)/locus


# -----------------------------------------------------------------------------
# test
# -----------------------------------------------------------------------------

test-%: $(PREFIX)/test/%
	@echo -e "\e[32m[test]\e[0m $@"
	@$< $(TEST_ARGS)

.PHONY: test
test: $(foreach test,$(TEST),test-$(test))


# -----------------------------------------------------------------------------
# valgrind
# -----------------------------------------------------------------------------

# Cache only ld.so debuginfo (required by Valgrind on stripped-glibc distros like
# Arch) so Valgrind can run with --enable-debuginfod=no and skip downloading or
# parsing huge Mesa/LLVM DWARF files on every headless EGL test.
$(VG_DEBUGINFO)/.ready: $(wildcard $(VG_LD_SO))
	@mkdir -p $(VG_DEBUGINFO)/usr/lib
	@rm -f $(VG_LD_DEBUG)
	@if command -v debuginfod-find >/dev/null 2>&1; then \
		dbg=$$(debuginfod-find debuginfo $(VG_LD_SO) 2>/dev/null || true); \
		if [ -n "$$dbg" ] && [ -f "$$dbg" ]; then \
			cp -f "$$dbg" $(VG_LD_DEBUG); \
			touch $@; \
		else \
			echo -e "\e[33m[valgrind]\e[0m debuginfod-find could not fetch ld.so debuginfo (offline?); retry with network" >&2; \
		fi; \
	else \
		touch $@; \
	fi

valgrind-%: $(PREFIX)/vg/test/% $(VG_DEBUGINFO)/.ready
	@echo -e "\e[32m[test]\e[0m $@"
	@vg_dbg=""; \
	if [ -f $(VG_LD_DEBUG) ]; then \
		vg_dbg="--enable-debuginfod=no --extra-debuginfo-path=$(VG_DEBUGINFO)"; \
	fi; \
	valgrind $$vg_dbg $(VALGRIND_FLAGS) $< $(VALGRIND_TEST_ARGS) $(TEST_ARGS)

.PHONY: valgrind-run
valgrind-run: $(PREFIX)/vg/locus $(VG_DEBUGINFO)/.ready
	@echo -e "\e[32m[run]\e[0m $@"
	@vg_dbg=""; \
	if [ -f $(VG_LD_DEBUG) ]; then \
		vg_dbg="--enable-debuginfod=no --extra-debuginfo-path=$(VG_DEBUGINFO)"; \
	fi; \
	valgrind $$vg_dbg $(VALGRIND_FLAGS) $(PREFIX)/vg/locus

.PHONY: valgrind
valgrind: $(foreach test,$(TEST),valgrind-$(test))


# -----------------------------------------------------------------------------
# san
# -----------------------------------------------------------------------------

san-%: $(PREFIX)/san/test/%
	@echo -e "\e[32m[san]\e[0m $@"
	@$< $(TEST_ARGS)

.PHONY: san
san: $(foreach test,$(TEST),san-$(test)) $(foreach b,$(BENCH),$(PREFIX)/san/bench/$(b))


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
# deep lighting oracle
# -----------------------------------------------------------------------------

ORACLE_ITERS     ?= 64
ORACLE_SEED      ?= random
ORACLE_DURATION  ?= 600
ORACLE_BATCH     ?= 32
ORACLE_THREADS   ?= 4
ORACLE_MAX_FAILS ?= 10
ORACLE_ARGS      ?=

.PHONY: oracle-deep
oracle-deep: $(PREFIX)/test/engine
	@echo -e "\e[32m[oracle-deep]\e[0m light_oracle_deep"
	@$< -s light_oracle_deep --timeout 60000 $(TEST_ARGS)

.PHONY: oracle-deep-fuzz
oracle-deep-fuzz: $(PREFIX)/test/engine
	@echo -e "\e[32m[oracle-deep]\e[0m light_oracle_deep_fuzz (iters=$(ORACLE_ITERS) seed=$(ORACLE_SEED))"
	@$< -x light_oracle_deep_fuzz --fuzz --seed $(ORACLE_SEED) --iters $(ORACLE_ITERS) --timeout 60000 $(TEST_ARGS)

.PHONY: oracle-deep-loop
oracle-deep-loop: $(PREFIX)/test/engine
	@echo -e "\e[32m[oracle-deep]\e[0m multi-seed loop (duration=$(ORACLE_DURATION)s batch=$(ORACLE_BATCH) threads=$(ORACLE_THREADS))"
	@python3 scripts/oracle-fuzz.py \
		--binary $< \
		--duration $(ORACLE_DURATION) \
		--batch $(ORACLE_BATCH) \
		--threads $(ORACLE_THREADS) \
		--max-failures $(ORACLE_MAX_FAILS) \
		$(ORACLE_ARGS)


# -----------------------------------------------------------------------------
# afl
# -----------------------------------------------------------------------------

.PHONY: afl-build
afl-build: $(foreach test,$(TEST),$(PREFIX)/afl/test/$(test))

.PHONY: afl-setup
afl-setup:
	@echo -e "\e[32m[afl]\e[0m configuring kernel.core_pattern=core (resets on reboot)"
	@sudo sysctl -w kernel.core_pattern=core

.PHONY: afl-round
afl-round:
	@python3 scripts/afl-round.py $(AFL_ROUND_ARGS)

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
	$(wildcard test/*_test.c) \
	$(wildcard bench/*.c)
ANALYZE_STAMPS := $(patsubst %.c,$(PREFIX)/analyze/%.ok,$(ANALYZE_SRCS))

-include $(patsubst %.ok,%.d,$(ANALYZE_STAMPS))

$(PREFIX)/analyze/src/engine.ok $(PREFIX)/analyze/test/engine_test.ok: $(SHADERS)

$(PREFIX)/analyze/%.ok: %.c
	@mkdir -p $(dir $@)
	@echo -e "\e[32m[analyze]\e[0m $<"
	@$(CC) -MMD -MP -MF $(@:.ok=.d) -MT $@ -fanalyzer -fsyntax-only $< $(CFLAGS)
	@touch $@

.PHONY: analyze
analyze: $(ANALYZE_STAMPS)

.PHONY: check
check: cmds-check style-check all san valgrind analyze


# -----------------------------------------------------------------------------
# bench & perf
# -----------------------------------------------------------------------------

.PHONY: bench-build
bench-build: $(foreach b,$(BENCH),$(PREFIX)/bench/$(b))

.PHONY: bench
bench: bench-build visual-assets
	@python3 scripts/bench.py run --bin-dir $(PREFIX)/bench --assets-dir $(PREFIX)/visual/assets $(BENCH_ARGS)

.PHONY: bench-quick
bench-quick: bench-build visual-assets
	@python3 scripts/bench.py quick --bin-dir $(PREFIX)/bench --assets-dir $(PREFIX)/visual/assets $(BENCH_ARGS)

.PHONY: bench-igpu
bench-igpu: bench-build visual-assets
	@python3 scripts/bench.py quick --bin-dir $(PREFIX)/bench --assets-dir $(PREFIX)/visual/assets --suite engine --suite editor --gpu integrated $(BENCH_ARGS)

.PHONY: bench-sw
bench-sw: bench-build visual-assets
	@python3 scripts/bench.py quick --bin-dir $(PREFIX)/bench --assets-dir $(PREFIX)/visual/assets --suite engine --suite editor --gpu software --iters 2 --warmup 1 $(BENCH_ARGS)

.PHONY: bench-compare
bench-compare:
	@python3 scripts/bench.py compare $(BENCH_ARGS)

.PHONY: bench-map
bench-map: bench-build
	@if [ -z "$(MAP)" ]; then \
		echo "error: MAP=<path> is required (e.g. make bench-map MAP=debug/dump.txt)" >&2; \
		exit 2; \
	fi
	@python3 scripts/bench.py map --bin-dir $(PREFIX)/bench --map "$(MAP)" $(BENCH_ARGS)

.PHONY: bench-trend
bench-trend:
	@python3 scripts/bench.py trend $(BENCH_ARGS)

.PHONY: bench-stat
bench-stat: bench-build visual-assets
	@if [ -z "$(CASE)" ]; then \
		echo "error: CASE=<case> is required (e.g. make bench-stat CASE=bvh_query_bbox_10k)" >&2; \
		exit 2; \
	fi
	@python3 scripts/bench-perf.py stat --bin-dir $(PREFIX)/bench --case "$(CASE)" $(if $(MAP),--map "$(MAP)",--assets-dir $(PREFIX)/visual/assets) $(PERF_ARGS)

.PHONY: bench-flame
bench-flame: bench-build visual-assets
	@if [ -z "$(CASE)" ]; then \
		echo "error: CASE=<case> is required (e.g. make bench-flame CASE=poly_bool_union_rooms)" >&2; \
		exit 2; \
	fi
	@python3 scripts/bench-perf.py flame --bin-dir $(PREFIX)/bench --case "$(CASE)" $(if $(MAP),--map "$(MAP)",--assets-dir $(PREFIX)/visual/assets) $(PERF_ARGS)

.PHONY: bench-flame-live
bench-flame-live: $(PREFIX)/locus
	@python3 scripts/bench-perf.py flame-live --locus $(PREFIX)/locus $(PERF_ARGS)

.PHONY: bench-stat-live
bench-stat-live: $(PREFIX)/locus
	@python3 scripts/bench-perf.py stat-live --locus $(PREFIX)/locus $(PERF_ARGS)

.PHONY: bench-live-report
bench-live-report:
	@if [ -z "$(FILE)" ]; then \
		echo "error: FILE=<path> is required (e.g. make bench-live-report FILE=.bench/live/live_*.json)" >&2; \
		exit 2; \
	fi
	@python3 scripts/bench-perf.py report "$(FILE)"

.PHONY: bench-flame-diff
bench-flame-diff:
	@python3 scripts/bench-perf.py flame-diff $(PERF_ARGS)

.PHONY: bench-annotate
bench-annotate:
	@python3 scripts/bench-perf.py annotate $(PERF_ARGS)

.PHONY: bench-clean
bench-clean:
	@python3 scripts/bench-perf.py clean $(PERF_ARGS)

bench-%: $(PREFIX)/bench/%
	@echo -e "\e[32m[bench]\e[0m $@"
	@$< $(BENCH_ARGS)


# -----------------------------------------------------------------------------
# visual review
# -----------------------------------------------------------------------------

VISUAL_BASE    ?= master
VISUAL_SCRIPTS ?=
VISUAL_HIDPI   ?= workspace curves objects_stress lighting_stress brush_stress perf_hud
VISUAL_SIZE    ?= 1280x800

.PHONY: visual-assets
visual-assets:
	@echo -e "\e[32m[visual]\e[0m generating synthetic SVG test assets"
	@python3 ./scripts/gen-test-assets.py $(PREFIX)/visual/assets

.PHONY: visual visual-review
visual: $(PREFIX)/locus visual-assets
	@python3 ./scripts/visual-diff.py \
		--locus $(PREFIX)/locus \
		--assets $(PREFIX)/visual/assets \
		--out $(PREFIX)/visual \
		--base "$(VISUAL_BASE)" \
		--scripts "$(VISUAL_SCRIPTS)" \
		--hidpi-scripts "$(VISUAL_HIDPI)" \
		--size "$(VISUAL_SIZE)"

visual-review: visual
