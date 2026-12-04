#ifndef GDIGI_MIDI_H
#define GDIGI_MIDI_H
#include "gdigi_types.h"
typedef struct GdigiMidi GdigiMidi;
typedef struct { char **ports; size_t count; } GdigiMidiDevices;
GdigiStatus gdigi_midi_enumerate(GdigiMidiDevices *devices);
void gdigi_midi_devices_clear(GdigiMidiDevices *devices);
/* Unlike the retired midi_open(), these functions return GDIGI_OK on success.
 * Each handle belongs to one host thread; OS input callbacks are synchronized
 * inside the adapter. Reads/writes never wait for data or buffer space. */
GdigiStatus gdigi_midi_open(const char *port, GdigiMidi **midi);
void gdigi_midi_close(GdigiMidi *midi);
GdigiStatus gdigi_midi_read(GdigiMidi *midi, uint8_t *bytes, size_t capacity, size_t *received);
GdigiStatus gdigi_midi_write(GdigiMidi *midi, const uint8_t *bytes, size_t length, size_t *written);
#endif
