/*
 * MIDI backend dispatch for gdigi.
 * This file just includes the platform backend.
 */

#ifdef __APPLE__
#include "midi_coremidi.c"
#else
#include "midi_alsa.c"
#endif
