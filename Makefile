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

.PHONY: all clean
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

$(BUILD) $(BUILD)/tools $(BUILD)/gen:
	mkdir -p $@

clean:
	rm -rf $(BUILD)

-include $(DEPS)
