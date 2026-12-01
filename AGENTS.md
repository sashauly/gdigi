# AGENTS.md

gdigi is a small C99/GTK3 MIDI SysEx editor for DigiTech pedals. There is no test suite; `make` is the only verification step.

## Build and verification

- `make` builds `./gdigi` (sources in `src/`, objects in `build/`). A modern alternative is `cmake -S . -B build-cmake && cmake --build build-cmake` (see `CMakeLists.txt`). CI runs via `.github/workflows/ci.yml` on Ubuntu/macOS with gcc/clang. On macOS use `make PKG_CONFIG=pkgconf` (needed for the CoreMIDI path).
- Flags are `-Wall -g -ansi -std=c99` (C99 wins over `-ansi`). Tree is clean under `-Wall`, but `-Wextra -Werror` currently fails; don't add stricter flags without fixing the callers first.
- `make clean` removes `build/*.o`; `make distclean` also removes depfiles, `images/gdigi_icon.h`, the binary, and `compile_commands.json`. `make format` runs clang-format. `make STRICT=1` enables -Wextra -Wpedantic -Werror (currently fails).
- `make install` honors `$(DESTDIR)` but does no `mkdir -p`; it installs the binary, desktop file, icon, and manpage — no `uninstall` target.
- pkg-config modules: `glib-2.0 gio-2.0 gtk+-3.0 gthread-2.0 libxml-2.0`, plus `-lexpat -lm`; Linux links `-lasound`, macOS links CoreMIDI/CoreFoundation. Override with `CC`, `PKG_CONFIG`, `EXTRA_CFLAGS`, `EXTRA_LDFLAGS`.

## Structure and wiring

- Sources live under `src/` (`gdigi.c` owns `main()`, option parsing, device discovery, and SysEx pack/unpack; `gui.c` builds the GTK UI; `effects.c` holds the large per-product effect/parameter tables; `preset.c`/`preset_xml.c` handle preset XML; `gtkknob.c` is the custom knob widget) and headers under `include/`. Build artifacts go to `build/`.
- `midi.c` only dispatches: it textually `#include`s `midi_coremidi.c` on macOS or `midi_alsa.c` elsewhere. Backends are not separate compilation units; their API is in `midi.h`.
- `images/gdigi_icon.h` is generated from `images/icon.png` by `gdk-pixbuf-csource --raw --name=gdigi_icon` and is gitignored. Root `knob.h` is a checked-in PNG byte array with no Makefile regeneration rule.
- Each setting reduces to an ID, position, and value. `HACKING` documents how to discover them from USB captures and X-Edit patch XML; IDs are in `gdigi.h` (MessageID) and `effects.h` (product IDs). Adding a parameter usually means a macro in `gdigi.h`, an `EffectSettings[]` entry in `effects.c`, and often `xml_settings[]`/`modifiers[]` entries. HACKING's console-output recipe is stale: there is no "Received parameter change" message — use `-D` debug flags (stderr) instead.
- Headers rely on include order: `effects.h` uses `PresetBank` and `gui.h` uses `SettingParam`/`Device`/`MessageID`, all from `gdigi.h`, which `.c` files include first. Shared tables (`supported_devices[]`, `xml_settings[]`) live in `effects.c` but are reached via local `extern`s, not headers.
- The reader thread applies parameter/global messages directly to GTK widgets and queues other replies for blocking main-thread requests (no timeout); GUI code sets `allow_send = FALSE` when reflecting device state to avoid echo loops. Widget registry keys are `(position << 16) | id`. Setting a parameter sends procedure `RECEIVE_PARAMETER_VALUE` (0x41), not a request code.
- Preset XML uses Expat for reading (`preset.c`) and libxml2 for writing (`preset_xml.c`); label/`xml_settings[]` tables live in `effects.c`. GeNetX data is parsed from XML but not emitted when exporting from device state.
- `main()` auto-detects devices and calls `select_device_dialog()` only when more than one is found, before `gui_create()`. With no device the app stays up in offline mode using the first supported device layout and an "gdigi (offline)" window title.

## Quirks to preserve

- MIDI backends invert the usual convention: `midi_open()` returns TRUE on error and FALSE on success; `gdigi.c` relies on this.
- `-D <flags>` is the only working debug option: the long name in `gdigi.c` is literally `debug-flags <flags>`, so `--debug-flags=x` fails as "Unknown option". In `set_debug_flags()`, `h` means host-bound messages and `H` means hex dump — the `--help` text swaps them.
- GTK3 deprecations are deliberate: `TODO(deprecation)` notes in `gui.c` and `gtkknob.c`, with locally suppressed warnings pending a GAction/GMenuModel and resource-icon migration. `gdigi.c` has `TODO(unused)` on backup/restore helpers; keep `G_GNUC_UNUSED` until they gain callers.
- `README.md` documents macOS build and offline startup. `HACKING`, `TODO`, the manpage, and CI are still upstream-era; HACKING's console recipe and the manpage's option list are stale. Trust the Makefile and current source over those docs.

## Agent skills

### Issue tracker

Issues and specs live in GitHub Issues on `sashauly/gdigi` (via `gh`). See `docs/agents/issue-tracker.md`.

### Triage labels

Uses the five canonical roles: `needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context layout: root `GLOSSARY.md` and `docs/adr/`. See `docs/agents/domain.md`.
