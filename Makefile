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

DEPS = opus alsa glfw3 opengl freetype2

CFLAGS := $(CFLAGS) -ggdb -O3 -march=native -pipe -std=gnu2x -D_GNU_SOURCE -lm -pthread
CFLAGS := $(CFLAGS) -Isrc -Isrc/engine
CFLAGS := $(CFLAGS) -DLOCUS_BUILD_PREFIX="$(PREFIX)"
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

LIBS := $(foreach dep,$(DEPS),$(shell pkg-config --libs $(dep)))

VALGRIND_FLAGS := $(VALGRIND_FLAGS) --quiet
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --leak-check=full
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --track-origins=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --trace-children=yes
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --error-exitcode=1
VALGRIND_FLAGS := $(VALGRIND_FLAGS) --suppressions=locus.supp

ASM := src/res.S

OBJECTS_LOCUS := common utils editor ui ux engine

SOUNDS := $(SOUNDS) $(wildcard res/sounds/*.wav)
SOUNDS := $(SOUNDS) $(wildcard res/sounds/*.opus)


# -----------------------------------------------------------------------------
# top
# -----------------------------------------------------------------------------

.PHONY: all
all: res locus test

.PHONY: clean
clean:
	@echo -e "\e[32m[clean]\e[0m"
	@rm -rf --preserve-root -- $(PREFIX)
	@mkdir -p $(PREFIX)/obj/
	@mkdir -p $(PREFIX)/test/

$(shell mkdir -p $(PREFIX)/obj/)
-include $(wildcard $(PREFIX)/obj/*.d)

$(PREFIX)/obj/%.o: src/%.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)

$(PREFIX)/obj/%-main.o: src/%/main.c
	@echo -e "\e[32m[build]\e[0m $@"
	@$(CC) -MMD -MP -c -o $@ $< $(CFLAGS)


# -----------------------------------------------------------------------------
# res
# -----------------------------------------------------------------------------

$(shell mkdir -p $(PREFIX)/sounds/)
OPUS := $(foreach sound, $(SOUNDS), $(PREFIX)/sounds/$(basename $(notdir $(sound))).opus)

.PHONY: sounds
sounds: $(OPUS)

$(PREFIX)/sounds/%.opus: res/sounds/%.*
	@echo -e "\e[32m[sound]\e[0m $@"
	@ffmpeg -y -v error -i $< -strict -2 -acodec opus -ac 2 -ar 48000 $@


$(shell mkdir -p $(PREFIX)/shaders/)
SHADERS := $(foreach shader,$(wildcard res/shaders/*),$(PREFIX)/shaders/$(notdir $(shader)).glsl)
shaders: $(SHADERS)

$(PREFIX)/shaders/%.glsl: res/shaders/%
	@echo -e "\e[32m[shader]\e[0m $<"
	@glslang --quiet --glsl-version 430 -l $<
	@touch $@


src/res.S: $(wildcard res/img/*.bmp)
src/res.S: $(wildcard res/font/*.otf)
src/res.S: $(OPUS) $(SHADERS)
	@echo -e "\e[32m[res]\e[0m $@"
	@touch $@


# -----------------------------------------------------------------------------
# locus
# -----------------------------------------------------------------------------

$(PREFIX)/liblocus.a: $(foreach obj,$(OBJECTS_LOCUS),$(PREFIX)/obj/$(obj).o)
	@echo -e "\e[32m[ar]\e[0m $@"
	@ar rcs $@ $^

$(PREFIX)/locus: $(PREFIX)/obj/locus-main.o $(PREFIX)/obj/locus.o $(PREFIX)/liblocus.a $(ASM)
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
$(PREFIX)/test/%: $(PREFIX)/obj/test-%.o $(PREFIX)/liblocus.a $(ASM)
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
