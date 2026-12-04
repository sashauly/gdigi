#ifndef GDIGI_INTERNAL_H
#define GDIGI_INTERNAL_H
#include "gdigi_types.h"
typedef struct { uint8_t *data; size_t length, capacity; } ByteBuffer;
char *gdigi_strdup(const char *text);
GdigiStatus buffer_append(ByteBuffer *, const void *, size_t);
GdigiStatus buffer_byte(ByteBuffer *, uint8_t);
GdigiStatus buffer_u16(ByteBuffer *, unsigned int);
GdigiStatus buffer_value(ByteBuffer *, uint32_t);
GdigiStatus buffer_parameter(ByteBuffer *, const SettingParam *);
void buffer_clear(ByteBuffer *);
void gdigi_error_set(GdigiError *, GdigiStatus, const char *);
#endif
