#ifndef GDIGI_PROTOCOL_H
#define GDIGI_PROTOCOL_H
#include "gdigi_ids.h"
#include "gdigi_types.h"
#define GDIGI_MAX_FRAME_SIZE (1024u * 1024u)
typedef struct {
    uint8_t device, family, product;
    MessageID procedure;
    GdigiBytes payload;
} GdigiMessage;
/* Outputs are owned by the caller. Inputs may contain embedded zero bytes. */
GdigiStatus gdigi_message_encode(const GdigiMessage *message, GdigiBytes *frame);
GdigiStatus gdigi_message_decode(const uint8_t *frame, size_t length, GdigiMessage *message);
void gdigi_message_clear(GdigiMessage *message);
GdigiStatus gdigi_parameter_decode(const uint8_t *data, size_t length, SettingParam *parameter, size_t *consumed);
#endif
