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

gdigi uses the following libraries: GTK+ 3, GLib, expat, libxml-2, and ALSA on Linux or CoreMIDI on macOS.

Following commands can be used in order to build latest (development) version on Debian/Ubuntu system:

``` sh
sudo apt-get install build-essential libasound2-dev libgtk-3-dev libglib2.0-dev libexpat1-dev libxml2-dev
wget https://github.com/desowin/gdigi/archive/master.tar.gz -O gdigi-master.tar.gz
tar xvzpf gdigi-master.tar.gz
cd gdigi-master
make
./gdigi
```

On macOS, install dependencies with Homebrew and build with `pkgconf`:

``` sh
brew install pkgconf gtk+3 glib libxml2 expat
git clone https://github.com/desowin/gdigi.git
cd gdigi
make PKG_CONFIG=pkgconf
./gdigi
```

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

Optional strict warnings: `make STRICT=1` or `cmake -S . -B build-cmake -DGIGI_STRICT=ON`.
Format code with `make format`. VS Code settings are provided in `.vscode/`.

