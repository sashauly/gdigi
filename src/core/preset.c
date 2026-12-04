#include "preset.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>
struct GdigiPreset {
    char *name;
    SettingParam *parameters;
    size_t parameter_count;
    SettingGenetx *models;
    size_t model_count;
};
Preset *gdigi_preset_new(void) { return calloc(1, sizeof(Preset)); }
void gdigi_preset_free(Preset *preset)
{
    size_t i;
    if (!preset) return;
    free(preset->name);
    free(preset->parameters);
    for (i = 0; i < preset->model_count; ++i) {
        free((char *)preset->models[i].name);
        free((uint8_t *)preset->models[i].data);
    }
    free(preset->models);
    free(preset);
}
const char *gdigi_preset_name(const Preset *preset) { return preset && preset->name ? preset->name : ""; }
GdigiStatus gdigi_preset_set_name(Preset *preset, const char *name)
{
    char *copy;
    if (!preset || !name) return GDIGI_INVALID;
    copy = gdigi_strdup(name);
    if (!copy) return GDIGI_NOMEM;
    free(preset->name);
    preset->name = copy;
    return GDIGI_OK;
}
size_t gdigi_preset_parameter_count(const Preset *preset) { return preset ? preset->parameter_count : 0; }
const SettingParam *gdigi_preset_parameter(const Preset *preset, size_t index)
{
    return preset && index < preset->parameter_count ? &preset->parameters[index] : NULL;
}
const SettingParam *gdigi_preset_find(const Preset *preset, uint16_t id, uint8_t position)
{
    size_t i;
    if (!preset) return NULL;
    for (i = 0; i < preset->parameter_count; ++i)
        if (preset->parameters[i].id == id && preset->parameters[i].position == position) return &preset->parameters[i];
    return NULL;
}
GdigiStatus gdigi_preset_set(Preset *preset, SettingParam parameter)
{
    size_t i;
    SettingParam *next;
    if (!preset) return GDIGI_INVALID;
    for (i = 0; i < preset->parameter_count; ++i) {
        if (preset->parameters[i].id == parameter.id && preset->parameters[i].position == parameter.position) {
            preset->parameters[i] = parameter;
            return GDIGI_OK;
        }
    }
    if (preset->parameter_count == SIZE_MAX / sizeof(*next)) return GDIGI_NOMEM;
    next = realloc(preset->parameters, (preset->parameter_count + 1) * sizeof(*next));
    if (!next) return GDIGI_NOMEM;
    preset->parameters = next;
    preset->parameters[preset->parameter_count++] = parameter;
    return GDIGI_OK;
}
size_t gdigi_preset_genetx_count(const Preset *preset) { return preset ? preset->model_count : 0; }
const SettingGenetx *gdigi_preset_genetx(const Preset *preset, size_t index)
{
    return preset && index < preset->model_count ? &preset->models[index] : NULL;
}
GdigiStatus gdigi_preset_add_genetx(Preset *preset, const SettingGenetx *model)
{
    SettingGenetx copy, *next;
    if (!preset || !model || (!model->data && model->length)) return GDIGI_INVALID;
    copy = *model;
    copy.name = gdigi_strdup(model->name);
    copy.data = model->length ? malloc(model->length) : NULL;
    if (!copy.name || (model->length && !copy.data)) {
        free((char *)copy.name); free((uint8_t *)copy.data); return GDIGI_NOMEM;
    }
    if (model->length) memcpy((uint8_t *)copy.data, model->data, model->length);
    next = realloc(preset->models, (preset->model_count + 1) * sizeof(*next));
    if (!next) { free((char *)copy.name); free((uint8_t *)copy.data); return GDIGI_NOMEM; }
    preset->models = next;
    preset->models[preset->model_count++] = copy;
    return GDIGI_OK;
}
Preset *gdigi_preset_copy(const Preset *preset)
{
    size_t i;
    Preset *copy;
    if (!preset) return NULL;
    copy = gdigi_preset_new();
    if (!copy) return NULL;
    if (gdigi_preset_set_name(copy, gdigi_preset_name(preset)) != GDIGI_OK) goto fail;
    for (i = 0; i < preset->parameter_count; ++i)
        if (gdigi_preset_set(copy, preset->parameters[i]) != GDIGI_OK) goto fail;
    for (i = 0; i < preset->model_count; ++i)
        if (gdigi_preset_add_genetx(copy, &preset->models[i]) != GDIGI_OK) goto fail;
    return copy;
fail:
    gdigi_preset_free(copy);
    return NULL;
}
