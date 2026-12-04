# Control your Digitech effect pedal under Linux and macOS!

gdigi is a tool aimed to provide X-Edit functionality to Linux and macOS users. [Official website](http://desowin.org/gdigi/).

[![Build Status](https://travis-ci.org/desowin/gdigi.svg?branch=master)](https://travis-ci.org/desowin/gdigi)

## Supported devices

- RP150
- RP155
- RP250
- RP255
- RP355
- RP500
- RP1000
- GNX3000
- GNX4K

## Setup

gdigi is available in major Linux distributions. In Debian/Ubuntu it can be installed using `sudo apt-get install gdigi`. On macOS, build from source with Homebrew dependencies.

### Building instructions

The GUI uses GTK+ 3 and GLib. Preset XML uses libxml2, and MIDI uses ALSA on Linux or CoreMIDI on macOS. The C99 core library has no external dependencies.

Following commands can be used in order to build latest (development) version on Debian/Ubuntu system:

``` sh
sudo apt-get install build-essential libasound2-dev libgtk-3-dev libglib2.0-dev libxml2-dev librsvg2-common
wget https://github.com/desowin/gdigi/archive/master.tar.gz -O gdigi-master.tar.gz
tar xvzpf gdigi-master.tar.gz
cd gdigi-master
make
./gdigi
```

On macOS, install dependencies with Homebrew and build with `pkgconf`:

``` sh
brew install pkgconf gtk+3 glib libxml2 librsvg
git clone https://github.com/desowin/gdigi.git
cd gdigi
make PKG_CONFIG=pkgconf
./gdigi
```

`librsvg` supplies GTK's SVG image loader, including the checkbox theme images. If GTK reports that it cannot load `check-symbolic.svg`, install this dependency and restart gdigi.

## Usage

Command line options:

--device (-d)

On Linux, the device is an ALSA raw MIDI port (for example `hw:1,0,0`). On macOS, it is a CoreMIDI endpoint display name (for example `DigiTech RP355`).

Example:
``` sh
# Linux
gdigi -d hw:1,0,0
gdigi --device=hw:1,0,0

# macOS
gdigi -d "DigiTech RP355"
gdigi --device="DigiTech RP355"
```

When no device is specified, gdigi auto-detects connected DigiTech devices. If none are found, it stays open in offline mode using the first supported device layout; device-specific controls that require live MIDI remain inactive until a device is connected.

### Development

Sources live in `src/`, headers in `include/`. Besides `make`, a CMake build is available:

``` sh
cmake -S . -B build-cmake
cmake --build build-cmake
```

The source is divided by responsibility:

- `src/core/`: catalog, owned preset model, SysEx codec, and passive sessions in `libgdigi.a`. Sessions receive bytes and monotonic time and emit events; the host owns I/O and scheduling. See `include/gdigi_session.h` for ownership and threading rules.
- `src/formats/`: XML import/export adapter in `libgdigi_xml.a`.
- `src/midi/`: nonblocking ALSA/CoreMIDI adapters in `libgdigi_midi.a`.
- `src/ui/`: GTK view, layout, and controller. The controller drives sessions on the GTK thread.
- `src/cli/`: preset inspection and editing using the same model and session as the GUI.

Build only the core with `make core` (no pkg-config or GTK required). To build the CLI without GTK or MIDI support:

``` sh
cmake -S . -B build-cli -DGDIGI_BUILD_GUI=OFF -DGDIGI_CLI_MIDI=OFF
cmake --build build-cli
./build-cli/gdigi-cli list
./build-cli/gdigi-cli show input.rp255p
./build-cli/gdigi-cli edit input.rp255p output.rp255p POSITION ID VALUE
```

`POSITION`, `ID`, and `VALUE` accept decimal or `0x`-prefixed hexadecimal numbers. A core-only CMake build uses `-DGDIGI_BUILD_GUI=OFF -DGDIGI_BUILD_CLI=OFF`.

Optional strict warnings: `make STRICT=1` or `cmake -S . -B build-cmake -DGDIGI_STRICT=ON`.
Format code with `make format`. VS Code settings are provided in `.vscode/`.

