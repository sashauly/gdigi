#include "gdigi_protocol.h"
#include "internal.h"
#include <string.h>
GdigiStatus gdigi_message_encode(const GdigiMessage *message, GdigiBytes *frame)
{
    ByteBuffer result = {0};
    uint8_t header[8] = {0xf0, 0, 0, 0x10, 0, 0, 0, 0}, checksum = 0;
    size_t i, j;
    GdigiStatus status;
    if (!message || !frame || (message->payload.length && !message->payload.data) ||
        message->payload.length > (GDIGI_MAX_FRAME_SIZE - 10) / 8 * 7 ||
        message->device > 0x7f || message->family > 0x7f || message->product > 0x7f ||
        (unsigned int)message->procedure > 0x7f) return GDIGI_INVALID;
    *frame = (GdigiBytes){0};
    header[4] = message->device; header[5] = message->family;
    header[6] = message->product; header[7] = (uint8_t)message->procedure;
    status = buffer_append(&result, header, sizeof(header));
    for (i = 0; status == GDIGI_OK && i < message->payload.length; i += 7) {
        uint8_t packed[8] = {0};
        size_t count = message->payload.length - i;
        if (count > 7) count = 7;
        for (j = 0; j < count; ++j) {
            packed[0] |= (message->payload.data[i + j] & 0x80) >> (j + 1);
            packed[j + 1] = message->payload.data[i + j] & 0x7f;
        }
        status = buffer_append(&result, packed, count + 1);
    }
    for (i = 1; i < result.length; ++i) checksum ^= result.data[i];
    if (status == GDIGI_OK) status = buffer_byte(&result, checksum);
    if (status == GDIGI_OK) status = buffer_byte(&result, 0xf7);
    if (status != GDIGI_OK) { buffer_clear(&result); return status; }
    *frame = (GdigiBytes){result.data, result.length};
    return GDIGI_OK;
}
GdigiStatus gdigi_message_decode(const uint8_t *frame, size_t length, GdigiMessage *message)
{
    ByteBuffer payload = {0};
    uint8_t checksum = 0;
    size_t i, j;
    GdigiStatus status;
    if (!frame || !message) return GDIGI_INVALID;
    memset(message, 0, sizeof(*message));
    if (length < 10 || length > GDIGI_MAX_FRAME_SIZE || frame[0] != 0xf0 ||
        frame[length - 1] != 0xf7 || frame[1] || frame[2] || frame[3] != 0x10) return GDIGI_PROTOCOL;
    for (i = 1; i < length - 1; ++i) {
        if (frame[i] & 0x80) return GDIGI_PROTOCOL;
        checksum ^= frame[i];
    }
    if (checksum) return GDIGI_PROTOCOL;
    for (i = 8; i < length - 2;) {
        uint8_t high = frame[i++];
        size_t count = length - 2 - i;
        if (count > 7) count = 7;
        if (!count || (high & ((1u << (7 - count)) - 1u))) { buffer_clear(&payload); return GDIGI_PROTOCOL; }
        for (j = 0; j < count; ++j) {
            uint8_t byte = frame[i++] | ((high << (j + 1)) & 0x80);
            status = buffer_byte(&payload, byte);
            if (status != GDIGI_OK) { buffer_clear(&payload); return status; }
        }
    }
    message->device = frame[4]; message->family = frame[5]; message->product = frame[6];
    message->procedure = (MessageID)frame[7];
    message->payload = (GdigiBytes){payload.data, payload.length};
    return GDIGI_OK;
}
void gdigi_message_clear(GdigiMessage *message)
{
    if (!message) return;
    gdigi_bytes_clear(&message->payload);
    memset(message, 0, sizeof(*message));
}
GdigiStatus gdigi_parameter_decode(const uint8_t *data, size_t length, SettingParam *parameter, size_t *consumed)
{
    uint32_t value;
    size_t count = 0, i;
    if (!data || !parameter || !consumed) return GDIGI_INVALID;
    *consumed = 0;
    if (length < 4) return GDIGI_PROTOCOL;
    value = data[3];
    if (value & 0x80) {
        count = value & 0x7f;
        if (!count || count > 4 || length - 4 < count) return GDIGI_PROTOCOL;
        value = 0;
        for (i = 0; i < count; ++i) value = (value << 8) | data[4 + i];
    }
    *parameter = (SettingParam){(uint16_t)((data[0] << 8) | data[1]), data[2], value};
    *consumed = 4 + count;
    return GDIGI_OK;
}
