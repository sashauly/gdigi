CC ?= gcc
AR ?= ar
PKG_CONFIG ?= pkg-config
EXTRA_CFLAGS ?=
EXTRA_LDFLAGS ?=
WITH_MIDI ?= 1
UNAME_S := $(shell uname -s)
BUILD_DIR := build
CPPFLAGS += -Iinclude -I. $(EXTRA_CPPFLAGS)
CFLAGS := -Wall -g -ansi -std=c99 $(EXTRA_CFLAGS)
LDFLAGS += $(EXTRA_LDFLAGS)
ifeq ($(STRICT),1)
CFLAGS += -Wextra -Wpedantic -Werror
endif

CORE_SRCS := src/core/common.c src/core/device.c src/core/effects.c src/core/preset.c src/core/protocol.c src/core/session.c
XML_SRCS := src/formats/preset_xml.c
MIDI_SRCS := src/midi/devices.c
UI_SRCS := src/ui/main.c src/ui/controller.c src/ui/layout.c src/ui/gui.c src/ui/gtkknob.c
CLI_SRCS := src/cli/main.c
ifeq ($(UNAME_S),Darwin)
MIDI_SRCS += src/midi/coremidi.c
MIDI_LIBS := -framework CoreMIDI -framework CoreFoundation -lpthread
else
MIDI_SRCS += src/midi/alsa.c
MIDI_LIBS := -lasound
endif
CORE_OBJS := $(CORE_SRCS:src/%.c=$(BUILD_DIR)/%.o)
XML_OBJS := $(XML_SRCS:src/%.c=$(BUILD_DIR)/%.o)
MIDI_OBJS := $(MIDI_SRCS:src/%.c=$(BUILD_DIR)/%.o)
UI_OBJS := $(UI_SRCS:src/%.c=$(BUILD_DIR)/%.o)
CLI_OBJS := $(CLI_SRCS:src/%.c=$(BUILD_DIR)/%.o)
CLI_CONFIG := $(BUILD_DIR)/cli/midi-config
CLI_CONFIG_VALUE := $(shell cat $(CLI_CONFIG) 2>/dev/null)
ifneq ($(CLI_CONFIG_VALUE),$(WITH_MIDI))
.PHONY: $(CLI_CONFIG) gdigi-cli
endif
ALL_OBJS := $(CORE_OBJS) $(XML_OBJS) $(MIDI_OBJS) $(UI_OBJS) $(CLI_OBJS)
XML_CFLAGS = $(shell $(PKG_CONFIG) --cflags libxml-2.0)
XML_LIBS = $(shell $(PKG_CONFIG) --libs libxml-2.0)
GTK_CFLAGS = $(shell $(PKG_CONFIG) --cflags gtk+-3.0)
GTK_LIBS = $(shell $(PKG_CONFIG) --libs gtk+-3.0)

.PHONY: all core cli clean distclean format install
all: gdigi gdigi-cli compile_commands.json
core: libgdigi.a
cli: gdigi-cli

MJ_SUPPORTED := $(shell $(CC) -x c -MJ /dev/null -c /dev/null -o /dev/null >/dev/null 2>&1 && echo 1)
ifeq ($(MJ_SUPPORTED),1)
MJ_FLAG = -MJ $@.json
endif

$(BUILD_DIR)/formats/%.o: src/formats/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(XML_CFLAGS) $(CFLAGS) $(MJ_FLAG) -MMD -MP -c $< -o $@
$(BUILD_DIR)/ui/%.o: src/ui/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(GTK_CFLAGS) $(CFLAGS) $(MJ_FLAG) -MMD -MP -c $< -o $@
$(BUILD_DIR)/cli/%.o: src/cli/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) -DGDIGI_WITH_MIDI=$(WITH_MIDI) $(CFLAGS) $(MJ_FLAG) -MMD -MP -c $< -o $@

# Rebuild the CLI when its MIDI option changes in either direction.
$(CLI_OBJS): $(CLI_CONFIG)
$(CLI_CONFIG):
	@mkdir -p $(dir $@)
	@printf '%s\n' '$(WITH_MIDI)' > $@

$(BUILD_DIR)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MJ_FLAG) -MMD -MP -c $< -o $@

libgdigi.a: $(CORE_OBJS)
	$(AR) rcs $@ $^
libgdigi_xml.a: $(XML_OBJS)
	$(AR) rcs $@ $^
libgdigi_midi.a: $(MIDI_OBJS)
	$(AR) rcs $@ $^
gdigi: $(UI_OBJS) libgdigi_xml.a libgdigi_midi.a libgdigi.a
	$(CC) $(LDFLAGS) -o $@ $^ $(GTK_LIBS) $(XML_LIBS) $(MIDI_LIBS) -lm
ifeq ($(WITH_MIDI),1)
CLI_MIDI_DEP := libgdigi_midi.a
CLI_MIDI_LIBS := $(MIDI_LIBS)
endif
gdigi-cli: $(CLI_OBJS) libgdigi_xml.a $(CLI_MIDI_DEP) libgdigi.a
	$(CC) $(LDFLAGS) -o $@ $^ $(XML_LIBS) $(CLI_MIDI_LIBS) -lm

images/gdigi_icon.h: images/icon.png
	gdk-pixbuf-csource --raw --name=gdigi_icon $< > $@
$(BUILD_DIR)/ui/gui.o: images/gdigi_icon.h
compile_commands.json: $(ALL_OBJS)
	python3 scripts/gen_compile_commands.py
format:
	clang-format -i $(CORE_SRCS) $(XML_SRCS) $(MIDI_SRCS) $(UI_SRCS) $(CLI_SRCS) include/*.h src/core/internal.h src/midi/internal.h src/ui/controller.h src/ui/layout.h
clean:
	rm -rf $(BUILD_DIR)
	rm -f libgdigi.a libgdigi_xml.a libgdigi_midi.a
distclean: clean
	rm -f gdigi gdigi-cli compile_commands.json images/gdigi_icon.h
install: gdigi
	install gdigi $(DESTDIR)/usr/bin
	install -m 0644 data/gdigi.desktop $(DESTDIR)/usr/share/applications/
	install -m 0644 images/gdigi.png $(DESTDIR)/usr/share/icons/
	install -m 0644 docs/man/gdigi.1 $(DESTDIR)/usr/share/man/man1/
-include $(ALL_OBJS:.o=.d)
