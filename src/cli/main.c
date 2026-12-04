#include "gdigi.h"
#include "gdigi_preset_xml.h"
#if GDIGI_WITH_MIDI
#include "midi.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

static void usage(FILE *stream)
{
    fputs("Usage:\n"
          "  gdigi-cli list\n"
          "  gdigi-cli show PRESET\n"
          "  gdigi-cli edit INPUT OUTPUT POSITION ID VALUE\n"
#if GDIGI_WITH_MIDI
          "  gdigi-cli devices\n"
#endif
          "Numbers accept decimal or 0x-prefixed hexadecimal.\n", stream);
}
static bool parse_number(const char *text, uint32_t maximum, uint32_t *result)
{
    char *end;
    unsigned long long value;
    errno = 0;
    value = strtoull(text, &end, 0);
    if (!*text || *text == '-' || *end || errno || value > maximum) return false;
    *result = (uint32_t)value;
    return true;
}
int main(int argc, char **argv)
{
    size_t i;
    Preset *preset = NULL;
    uint8_t product;
    GdigiError error = {0};
    GdigiStatus status;
    if (argc == 1 || (argc == 2 && !strcmp(argv[1], "list"))) {
        for (i = 0; i < gdigi_n_supported_devices(); ++i) {
            const Device *device = gdigi_supported_device(i);
            printf("%s (family=%u product=%u)\n", device->name, device->family_id, device->product_id);
        }
        return EXIT_SUCCESS;
    }
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        usage(stdout); return EXIT_SUCCESS;
    }
#if GDIGI_WITH_MIDI
    if (argc == 2 && !strcmp(argv[1], "devices")) {
        GdigiMidiDevices devices = {0};
        status = gdigi_midi_enumerate(&devices);
        if (status != GDIGI_OK) { fprintf(stderr, "%s\n", gdigi_status_string(status)); return EXIT_FAILURE; }
        for (i = 0; i < devices.count; ++i) puts(devices.ports[i]);
        gdigi_midi_devices_clear(&devices);
        return EXIT_SUCCESS;
    }
#endif
    if (!((argc == 3 && !strcmp(argv[1], "show")) || (argc == 7 && !strcmp(argv[1], "edit")))) {
        usage(stderr); return EXIT_FAILURE;
    }
    status = gdigi_preset_read_xml(argv[2], &preset, &product, &error);
    if (status != GDIGI_OK) { fprintf(stderr, "%s\n", error.message); return EXIT_FAILURE; }
    if (argc == 3) {
        printf("%s (product=%u)\n", gdigi_preset_name(preset), product);
        for (i = 0; i < gdigi_preset_parameter_count(preset); ++i) {
            const SettingParam *parameter = gdigi_preset_parameter(preset, i);
            printf("%u:%u = %u\n", parameter->position, parameter->id, parameter->value);
        }
        printf("GeNetX models: %zu\n", gdigi_preset_genetx_count(preset));
    } else {
        uint32_t position, id, value;
        const Device *profile = NULL;
        GdigiSession *session;
        if (!parse_number(argv[4], UINT8_MAX, &position) || !parse_number(argv[5], UINT16_MAX, &id) ||
            !parse_number(argv[6], UINT32_MAX, &value)) {
            fputs("Invalid parameter position, ID, or value\n", stderr);
            gdigi_preset_free(preset); return EXIT_FAILURE;
        }
        for (i = 0; i < gdigi_n_supported_devices(); ++i)
            if (gdigi_supported_device(i)->product_id == product) profile = gdigi_supported_device(i);
        session = gdigi_session_new(profile);
        if (!session) { gdigi_preset_free(preset); return EXIT_FAILURE; }
        status = gdigi_session_apply_preset(session, preset);
        if (status == GDIGI_OK) status = gdigi_session_set_parameter(session, (SettingParam){(uint16_t)id, (uint8_t)position, value});
        if (status == GDIGI_OK) status = gdigi_preset_write_xml(gdigi_session_current(session), product, argv[3], &error);
        gdigi_session_free(session);
        if (status != GDIGI_OK) {
            fprintf(stderr, "%s\n", error.message[0] ? error.message : gdigi_status_string(status));
            gdigi_preset_free(preset); return EXIT_FAILURE;
        }
    }
    gdigi_preset_free(preset);
    return EXIT_SUCCESS;
}
