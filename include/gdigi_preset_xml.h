#ifndef GDIGI_PRESET_XML_H
#define GDIGI_PRESET_XML_H
#include "preset.h"
typedef struct { uint8_t product; const char *root, *pattern; } GdigiPresetFormat;
const GdigiPresetFormat *gdigi_preset_format(uint8_t product);
/* On success read transfers ownership of *preset to the caller. Errors never
 * return a partial preset. Product may be NULL. This adapter needs libxml2. */
GdigiStatus gdigi_preset_read_xml(const char *filename, Preset **preset, uint8_t *product, GdigiError *error);
GdigiStatus gdigi_preset_write_xml(const Preset *preset, uint8_t product, const char *filename, GdigiError *error);
#endif
