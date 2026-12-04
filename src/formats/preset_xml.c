#include "gdigi_preset_xml.h"
#include "gdigi_xml.h"
#include "gdigi_ids.h"
#include <libxml/parser.h>
#include <libxml/xmlwriter.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

static const GdigiPresetFormat formats[] = {
    {RP150, "RP150Preset", "*.rp150p"}, {RP155, "RP155Preset", "*.rp155p"},
    {RP250, "RP250Preset", "*.rp250p"}, {RP255, "RP255Preset", "*.rp255p"},
    {RP355, "RP355Preset", "*.rp355p"}, {RP500, "RP500Preset", "*.rp500p"},
    {RP1000, "RP1000Preset", "*.rp1000p"}, {GNX4, "GNX4Preset", "*.g4p"},
    {GNX3000, "GNX3kPreset", "*.g3kp"}
};
const GdigiPresetFormat *gdigi_preset_format(uint8_t product)
{
    size_t i;
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i)
        if (formats[i].product == product) return &formats[i];
    return NULL;
}
static GdigiStatus fail(GdigiError *error, GdigiStatus status, const char *message)
{
    if (error) {
        error->code = status;
        snprintf(error->message, sizeof(error->message), "%s", message ? message : gdigi_status_string(status));
    }
    return status;
}
static bool named(const xmlNode *node, const char *name)
{
    return node->type == XML_ELEMENT_NODE && xmlStrEqual(node->name, BAD_CAST name);
}
static xmlNode *child(xmlNode *parent, const char *name)
{
    xmlNode *node;
    for (node = parent->children; node; node = node->next) if (named(node, name)) return node;
    return NULL;
}
static bool number(xmlNode *parent, const char *name, uint32_t maximum, uint32_t *value)
{
    xmlNode *node = child(parent, name);
    xmlChar *text;
    char *end, *start;
    unsigned long long parsed;
    bool valid;
    if (!node) return false;
    text = xmlNodeGetContent(node);
    if (!text) return false;
    start = (char *)text;
    while (isspace((unsigned char)*start)) ++start;
    errno = 0;
    parsed = strtoull(start, &end, 10);
    valid = end != start && *start != '-' && errno == 0 && parsed <= maximum;
    while (isspace((unsigned char)*end)) ++end;
    valid = valid && !*end;
    if (valid) *value = (uint32_t)parsed;
    xmlFree(text);
    return valid;
}
static int base64_digit(unsigned char byte)
{
    if (byte >= 'A' && byte <= 'Z') return byte - 'A';
    if (byte >= 'a' && byte <= 'z') return byte - 'a' + 26;
    if (byte >= '0' && byte <= '9') return byte - '0' + 52;
    return byte == '+' ? 62 : byte == '/' ? 63 : -1;
}
static GdigiStatus decode_base64(const char *text, GdigiBytes *bytes)
{
    size_t length = strlen(text), i, output = 0, count = 0;
    unsigned char quartet[4];
    bool ended = false;
    bytes->data = malloc(length / 4 * 3 + 3);
    bytes->length = 0;
    if (!bytes->data) return GDIGI_NOMEM;
    for (i = 0; i < length; ++i) {
        unsigned char byte = (unsigned char)text[i];
        int digit;
        if (isspace(byte)) continue;
        if (ended) goto invalid;
        digit = byte == '=' ? 64 : base64_digit(byte);
        if (digit < 0) goto invalid;
        quartet[count++] = (unsigned char)digit;
        if (count == 4) {
            if (quartet[0] == 64 || quartet[1] == 64 || (quartet[2] == 64 && quartet[3] != 64)) goto invalid;
            bytes->data[output++] = (quartet[0] << 2) | (quartet[1] >> 4);
            if (quartet[2] != 64) bytes->data[output++] = (quartet[1] << 4) | (quartet[2] >> 2);
            if (quartet[3] != 64) bytes->data[output++] = (quartet[2] << 6) | quartet[3];
            ended = quartet[3] == 64;
            count = 0;
        }
    }
    if (count) goto invalid;
    bytes->length = output;
    return GDIGI_OK;
invalid:
    gdigi_bytes_clear(bytes);
    return GDIGI_INVALID;
}
static char *encode_base64(const uint8_t *data, size_t length)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i, output = 0;
    char *text;
    if (length > (SIZE_MAX - 4) / 4 * 3) return NULL;
    text = malloc(((length + 2) / 3) * 4 + 1);
    if (!text) return NULL;
    for (i = 0; i < length; i += 3) {
        unsigned int value = (unsigned int)data[i] << 16;
        if (i + 1 < length) value |= (unsigned int)data[i+1] << 8;
        if (i + 2 < length) value |= data[i+2];
        text[output++] = alphabet[(value >> 18) & 63]; text[output++] = alphabet[(value >> 12) & 63];
        text[output++] = i + 1 < length ? alphabet[(value >> 6) & 63] : '=';
        text[output++] = i + 2 < length ? alphabet[value & 63] : '=';
    }
    text[output] = 0;
    return text;
}
static GdigiStatus read_genetx(Preset *preset, xmlNode *node)
{
    SettingGenetx model = {GENETX_VERSION_1, GENETX_TYPE_NOT_SET, -1, NULL, NULL, 0};
    GdigiBytes bytes = {0};
    xmlChar *name = NULL, *data = NULL, *type = NULL, *version = NULL, *channel = NULL;
    xmlNode *field;
    GdigiStatus status = GDIGI_INVALID;
    field = child(node, "Version"); if (field) version = xmlNodeGetContent(field);
    field = child(node, "Type"); if (field) type = xmlNodeGetContent(field);
    field = child(node, "Channel"); if (field) channel = xmlNodeGetContent(field);
    field = child(node, "Name"); if (field) name = xmlNodeGetContent(field);
    field = child(node, "Data"); if (field) data = xmlNodeGetContent(field);
    if (!type || !channel || !name || !data) goto done;
    if (version) {
        if (xmlStrEqual(version, BAD_CAST "Version2")) model.version = GENETX_VERSION_2;
        else if (!xmlStrEqual(version, BAD_CAST "Version1")) goto done;
    }
    if (xmlStrEqual(type, BAD_CAST "Amp")) model.type = GENETX_TYPE_AMP;
    else if (xmlStrEqual(type, BAD_CAST "Cabinet")) model.type = GENETX_TYPE_CABINET;
    else goto done;
    if (xmlStrEqual(channel, BAD_CAST "Channel1")) model.channel = GENETX_CHANNEL1;
    else if (xmlStrEqual(channel, BAD_CAST "Channel2")) model.channel = GENETX_CHANNEL2;
    else goto done;
    status = decode_base64((const char *)data, &bytes);
    if (status != GDIGI_OK) goto done;
    model.name = (const char *)name; model.data = bytes.data; model.length = bytes.length;
    status = gdigi_preset_add_genetx(preset, &model);
done:
    xmlFree(name); xmlFree(data); xmlFree(type); xmlFree(version); xmlFree(channel);
    gdigi_bytes_clear(&bytes);
    return status;
}
GdigiStatus gdigi_preset_read_xml(const char *filename, Preset **preset, uint8_t *product, GdigiError *error)
{
    xmlDoc *document;
    xmlNode *root, *node, *section;
    xmlChar *name;
    Preset *result;
    size_t i;
    uint8_t found = 0;
    GdigiStatus status = GDIGI_OK;
    if (!filename || !preset) return fail(error, GDIGI_INVALID, NULL);
    *preset = NULL;
    document = xmlReadFile(filename, NULL, XML_PARSE_NONET | XML_PARSE_NOBLANKS | XML_PARSE_NOERROR | XML_PARSE_NOWARNING);
    if (!document) return fail(error, GDIGI_INVALID, "Unable to read preset XML");
    root = xmlDocGetRootElement(document);
    if (!root || document->intSubset || document->extSubset) { xmlFreeDoc(document); return fail(error, GDIGI_INVALID, "Invalid preset XML"); }
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i)
        if (xmlStrEqual(root->name, BAD_CAST formats[i].root)) found = formats[i].product;
    if (!found) { xmlFreeDoc(document); return fail(error, GDIGI_UNSUPPORTED, "Unknown preset product"); }
    result = gdigi_preset_new();
    if (!result) { xmlFreeDoc(document); return fail(error, GDIGI_NOMEM, NULL); }
    node = child(root, "Name"); name = node ? xmlNodeGetContent(node) : NULL;
    status = gdigi_preset_set_name(result, name ? (const char *)name : "");
    xmlFree(name);
    section = child(root, "Params");
    for (node = section ? section->children : NULL; status == GDIGI_OK && node; node = node->next) {
        uint32_t id, position, value;
        if (!named(node, "Param")) continue;
        if (!number(node, "ID", UINT16_MAX, &id) || !number(node, "Position", UINT8_MAX, &position) ||
            !number(node, "Value", UINT32_MAX, &value)) { status = GDIGI_INVALID; break; }
        status = gdigi_preset_set(result, (SettingParam){(uint16_t)id, (uint8_t)position, value});
    }
    section = child(root, "Genetx");
    for (node = section ? section->children : NULL; status == GDIGI_OK && node; node = node->next)
        if (named(node, "GenetxModel")) status = read_genetx(result, node);
    xmlFreeDoc(document);
    if (status != GDIGI_OK) { gdigi_preset_free(result); return fail(error, status, "Invalid preset data"); }
    *preset = result;
    if (product) *product = found;
    return fail(error, GDIGI_OK, "");
}
static void format_value(const XmlSettings *xml, uint32_t value, char *text, size_t capacity)
{
    const EffectValues *values = xml->values;
    const char *label, *suffix;
    double display;
    while ((values->type & VALUE_TYPE_EXTRA) && values->extra && value_is_extra(values, (int)value)) values = values->extra;
    text[0] = 0;
    if (values->type & VALUE_TYPE_NONE) return;
    if (values->type & VALUE_TYPE_LABEL) {
        label = map_xml_value(xml, values, (int)value);
        snprintf(text, capacity, "%s", label ? label : "");
        return;
    }
    suffix = values->type & VALUE_TYPE_SUFFIX ? values->suffix : "";
    display = (double)value + (values->type & VALUE_TYPE_OFFSET ? values->offset : 0);
    if (values->type & VALUE_TYPE_STEP) display *= values->step;
    snprintf(text, capacity, values->type & VALUE_TYPE_DECIMAL ? "%.2f%s" : "%.0f%s", display, suffix);
}
GdigiStatus gdigi_preset_write_xml(const Preset *preset, uint8_t product, const char *filename, GdigiError *error)
{
    const GdigiPresetFormat *format = gdigi_preset_format(product);
    xmlTextWriter *writer;
    GdigiStatus status = GDIGI_IO;
    size_t i;
    if (!preset || !format || !filename) return fail(error, GDIGI_INVALID, NULL);
    writer = xmlNewTextWriterFilename(filename, 0);
    if (!writer) return fail(error, GDIGI_IO, "Unable to create preset file");
#define WRITE(call) do { if ((call) < 0) goto done; } while (0)
    WRITE(xmlTextWriterStartDocument(writer, NULL, "utf-8", NULL));
    WRITE(xmlTextWriterSetIndent(writer, 1));
    WRITE(xmlTextWriterSetIndentString(writer, BAD_CAST "  "));
    WRITE(xmlTextWriterStartElement(writer, BAD_CAST format->root));
    WRITE(xmlTextWriterWriteAttribute(writer, BAD_CAST "SchemaVersion", BAD_CAST "1.2"));
    WRITE(xmlTextWriterWriteAttribute(writer, BAD_CAST "xmlns", BAD_CAST "http://www.digitech.com/xml/preset"));
    WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Name", BAD_CAST gdigi_preset_name(preset)));
    WRITE(xmlTextWriterStartElement(writer, BAD_CAST "Params"));
    for (i = 0; i < gdigi_preset_parameter_count(preset); ++i) {
        const SettingParam *parameter = gdigi_preset_parameter(preset, i);
        const XmlSettings *xml = get_xml_settings(parameter->id, parameter->position);
        WRITE(xmlTextWriterStartElement(writer, BAD_CAST "Param"));
        WRITE(xmlTextWriterWriteFormatElement(writer, BAD_CAST "ID", "%u", parameter->id));
        WRITE(xmlTextWriterWriteFormatElement(writer, BAD_CAST "Position", "%u", parameter->position));
        WRITE(xmlTextWriterWriteFormatElement(writer, BAD_CAST "Value", "%u", parameter->value));
        if (xml) {
            char text[256]; format_value(xml, parameter->value, text, sizeof(text));
            WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Name", BAD_CAST xml->label));
            WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Text", BAD_CAST text));
        }
        WRITE(xmlTextWriterEndElement(writer));
    }
    WRITE(xmlTextWriterEndElement(writer));
    if (gdigi_preset_genetx_count(preset)) {
        WRITE(xmlTextWriterStartElement(writer, BAD_CAST "Genetx"));
        for (i = 0; i < gdigi_preset_genetx_count(preset); ++i) {
            const SettingGenetx *model = gdigi_preset_genetx(preset, i);
            char *encoded;
            if ((model->version != GENETX_VERSION_1 && model->version != GENETX_VERSION_2) ||
                (model->type != GENETX_TYPE_AMP && model->type != GENETX_TYPE_CABINET) ||
                (model->channel != GENETX_CHANNEL1 && model->channel != GENETX_CHANNEL2)) { status = GDIGI_INVALID; goto done; }
            WRITE(xmlTextWriterStartElement(writer, BAD_CAST "GenetxModel"));
            WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Version", BAD_CAST (model->version == GENETX_VERSION_1 ? "Version1" : "Version2")));
            WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Type", BAD_CAST (model->type == GENETX_TYPE_AMP ? "Amp" : "Cabinet")));
            WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Channel", BAD_CAST (model->channel == GENETX_CHANNEL1 ? "Channel1" : "Channel2")));
            WRITE(xmlTextWriterWriteElement(writer, BAD_CAST "Name", BAD_CAST model->name));
            encoded = encode_base64(model->data, model->length);
            if (!encoded) { status = GDIGI_NOMEM; goto done; }
            { int result = xmlTextWriterWriteElement(writer, BAD_CAST "Data", BAD_CAST encoded);
              free(encoded); if (result < 0) goto done; }
            WRITE(xmlTextWriterEndElement(writer));
        }
        WRITE(xmlTextWriterEndElement(writer));
    }
    WRITE(xmlTextWriterEndDocument(writer));
    WRITE(xmlTextWriterFlush(writer));
    status = GDIGI_OK;
done:
    xmlFreeTextWriter(writer);
#undef WRITE
    return fail(error, status, status == GDIGI_OK ? "" : NULL);
}
