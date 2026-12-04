#ifndef GDIGI_PRESET_H
#define GDIGI_PRESET_H
#include "gdigi_types.h"
typedef struct GdigiPreset Preset;
Preset *gdigi_preset_new(void);
Preset *gdigi_preset_copy(const Preset *preset);
void gdigi_preset_free(Preset *preset);
const char *gdigi_preset_name(const Preset *preset);
GdigiStatus gdigi_preset_set_name(Preset *preset, const char *name);
size_t gdigi_preset_parameter_count(const Preset *preset);
/* Returned views belong to the preset and expire on its next mutation. */
const SettingParam *gdigi_preset_parameter(const Preset *preset, size_t index);
const SettingParam *gdigi_preset_find(const Preset *preset, uint16_t id, uint8_t position);
GdigiStatus gdigi_preset_set(Preset *preset, SettingParam parameter);
size_t gdigi_preset_genetx_count(const Preset *preset);
const SettingGenetx *gdigi_preset_genetx(const Preset *preset, size_t index);
GdigiStatus gdigi_preset_add_genetx(Preset *preset, const SettingGenetx *model);
#endif
