#include "internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
const char *gdigi_status_string(GdigiStatus status)
{
    static const char *const names[] = {
        "Success", "Invalid argument", "Out of memory", "Input/output error",
        "Invalid device message", "Device request timed out", "Device is busy",
        "Device disconnected", "Unsupported device or format"
    };
    return (unsigned int)status < sizeof(names) / sizeof(names[0]) ? names[status] : "Unknown error";
}
void gdigi_error_set(GdigiError *error, GdigiStatus code, const char *message)
{
    if (!error) return;
    error->code = code;
    snprintf(error->message, sizeof(error->message), "%s", message ? message : gdigi_status_string(code));
}
char *gdigi_strdup(const char *text)
{
    size_t length = strlen(text ? text : "") + 1;
    char *copy = malloc(length);
    if (copy) memcpy(copy, text ? text : "", length);
    return copy;
}
void gdigi_bytes_clear(GdigiBytes *bytes)
{
    if (!bytes) return;
    free(bytes->data);
    *bytes = (GdigiBytes){0};
}
GdigiStatus buffer_append(ByteBuffer *buffer, const void *data, size_t length)
{
    size_t capacity;
    uint8_t *next;
    if (!buffer || (!data && length) || length > SIZE_MAX - buffer->length) return GDIGI_INVALID;
    if (length > buffer->capacity - buffer->length) {
        capacity = buffer->capacity ? buffer->capacity : 64;
        while (capacity < buffer->length + length) {
            if (capacity > SIZE_MAX / 2) { capacity = buffer->length + length; break; }
            capacity *= 2;
        }
        next = realloc(buffer->data, capacity);
        if (!next) return GDIGI_NOMEM;
        buffer->data = next;
        buffer->capacity = capacity;
    }
    if (length) memcpy(buffer->data + buffer->length, data, length);
    buffer->length += length;
    return GDIGI_OK;
}
GdigiStatus buffer_byte(ByteBuffer *buffer, uint8_t byte) { return buffer_append(buffer, &byte, 1); }
GdigiStatus buffer_u16(ByteBuffer *buffer, unsigned int value)
{
    uint8_t bytes[] = { (uint8_t)(value >> 8), (uint8_t)value };
    return buffer_append(buffer, bytes, sizeof(bytes));
}
GdigiStatus buffer_value(ByteBuffer *buffer, uint32_t value)
{
    uint8_t bytes[5];
    size_t count = 1, i;
    uint32_t remaining = value;
    if (value < 0x80) return buffer_byte(buffer, (uint8_t)value);
    while ((remaining >>= 8) != 0) ++count;
    /* DigiTech uses two data bytes for values 0x80..0xff. */
    if (count == 1) count = 2;
    bytes[0] = (uint8_t)(0x80 | count);
    for (i = 0; i < count; ++i) bytes[i + 1] = (uint8_t)(value >> (8 * (count - i - 1)));
    return buffer_append(buffer, bytes, count + 1);
}
GdigiStatus buffer_parameter(ByteBuffer *buffer, const SettingParam *parameter)
{
    GdigiStatus status = buffer_u16(buffer, parameter->id);
    if (status == GDIGI_OK) status = buffer_byte(buffer, parameter->position);
    if (status == GDIGI_OK) status = buffer_value(buffer, parameter->value);
    return status;
}
void buffer_clear(ByteBuffer *buffer) { free(buffer->data); memset(buffer, 0, sizeof(*buffer)); }
