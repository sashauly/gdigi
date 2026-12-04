#include "internal.h"
#include <alsa/asoundlib.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct GdigiMidi { snd_rawmidi_t *input, *output; };
GdigiStatus gdigi_midi_enumerate(GdigiMidiDevices *devices)
{
    int card = -1, result;
    if (!devices) return GDIGI_INVALID;
    *devices = (GdigiMidiDevices){0};
    while ((result = snd_card_next(&card)) == 0 && card >= 0) {
        char *name = NULL;
        if (snd_card_get_longname(card, &name) == 0 && name && strstr(name, "DigiTech")) {
            char port[64];
            GdigiStatus status;
            snprintf(port, sizeof(port), "hw:%d,0,0", card);
            status = midi_add_port(devices, port);
            free(name);
            if (status != GDIGI_OK) { gdigi_midi_devices_clear(devices); return status; }
        } else free(name);
    }
    if (result < 0) { gdigi_midi_devices_clear(devices); return GDIGI_IO; }
    return GDIGI_OK;
}
GdigiStatus gdigi_midi_open(const char *port, GdigiMidi **midi)
{
    GdigiMidi *result;
    if (!port || !midi) return GDIGI_INVALID;
    *midi = NULL;
    result = calloc(1, sizeof(*result));
    if (!result) return GDIGI_NOMEM;
    if (snd_rawmidi_open(&result->input, &result->output, port, SND_RAWMIDI_NONBLOCK) < 0) {
        gdigi_midi_close(result); return GDIGI_IO;
    }
    snd_rawmidi_read(result->input, NULL, 0);
    *midi = result;
    return GDIGI_OK;
}
void gdigi_midi_close(GdigiMidi *midi)
{
    if (!midi) return;
    if (midi->input) snd_rawmidi_close(midi->input);
    if (midi->output) { snd_rawmidi_drop(midi->output); snd_rawmidi_close(midi->output); }
    free(midi);
}
GdigiStatus gdigi_midi_read(GdigiMidi *midi, uint8_t *bytes, size_t capacity, size_t *received)
{
    ssize_t result;
    if (!midi || !bytes || !received || !capacity) return GDIGI_INVALID;
    *received = 0;
    result = snd_rawmidi_read(midi->input, bytes, capacity);
    if (result == -EAGAIN || result == -EINTR) return GDIGI_OK;
    if (result < 0) return GDIGI_IO;
    *received = (size_t)result;
    return GDIGI_OK;
}
GdigiStatus gdigi_midi_write(GdigiMidi *midi, const uint8_t *bytes, size_t length, size_t *written)
{
    ssize_t result;
    if (!midi || (!bytes && length) || !written) return GDIGI_INVALID;
    *written = 0;
    if (!length) return GDIGI_OK;
    if (length > 256) length = 256;
    result = snd_rawmidi_write(midi->output, bytes, length);
    if (result == -EAGAIN || result == -EINTR) return GDIGI_OK;
    if (result < 0) return GDIGI_IO;
    *written = (size_t)result;
    return GDIGI_OK;
}
