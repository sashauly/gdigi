#include "internal.h"
#include <stdlib.h>
#include <string.h>
GdigiStatus midi_add_port(GdigiMidiDevices *devices, const char *name)
{
    size_t length = strlen(name) + 1;
    char *copy = malloc(length), **ports;
    if (!copy) return GDIGI_NOMEM;
    memcpy(copy, name, length);
    ports = realloc(devices->ports, (devices->count + 1) * sizeof(*ports));
    if (!ports) { free(copy); return GDIGI_NOMEM; }
    devices->ports = ports;
    devices->ports[devices->count++] = copy;
    return GDIGI_OK;
}
void gdigi_midi_devices_clear(GdigiMidiDevices *devices)
{
    size_t i;
    if (!devices) return;
    for (i = 0; i < devices->count; ++i) free(devices->ports[i]);
    free(devices->ports);
    *devices = (GdigiMidiDevices){0};
}
