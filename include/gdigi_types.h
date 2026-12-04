#ifndef GDIGI_TYPES_H
#define GDIGI_TYPES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef enum {
    GDIGI_OK, GDIGI_INVALID, GDIGI_NOMEM, GDIGI_IO, GDIGI_PROTOCOL,
    GDIGI_TIMEOUT, GDIGI_BUSY, GDIGI_DISCONNECTED, GDIGI_UNSUPPORTED
} GdigiStatus;
typedef struct { GdigiStatus code; char message[256]; } GdigiError;
typedef struct { uint16_t id; uint8_t position; } GdigiParameterKey;
typedef struct { uint16_t id; uint8_t position; uint32_t value; } SettingParam;
typedef struct { uint8_t *data; size_t length; } GdigiBytes;
/* Borrowed view; presets copy names and bytes when adding a model. */
typedef struct {
    int version, type, channel;
    const char *name;
    const uint8_t *data;
    size_t length;
} SettingGenetx;
const char *gdigi_status_string(GdigiStatus status);
void gdigi_bytes_clear(GdigiBytes *bytes);
#endif
