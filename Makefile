# xarm — builds natively inside SimpleOSv5 (Alpine i386, musl, gcc).
# `make CC=cc` on the host also works as a quick compile check.

PROG     := xarm
BUILD    := build

CC       ?= cc
CFLAGS   ?= -std=gnu11 -O2 -g -Wall -Wextra
CPPFLAGS += -MMD -MP
LDFLAGS  ?=
LDLIBS   ?=

# Build-time tools run on the machine doing the build: host compiler, and they
# never see CC/CFLAGS/LDFLAGS (which may be cross- or sysroot-specific).
HOSTCC     ?= cc
HOSTCFLAGS ?= -O2 -Wall -Wextra

XPP      := $(BUILD)/tools/xpp
PP_SRCS  := decode.c
SRCS     := $(filter-out $(PP_SRCS),$(wildcard *.c))
GEN_SRCS := $(PP_SRCS:%.c=$(BUILD)/gen/%.c)
OBJS     := $(SRCS:%.c=$(BUILD)/%.o) $(GEN_SRCS:.c=.o)
DEPS     := $(OBJS:.o=.d)

# Tests: every tests/<name>.c is a standalone program (with its own main) built to
# build/tests/<name>. Each links against all of xarm's objects except main.o.
TEST_SRCS := $(wildcard tests/*.c)
TEST_BINS := $(TEST_SRCS:tests/%.c=$(BUILD)/tests/%)
TEST_OBJS := $(TEST_BINS:%=%.o)
LIB_OBJS  := $(filter-out $(BUILD)/main.o,$(OBJS))
DEPS      += $(TEST_OBJS:.o=.d)

.PHONY: all clean test
all: $(BUILD)/$(PROG)
	chmod +x $<

$(BUILD)/$(PROG): $(OBJS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/%.o: %.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

# The preprocessor itself (host tool)
$(XPP): tools/xpp.c | $(BUILD)/tools
	$(HOSTCC) $(HOSTCFLAGS) $< -o $@

# .c -> generated C. Depends on the tool, so editing xpp.c regenerates everything.
$(BUILD)/gen/%.c: %.c $(XPP) | $(BUILD)/gen
	$(XPP) $< $@

# -I. lets generated code find xarm's headers from build/gen/
$(BUILD)/gen/%.o: $(BUILD)/gen/%.c | $(BUILD)/gen
	$(CC) $(CPPFLAGS) -I. $(CFLAGS) -c $< -o $@

# Keep generated .c files after a build (make would otherwise delete them as intermediates)
.SECONDARY: $(GEN_SRCS)

# -I. lets tests include xarm's headers
$(BUILD)/tests/%.o: tests/%.c | $(BUILD)/tests
	$(CC) $(CPPFLAGS) -I. $(CFLAGS) -c $< -o $@

$(TEST_BINS): $(BUILD)/tests/%: $(BUILD)/tests/%.o $(LIB_OBJS)
	$(CC) $(LDFLAGS) $^ $(LDLIBS) -o $@

.SECONDARY: $(TEST_OBJS)

# Build and run every test program; stops at the first failure.
test: $(TEST_BINS)
	@for t in $(TEST_BINS); do echo "== $$t"; ./$$t || exit 1; done

$(BUILD) $(BUILD)/tools $(BUILD)/gen $(BUILD)/tests:
	mkdir -p $@

clean:
	rm -rf $(BUILD)

-include $(DEPS)
