CC ?= gcc
EXTRA_CFLAGS ?=
EXTRA_LDFLAGS ?=
PKG_CONFIG ?= pkg-config
UNAME_S := $(shell uname -s)

SRC_DIR := src
INC_DIR := include
BUILD_DIR := build
IMAGE_DIR := images

SRCS := $(SRC_DIR)/gdigi.c \
        $(SRC_DIR)/core/core.c $(SRC_DIR)/core/effects.c \
        $(SRC_DIR)/core/preset.c $(SRC_DIR)/core/preset_xml.c \
        $(SRC_DIR)/core/midi.c \
        $(SRC_DIR)/ui/gui.c $(SRC_DIR)/ui/gtkknob.c
OBJS := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(SRCS))
DEPFILES := $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/.%.m,$(SRCS))

CPPFLAGS := -I$(INC_DIR) -I. $(EXTRA_CPPFLAGS)
CFLAGS := $(shell $(PKG_CONFIG) --cflags glib-2.0 gio-2.0 gtk+-3.0 libxml-2.0) -Wall -g -ansi -std=c99 $(EXTRA_CFLAGS)
LDFLAGS = $(EXTRA_LDFLAGS)

ifeq ($(STRICT),1)
CFLAGS += -Wextra -Wpedantic -Werror
endif
LDADD := $(shell $(PKG_CONFIG) --libs glib-2.0 gio-2.0 gtk+-3.0 gthread-2.0 libxml-2.0) -lexpat -lm

ifeq ($(UNAME_S),Darwin)
LDADD += -framework CoreMIDI -framework CoreFoundation
else
LDFLAGS += -Wl,--as-needed
LDADD += -lasound
endif

ICON_HEADER := $(IMAGE_DIR)/gdigi_icon.h

.PHONY : clean distclean all
all: gdigi compile_commands.json

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

MJ_SUPPORTED := $(shell $(CC) -x c -MJ /dev/null -c /dev/null -o /dev/null >/dev/null 2>&1 && echo 1)
ifeq ($(MJ_SUPPORTED),1)
MJ_FLAG = -MJ $(BUILD_DIR)/$*.o.json
else
MJ_FLAG =
endif

$(BUILD_DIR)/%.o : $(SRC_DIR)/%.c | $(BUILD_DIR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MJ_FLAG) -c $< -o $@

# gui.c includes the generated icon header
$(BUILD_DIR)/ui/gui.o: $(ICON_HEADER)

$(BUILD_DIR)/.%.m : $(SRC_DIR)/%.c | $(BUILD_DIR)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -M -MF $@ -MG $<

gdigi: $(OBJS) $(ICON_HEADER)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDADD)

$(ICON_HEADER): $(IMAGE_DIR)/icon.png
	gdk-pixbuf-csource --raw --name=gdigi_icon $< > $@

compile_commands.json: $(OBJS)
	python3 scripts/gen_compile_commands.py

format:
	clang-format -i $(SRCS) $(wildcard include/*.h)

clean:
	rm -rf $(BUILD_DIR)

distclean : clean
	rm -f $(BUILD_DIR)/.*.m
	rm -f $(ICON_HEADER)
	rm -f gdigi compile_commands.json

install: gdigi
	install gdigi $(DESTDIR)/usr/bin
	install -m 0644 data/gdigi.desktop $(DESTDIR)/usr/share/applications/
	install -m 0644 $(IMAGE_DIR)/gdigi.png $(DESTDIR)/usr/share/icons/
	install -m 0644 docs/man/gdigi.1 $(DESTDIR)/usr/share/man/man1/

NODEP_TARGETS := clean distclean
depinc := 1
ifneq (,$(filter $(NODEP_TARGETS),$(MAKECMDGOALS)))
depinc := 0
endif
ifneq (,$(filter-out $(NODEP_TARGETS),$(MAKECMDGOALS)))
depinc := 1
endif

ifeq ($(depinc),1)
-include $(DEPFILES)
endif