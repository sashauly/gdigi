#include "gdigi.h"
#include "gdigi_protocol.h"
#include "internal.h"
#include <stdlib.h>
#include <string.h>

#define REQUEST_TIMEOUT_MS 5000u
#define TRANSFER_TIMEOUT_MS 15000u
#define MAX_QUEUED_REQUESTS 256u

typedef enum { OP_IDENTIFY, OP_NAMES, OP_PRESET, OP_ASSIGNMENTS, OP_GLOBALS,
               OP_SET, OP_SELECT, OP_STORE, OP_APPLY } OperationKind;
typedef struct Operation {
    OperationKind kind;
    uint8_t bank, index;
    SettingParam parameter;
    Preset *preset;
    char *name;
    struct Operation *next;
} Operation;
typedef struct EventNode { GdigiEvent event; struct EventNode *next; } EventNode;
typedef struct { char **items; size_t count; } PresetNames;
struct GdigiSession {
    const Device *profile;
    bool connected, connecting;
    uint8_t device, family, product;
    uint64_t now, deadline;
    Preset *current, *confirmed, *globals, *receiving;
    size_t remaining;
    bool received_parameters;
    GdigiParameterKey *assignments;
    size_t assignment_count;
    PresetNames names[7];
    ByteBuffer input;
    Operation *head, *tail, *active;
    size_t queued;
    EventNode *events, *events_tail;
};

static GdigiStatus start_next(GdigiSession *session);
static GdigiStatus complete(GdigiSession *session);
static GdigiStatus queue_operation(GdigiSession *session, Operation *operation);

static void operation_free(Operation *operation)
{
    if (!operation) return;
    gdigi_preset_free(operation->preset);
    free(operation->name);
    free(operation);
}
static void names_clear(PresetNames *names)
{
    size_t i;
    for (i = 0; i < names->count; ++i) free(names->items[i]);
    free(names->items);
    memset(names, 0, sizeof(*names));
}
static GdigiStatus emit(GdigiSession *session, GdigiEvent event)
{
    EventNode *node = calloc(1, sizeof(*node));
    if (!node) { gdigi_event_clear(&event); return GDIGI_NOMEM; }
    node->event = event;
    if (session->events_tail) session->events_tail->next = node;
    else session->events = node;
    session->events_tail = node;
    return GDIGI_OK;
}
static GdigiStatus send_message(GdigiSession *session, MessageID procedure, const void *data, size_t length)
{
    GdigiEvent event = {0};
    GdigiMessage message = {session->device, session->family, session->product,
                            procedure, {(uint8_t *)data, length}};
    GdigiStatus status = gdigi_message_encode(&message, &event.bytes);
    if (status != GDIGI_OK) return status;
    event.type = GDIGI_EVENT_SEND;
    return emit(session, event);
}
static GdigiStatus send_parameter(GdigiSession *session, SettingParam parameter)
{
    ByteBuffer data = {0};
    GdigiStatus status = buffer_parameter(&data, &parameter);
    if (status == GDIGI_OK) status = send_message(session, RECEIVE_PARAMETER_VALUE, data.data, data.length);
    buffer_clear(&data);
    return status;
}
static void cancel_operations(GdigiSession *session)
{
    Operation *next;
    operation_free(session->active);
    session->active = NULL;
    while (session->head) {
        next = session->head->next;
        operation_free(session->head);
        session->head = next;
    }
    session->tail = NULL;
    session->queued = 0;
    session->deadline = 0;
    gdigi_preset_free(session->receiving);
    session->receiving = NULL;
    session->remaining = 0;
    session->received_parameters = false;
}
GdigiSession *gdigi_session_new(const Device *offline_profile)
{
    GdigiSession *session = calloc(1, sizeof(*session));
    if (!session) return NULL;
    session->profile = offline_profile ? offline_profile : gdigi_supported_device(0);
    session->current = gdigi_preset_new();
    session->confirmed = gdigi_preset_new();
    session->globals = gdigi_preset_new();
    if (!session->current || !session->confirmed || !session->globals) {
        gdigi_session_free(session); return NULL;
    }
    session->device = session->family = session->product = 0x7f;
    return session;
}
void gdigi_session_free(GdigiSession *session)
{
    size_t i;
    GdigiEvent event;
    if (!session) return;
    cancel_operations(session);
    while (gdigi_session_next_event(session, &event)) gdigi_event_clear(&event);
    for (i = 0; i < 7; ++i) names_clear(&session->names[i]);
    free(session->assignments);
    gdigi_preset_free(session->current);
    gdigi_preset_free(session->confirmed);
    gdigi_preset_free(session->globals);
    buffer_clear(&session->input);
    free(session);
}
bool gdigi_session_next_event(GdigiSession *session, GdigiEvent *event)
{
    EventNode *node;
    if (!session || !event || !session->events) return false;
    node = session->events;
    *event = node->event;
    session->events = node->next;
    if (!session->events) session->events_tail = NULL;
    free(node);
    return true;
}
void gdigi_event_clear(GdigiEvent *event)
{
    if (!event) return;
    gdigi_bytes_clear(&event->bytes);
    memset(event, 0, sizeof(*event));
}
void gdigi_session_disconnect(GdigiSession *session, GdigiStatus reason)
{
    GdigiEvent event = {0};
    size_t i;
    bool was_connected;
    if (!session) return;
    was_connected = session->connected;
    session->connected = session->connecting = false;
    cancel_operations(session);
    session->input.length = 0;
    /* No queued frames or stale notifications may survive a connection. */
    while (gdigi_session_next_event(session, &event)) gdigi_event_clear(&event);
    for (i = 0; i < 7; ++i) names_clear(&session->names[i]);
    free(session->assignments); session->assignments = NULL; session->assignment_count = 0;
    if (was_connected && reason == GDIGI_OK)
        send_parameter(session, (SettingParam){GUI_MODE_ON_OFF, GLOBAL_POSITION, 0});
    event.type = GDIGI_EVENT_DISCONNECTED;
    event.status = reason;
    emit(session, event);
}
GdigiStatus gdigi_session_connect(GdigiSession *session, uint64_t now_ms)
{
    Operation *operation;
    if (!session) return GDIGI_INVALID;
    if (session->connected || session->connecting) return GDIGI_BUSY;
    operation = calloc(1, sizeof(*operation));
    if (!operation) return GDIGI_NOMEM;
    operation->kind = OP_IDENTIFY;
    session->device = session->family = session->product = 0x7f;
    session->now = now_ms;
    session->connecting = true;
    return queue_operation(session, operation);
}
void gdigi_session_tick(GdigiSession *session, uint64_t now_ms)
{
    if (!session) return;
    session->now = now_ms;
    /* Disconnect on timeout: otherwise a late reply could satisfy a new request
     * with the same procedure. The protocol has no transaction identifiers. */
    if (session->active && now_ms >= session->deadline)
        gdigi_session_disconnect(session, GDIGI_TIMEOUT);
}
bool gdigi_session_connected(const GdigiSession *session) { return session && session->connected; }
bool gdigi_session_connecting(const GdigiSession *session) { return session && session->connecting; }
bool gdigi_session_busy(const GdigiSession *session) { return session && (session->active || session->head); }
const Device *gdigi_session_device(const GdigiSession *session) { return session ? session->profile : NULL; }
GdigiStatus gdigi_session_use_profile(GdigiSession *session, const Device *profile)
{
    if (!session || !profile) return GDIGI_INVALID;
    if (session->active || session->head) return GDIGI_BUSY;
    session->profile = profile;
    return GDIGI_OK;
}
const Preset *gdigi_session_current(const GdigiSession *session) { return session ? session->current : NULL; }
const Preset *gdigi_session_confirmed(const GdigiSession *session) { return session ? session->confirmed : NULL; }
const Preset *gdigi_session_globals(const GdigiSession *session) { return session ? session->globals : NULL; }
size_t gdigi_session_name_count(const GdigiSession *session, uint8_t bank)
{
    return session && bank < 7 ? session->names[bank].count : 0;
}
const char *gdigi_session_name(const GdigiSession *session, uint8_t bank, size_t index)
{
    return index < gdigi_session_name_count(session, bank) ? session->names[bank].items[index] : NULL;
}
size_t gdigi_session_assignment_count(const GdigiSession *session) { return session ? session->assignment_count : 0; }
const GdigiParameterKey *gdigi_session_assignment(const GdigiSession *session, size_t index)
{
    return session && index < session->assignment_count ? &session->assignments[index] : NULL;
}

static GdigiStatus validate_upload(const Preset *preset)
{
    size_t i;
    if (gdigi_preset_genetx_count(preset) > 126 || gdigi_preset_parameter_count(preset) > UINT16_MAX)
        return GDIGI_INVALID;
    for (i = 0; i < gdigi_preset_genetx_count(preset); ++i) {
        const SettingGenetx *model = gdigi_preset_genetx(preset, i);
        if ((model->version != GENETX_VERSION_1 && model->version != GENETX_VERSION_2) ||
            (model->type != GENETX_TYPE_AMP && model->type != GENETX_TYPE_CABINET) ||
            (model->channel != GENETX_CHANNEL1 && model->channel != GENETX_CHANNEL2) ||
            model->length > UINT16_MAX) return GDIGI_INVALID;
    }
    return GDIGI_OK;
}

static GdigiStatus upload_preset(GdigiSession *session, const Preset *preset)
{
    ByteBuffer data = {0};
    size_t i, pass, count = gdigi_preset_genetx_count(preset);
    GdigiStatus status;
    const char *name = gdigi_preset_name(preset);
    if (count > 126 || gdigi_preset_parameter_count(preset) > UINT16_MAX) return GDIGI_INVALID;
    status = buffer_byte(&data, PRESETS_EDIT_BUFFER);
    if (status == GDIGI_OK) status = buffer_byte(&data, 0);
    if (status == GDIGI_OK) status = buffer_append(&data, name, strlen(name) + 1);
    if (status == GDIGI_OK) status = buffer_byte(&data, 0);
    if (status == GDIGI_OK) status = buffer_byte(&data, (uint8_t)(2 + 2 * count));
    if (status == GDIGI_OK) status = send_message(session, RECEIVE_PRESET_START, data.data, data.length);
    data.length = 0;
    if (status == GDIGI_OK) status = buffer_u16(&data, gdigi_preset_parameter_count(preset));
    for (i = 0; status == GDIGI_OK && i < gdigi_preset_parameter_count(preset); ++i)
        status = buffer_parameter(&data, gdigi_preset_parameter(preset, i));
    if (status == GDIGI_OK) status = send_message(session, RECEIVE_PRESET_PARAMETERS, data.data, data.length);
    /* Preserve X-Edit's original/custom channel ordering for GNX models. */
    for (pass = 0; status == GDIGI_OK && pass < 2; ++pass) {
        for (i = 0; status == GDIGI_OK && i < count; ++i) {
            const SettingGenetx *model = gdigi_preset_genetx(preset, i);
            unsigned int section, channel = model->channel;
            if ((model->version != GENETX_VERSION_1 && model->version != GENETX_VERSION_2) ||
                (model->type != GENETX_TYPE_AMP && model->type != GENETX_TYPE_CABINET) ||
                channel > GENETX_CHANNEL2 || model->length > UINT16_MAX) { status = GDIGI_INVALID; break; }
            section = model->version == GENETX_VERSION_1 ? SECTION_GENETX_AMP : SECTION_GENETX2_AMP;
            if (model->type == GENETX_TYPE_CABINET) ++section;
            if (pass) channel += 2;
            data.length = 0;
            status = buffer_byte(&data, section);
            if (status == GDIGI_OK) status = buffer_byte(&data, PRESETS_EDIT_BUFFER);
            if (status == GDIGI_OK) status = buffer_u16(&data, channel);
            if (status == GDIGI_OK) status = buffer_append(&data, model->name, strlen(model->name) + 1);
            if (status == GDIGI_OK) status = buffer_u16(&data, model->length);
            if (status == GDIGI_OK) status = buffer_append(&data, model->data, model->length);
            if (status == GDIGI_OK) status = send_message(session, RECEIVE_OBJECT, data.data, data.length);
        }
    }
    if (status == GDIGI_OK) status = send_message(session, RECEIVE_PRESET_END, NULL, 0);
    buffer_clear(&data);
    return status;
}
static GdigiStatus start_next(GdigiSession *session)
{
    Operation *operation;
    ByteBuffer data = {0};
    GdigiStatus status = GDIGI_OK;
    if (session->active || !session->head) return GDIGI_OK;
    operation = session->head;
    session->head = operation->next;
    if (!session->head) session->tail = NULL;
    --session->queued;
    operation->next = NULL;
    session->active = operation;
    session->deadline = session->now + REQUEST_TIMEOUT_MS;
    switch (operation->kind) {
    case OP_IDENTIFY: status = send_message(session, REQUEST_WHO_AM_I, "\x7f\x7f\x7f", 3); break;
    case OP_NAMES: status = send_message(session, REQUEST_PRESET_NAMES, &operation->bank, 1); break;
    case OP_ASSIGNMENTS: status = send_message(session, REQUEST_MODIFIER_LINKABLE_LIST, "\x00\x01", 2); break;
    case OP_GLOBALS: status = send_message(session, REQUEST_GLOBAL_PARAMETERS, "\x00\x01", 2); break;
    case OP_SET:
        status = send_parameter(session, operation->parameter);
        break;
    case OP_APPLY:
        status = upload_preset(session, operation->preset);
        if (status != GDIGI_OK) break;
        /* Read back instead of interpreting successful writes as confirmation. */
        operation->kind = OP_PRESET;
        status = send_message(session, REQUEST_PRESET, "\x04\x00", 2);
        session->deadline = session->now + TRANSFER_TIMEOUT_MS;
        break;
    case OP_SELECT:
    case OP_STORE:
        status = buffer_byte(&data, operation->kind == OP_STORE ? PRESETS_EDIT_BUFFER : operation->bank);
        if (status == GDIGI_OK) status = buffer_byte(&data, operation->kind == OP_STORE ? 0 : operation->index);
        if (status == GDIGI_OK) status = buffer_byte(&data, operation->kind == OP_STORE ? PRESETS_USER : PRESETS_EDIT_BUFFER);
        if (status == GDIGI_OK) status = buffer_byte(&data, operation->kind == OP_STORE ? operation->index : 0);
        if (status == GDIGI_OK) status = buffer_append(&data, operation->name ? operation->name : "", strlen(operation->name ? operation->name : "") + 1);
        if (status == GDIGI_OK) status = buffer_byte(&data, 1);
        if (status == GDIGI_OK) status = send_message(session, MOVE_PRESET, data.data, data.length);
        if (status == GDIGI_OK) status = send_message(session, REQUEST_PRESET, "\x04\x00", 2);
        operation->kind = OP_PRESET;
        session->deadline = session->now + TRANSFER_TIMEOUT_MS;
        break;
    case OP_PRESET:
        status = send_message(session, REQUEST_PRESET, "\x04\x00", 2);
        session->deadline = session->now + TRANSFER_TIMEOUT_MS;
        break;
    }
    buffer_clear(&data);
    if (status != GDIGI_OK) gdigi_session_disconnect(session, status);
    else if (operation->kind == OP_SET) return complete(session);
    return status;
}
static GdigiStatus queue_operation(GdigiSession *session, Operation *operation)
{
    if (!session->connected && !session->connecting) { operation_free(operation); return GDIGI_DISCONNECTED; }
    if (session->queued >= MAX_QUEUED_REQUESTS) { operation_free(operation); return GDIGI_BUSY; }
    if (session->tail) session->tail->next = operation;
    else session->head = operation;
    session->tail = operation;
    ++session->queued;
    return start_next(session);
}
static GdigiStatus request(GdigiSession *session, OperationKind kind, uint8_t bank)
{
    Operation *operation;
    if (!session) return GDIGI_INVALID;
    operation = calloc(1, sizeof(*operation));
    if (!operation) return GDIGI_NOMEM;
    operation->kind = kind; operation->bank = bank;
    return queue_operation(session, operation);
}
static GdigiStatus complete(GdigiSession *session)
{
    operation_free(session->active); session->active = NULL; session->deadline = 0;
    return start_next(session);
}
GdigiStatus gdigi_session_set_parameter(GdigiSession *session, SettingParam parameter)
{
    GdigiEvent event = {0};
    GdigiStatus status;
    Operation *operation = NULL, *replace = NULL, *queued;
    if (!session || session->connecting) return GDIGI_INVALID;
    if (session->connected) {
        for (queued = session->head; queued; queued = queued->next) {
            if (queued->kind == OP_APPLY || queued->kind == OP_SELECT || queued->kind == OP_STORE)
                replace = NULL;
            else if (queued->kind == OP_SET && queued->parameter.id == parameter.id &&
                     queued->parameter.position == parameter.position) replace = queued;
        }
        if (!replace && session->queued >= MAX_QUEUED_REQUESTS) return GDIGI_BUSY;
        operation = calloc(1, sizeof(*operation));
        if (!operation) return GDIGI_NOMEM;
        operation->kind = OP_SET; operation->parameter = parameter;
    }
    status = gdigi_preset_set(parameter.position == GLOBAL_POSITION ? session->globals : session->current, parameter);
    if (status != GDIGI_OK) { operation_free(operation); return status; }
    event.type = GDIGI_EVENT_PARAMETER; event.parameter = parameter; event.origin = GDIGI_LOCAL;
    status = emit(session, event);
    if (status != GDIGI_OK) { operation_free(operation); return status; }
    if (replace) {
        replace->parameter = parameter;
        operation_free(operation);
        return GDIGI_OK;
    }
    return operation ? queue_operation(session, operation) : GDIGI_OK;
}
GdigiStatus gdigi_session_apply_preset(GdigiSession *session, const Preset *preset)
{
    Operation *operation = NULL;
    Preset *copy;
    GdigiEvent event = {0};
    if (!session || !preset || session->connecting) return GDIGI_INVALID;
    if (session->connected && validate_upload(preset) != GDIGI_OK) return GDIGI_INVALID;
    if (session->connected) {
        if (session->queued >= MAX_QUEUED_REQUESTS) return GDIGI_BUSY;
        operation = calloc(1, sizeof(*operation));
        if (!operation) return GDIGI_NOMEM;
        operation->kind = OP_APPLY; operation->preset = gdigi_preset_copy(preset);
        if (!operation->preset) { operation_free(operation); return GDIGI_NOMEM; }
    }
    copy = gdigi_preset_copy(preset);
    if (!copy) { operation_free(operation); return GDIGI_NOMEM; }
    gdigi_preset_free(session->current); session->current = copy;
    event.type = GDIGI_EVENT_PRESET; event.origin = GDIGI_LOCAL;
    if (emit(session, event) != GDIGI_OK) { operation_free(operation); return GDIGI_NOMEM; }
    return operation ? queue_operation(session, operation) : GDIGI_OK;
}
GdigiStatus gdigi_session_request_names(GdigiSession *session, uint8_t bank)
{
    return bank < 7 ? request(session, OP_NAMES, bank) : GDIGI_INVALID;
}
GdigiStatus gdigi_session_refresh(GdigiSession *session)
{
    GdigiStatus status = request(session, OP_ASSIGNMENTS, 0);
    if (status == GDIGI_OK) status = request(session, OP_GLOBALS, 0);
    if (status == GDIGI_OK) status = request(session, OP_PRESET, 0);
    return status;
}
GdigiStatus gdigi_session_select_preset(GdigiSession *session, uint8_t bank, uint8_t index)
{
    Operation *operation;
    if (!session || bank >= 7) return GDIGI_INVALID;
    operation = calloc(1, sizeof(*operation));
    if (!operation) return GDIGI_NOMEM;
    operation->kind = OP_SELECT; operation->bank = bank; operation->index = index;
    return queue_operation(session, operation);
}
GdigiStatus gdigi_session_store_preset(GdigiSession *session, uint8_t index, const char *name)
{
    Operation *operation;
    GdigiStatus status;
    if (!session || !name) return GDIGI_INVALID;
    operation = calloc(1, sizeof(*operation));
    if (!operation) return GDIGI_NOMEM;
    operation->kind = OP_STORE; operation->index = index; operation->name = gdigi_strdup(name);
    if (!operation->name) { operation_free(operation); return GDIGI_NOMEM; }
    status = queue_operation(session, operation);
    if (status == GDIGI_OK) status = gdigi_session_request_names(session, PRESETS_USER);
    return status;
}

static bool has_operation(const GdigiSession *session, OperationKind kind)
{
    const Operation *operation;
    if (session->active && session->active->kind == kind) return true;
    for (operation = session->head; operation; operation = operation->next)
        if (operation->kind == kind) return true;
    return false;
}
static GdigiStatus overlay_queued_edits(GdigiSession *session, Preset **current)
{
    const Operation *operation;
    for (operation = session->head; operation; operation = operation->next) {
        if (operation->kind == OP_APPLY) {
            Preset *copy = gdigi_preset_copy(operation->preset);
            if (!copy) return GDIGI_NOMEM;
            gdigi_preset_free(*current); *current = copy;
        } else if (operation->kind == OP_SET && operation->parameter.position != GLOBAL_POSITION) {
            GdigiStatus status = gdigi_preset_set(*current, operation->parameter);
            if (status != GDIGI_OK) return status;
        }
    }
    return GDIGI_OK;
}

static GdigiStatus apply_received_parameter(GdigiSession *session, SettingParam parameter)
{
    GdigiEvent event = {0};
    GdigiStatus status;
    Preset *target = parameter.position == GLOBAL_POSITION ? session->globals : session->current;
    status = gdigi_preset_set(target, parameter);
    if (status == GDIGI_OK && parameter.position != GLOBAL_POSITION)
        status = gdigi_preset_set(session->confirmed, parameter);
    if (status == GDIGI_OK && parameter.position != GLOBAL_POSITION)
        status = overlay_queued_edits(session, &session->current);
    if (status == GDIGI_OK && parameter.position == GLOBAL_POSITION) {
        const Operation *operation;
        for (operation = session->head; operation; operation = operation->next)
            if (operation->kind == OP_SET && operation->parameter.id == parameter.id &&
                operation->parameter.position == parameter.position)
                status = gdigi_preset_set(session->globals, operation->parameter);
    }
    if (status != GDIGI_OK) return status;
    event.type = GDIGI_EVENT_PARAMETER; event.parameter = parameter; event.origin = GDIGI_DEVICE;
    return emit(session, event);
}
static GdigiStatus decode_parameters(GdigiSession *session, const uint8_t *data, size_t length, Preset *preset)
{
    size_t count, i, offset = 2, consumed;
    SettingParam parameter;
    GdigiStatus status;
    if (length < 2) return GDIGI_PROTOCOL;
    count = ((size_t)data[0] << 8) | data[1];
    for (i = 0; i < count; ++i) {
        status = gdigi_parameter_decode(data + offset, length - offset, &parameter, &consumed);
        if (status != GDIGI_OK) return status;
        offset += consumed;
        status = preset ? gdigi_preset_set(preset, parameter) : apply_received_parameter(session, parameter);
        if (status != GDIGI_OK) return status;
    }
    return offset == length ? GDIGI_OK : GDIGI_PROTOCOL;
}
static GdigiStatus receive_names(GdigiSession *session, const uint8_t *data, size_t length)
{
    PresetNames names = {0};
    GdigiEvent event = {0};
    size_t count, i, offset = 2;
    if (length < 2 || data[0] >= 7) return GDIGI_PROTOCOL;
    if (!session->active || session->active->kind != OP_NAMES || session->active->bank != data[0]) return GDIGI_OK;
    count = data[1];
    names.items = calloc(count ? count : 1, sizeof(*names.items));
    if (!names.items) return GDIGI_NOMEM;
    for (i = 0; i < count; ++i) {
        const uint8_t *end = memchr(data + offset, 0, length - offset);
        size_t size;
        if (!end) { names_clear(&names); return GDIGI_PROTOCOL; }
        size = (size_t)(end - data - offset) + 1;
        names.items[i] = malloc(size);
        if (!names.items[i]) { names_clear(&names); return GDIGI_NOMEM; }
        memcpy(names.items[i], data + offset, size);
        ++names.count; offset += size;
    }
    if (offset != length) { names_clear(&names); return GDIGI_PROTOCOL; }
    names_clear(&session->names[data[0]]); session->names[data[0]] = names;
    event.type = GDIGI_EVENT_PRESET_NAMES; event.bank = data[0]; event.origin = GDIGI_DEVICE;
    if (emit(session, event) != GDIGI_OK) return GDIGI_NOMEM;
    return complete(session);
}
static GdigiStatus receive_assignments(GdigiSession *session, const uint8_t *data, size_t length)
{
    GdigiParameterKey *assignments;
    GdigiEvent event = {0};
    size_t count, i;
    if (length < 4) return GDIGI_PROTOCOL;
    count = ((size_t)data[2] << 8) | data[3];
    if (count > (length - 4) / 3 || 4 + count * 3 != length) return GDIGI_PROTOCOL;
    assignments = calloc(count ? count : 1, sizeof(*assignments));
    if (!assignments) return GDIGI_NOMEM;
    for (i = 0; i < count; ++i)
        assignments[i] = (GdigiParameterKey){(uint16_t)((data[4+i*3] << 8) | data[5+i*3]), data[6+i*3]};
    free(session->assignments); session->assignments = assignments; session->assignment_count = count;
    event.type = GDIGI_EVENT_ASSIGNMENTS; event.origin = GDIGI_DEVICE;
    if (emit(session, event) != GDIGI_OK) return GDIGI_NOMEM;
    if (!has_operation(session, OP_PRESET)) {
        GdigiStatus status = request(session, OP_PRESET, 0);
        if (status != GDIGI_OK) return status;
    }
    if (session->active && session->active->kind == OP_ASSIGNMENTS) return complete(session);
    return GDIGI_OK;
}
static GdigiStatus receive_object(GdigiSession *session, const uint8_t *data, size_t length)
{
    SettingGenetx model = {0};
    const uint8_t *end;
    size_t offset, size;
    if (!session->receiving) return GDIGI_OK;
    if (length < 7) return GDIGI_PROTOCOL;
    if (data[0] != SECTION_GENETX_AMP && data[0] != SECTION_GENETX_CABINET &&
        data[0] != SECTION_GENETX2_AMP && data[0] != SECTION_GENETX2_CABINET) return GDIGI_OK;
    model.version = data[0] >= SECTION_GENETX2_AMP ? GENETX_VERSION_2 : GENETX_VERSION_1;
    model.type = data[0] == SECTION_GENETX_AMP || data[0] == SECTION_GENETX2_AMP ? GENETX_TYPE_AMP : GENETX_TYPE_CABINET;
    model.channel = (data[2] << 8) | data[3];
    if (model.channel > GENETX_CHANNEL2) return GDIGI_OK; /* originals represent the editable models */
    end = memchr(data + 4, 0, length - 4);
    if (!end) return GDIGI_PROTOCOL;
    offset = (size_t)(end - data) + 1;
    if (length - offset < 2) return GDIGI_PROTOCOL;
    size = ((size_t)data[offset] << 8) | data[offset + 1];
    offset += 2;
    if (size != length - offset) return GDIGI_PROTOCOL;
    model.name = (const char *)data + 4; model.data = data + offset; model.length = size;
    return gdigi_preset_add_genetx(session->receiving, &model);
}
static GdigiStatus handle_message(GdigiSession *session, const GdigiMessage *message)
{
    const uint8_t *data = message->payload.data;
    size_t length = message->payload.length, consumed;
    GdigiStatus status;
    GdigiEvent event = {0};
    SettingParam parameter;
    if (message->procedure == RECEIVE_WHO_AM_I) {
        const Device *profile;
        if (!session->connecting || !session->active || session->active->kind != OP_IDENTIFY) return GDIGI_OK;
        if (length < 3 || data[0] > 0x7f || data[1] > 0x7f || data[2] > 0x7f) return GDIGI_PROTOCOL;
        session->device = data[0]; session->family = data[1]; session->product = data[2];
        session->connected = true; session->connecting = false;
        profile = gdigi_find_device(session->family, session->product);
        if (profile) session->profile = profile;
        event.type = GDIGI_EVENT_CONNECTED; event.status = profile ? GDIGI_OK : GDIGI_UNSUPPORTED;
        if (emit(session, event) != GDIGI_OK) return GDIGI_NOMEM;
        status = send_parameter(session, (SettingParam){GUI_MODE_ON_OFF, GLOBAL_POSITION, 1});
        if (status != GDIGI_OK) return status;
        return complete(session);
    }
    if (!session->connected || message->family != session->family || message->product != session->product ||
        (message->device != session->device && message->device != 0x7f)) return GDIGI_OK;
    switch (message->procedure) {
    case ACK: return GDIGI_OK;
    case NACK:
        gdigi_session_disconnect(session, GDIGI_PROTOCOL);
        return GDIGI_OK;
    case RECEIVE_PARAMETER_VALUE:
        status = gdigi_parameter_decode(data, length, &parameter, &consumed);
        if (status != GDIGI_OK || consumed != length) return GDIGI_PROTOCOL;
        status = apply_received_parameter(session, parameter);
        if (status != GDIGI_OK) return status;
        return GDIGI_OK;
    case RECEIVE_GLOBAL_PARAMETERS:
        status = decode_parameters(session, data, length, NULL);
        if (status != GDIGI_OK) return status;
        return session->active && session->active->kind == OP_GLOBALS ? complete(session) : GDIGI_OK;
    case RECEIVE_PRESET_NAMES: return receive_names(session, data, length);
    case RECEIVE_MODIFIER_LINKABLE_LIST: return receive_assignments(session, data, length);
    case RECEIVE_PRESET_START:
        if (!session->active || session->active->kind != OP_PRESET) return GDIGI_OK;
        if (length < 5 || data[0] != PRESETS_EDIT_BUFFER || data[1] != 0) return GDIGI_PROTOCOL;
        {
            const uint8_t *end = memchr(data + 2, 0, length - 2);
            if (!end || (size_t)(end - data) + 3 > length) return GDIGI_PROTOCOL;
        }
        if (session->receiving) return GDIGI_PROTOCOL;
        {
            const uint8_t *end = memchr(data + 2, 0, length - 2);
            session->remaining = end[2];
            session->received_parameters = false;
            if (!session->remaining) return GDIGI_PROTOCOL;
        }
        session->receiving = gdigi_preset_new();
        if (!session->receiving) return GDIGI_NOMEM;
        return gdigi_preset_set_name(session->receiving, (const char *)data + 2);
    case RECEIVE_PRESET_PARAMETERS:
        if (!session->receiving) return GDIGI_OK;
        if (session->remaining <= 1) return GDIGI_PROTOCOL;
        status = decode_parameters(session, data, length, session->receiving);
        if (status == GDIGI_OK) { --session->remaining; session->received_parameters = true; }
        return status;
    case RECEIVE_OBJECT:
        if (!session->receiving) return GDIGI_OK;
        if (session->remaining <= 1) return GDIGI_PROTOCOL;
        status = receive_object(session, data, length);
        if (status == GDIGI_OK) --session->remaining;
        return status;
    case RECEIVE_PRESET_END:
        if (!session->receiving) return GDIGI_OK;
        if (session->remaining != 1 || !session->received_parameters || length) return GDIGI_PROTOCOL;
        {
            Preset *confirmed = gdigi_preset_copy(session->receiving);
            if (!confirmed) return GDIGI_NOMEM;
            gdigi_preset_free(session->current); gdigi_preset_free(session->confirmed);
            session->current = session->receiving; session->confirmed = confirmed; session->receiving = NULL;
            session->remaining = 0; session->received_parameters = false;
        }
        status = overlay_queued_edits(session, &session->current);
        if (status != GDIGI_OK) return status;
        event.type = GDIGI_EVENT_PRESET; event.origin = GDIGI_DEVICE;
        if (emit(session, event) != GDIGI_OK) return GDIGI_NOMEM;
        return complete(session);
    case RECEIVE_DEVICE_NOTIFICATION:
        if (!length) return GDIGI_PROTOCOL;
        if (data[0] == NOTIFY_PRESET_MOVED) {
            if (length < 5) return GDIGI_PROTOCOL;
            if (data[3] == PRESETS_EDIT_BUFFER && data[4] == 0 && !has_operation(session, OP_PRESET))
                return request(session, OP_PRESET, 0);
        } else if (data[0] == NOTIFY_MODIFIER_GROUP_CHANGED && !has_operation(session, OP_ASSIGNMENTS)) {
            return request(session, OP_ASSIGNMENTS, 0);
        } else if (data[0] == NOTIFY_ALL_GLOBALS_CHANGED && !has_operation(session, OP_GLOBALS)) {
            return request(session, OP_GLOBALS, 0);
        }
        return GDIGI_OK;
    default: return GDIGI_OK;
    }
}
GdigiStatus gdigi_session_receive(GdigiSession *session, const uint8_t *bytes, size_t length)
{
    size_t i;
    GdigiStatus result = GDIGI_OK, status;
    if (!session || (!bytes && length)) return GDIGI_INVALID;
    if (!session->connected && !session->connecting) return GDIGI_DISCONNECTED;
    for (i = 0; i < length; ++i) {
        uint8_t byte = bytes[i];
        /* MIDI real-time bytes can interrupt SysEx anywhere. */
        if (byte >= 0xf8) continue;
        if (byte == 0xf0) session->input.length = 0;
        else if (!session->input.length) continue;
        else if ((byte & 0x80) && byte != 0xf7) { session->input.length = 0; result = GDIGI_PROTOCOL; continue; }
        if (session->input.length == GDIGI_MAX_FRAME_SIZE) {
            session->input.length = 0; result = GDIGI_PROTOCOL; continue;
        }
        status = buffer_byte(&session->input, byte);
        if (status != GDIGI_OK) return status;
        if (byte == 0xf7) {
            GdigiMessage message = {0};
            status = gdigi_message_decode(session->input.data, session->input.length, &message);
            session->input.length = 0;
            if (status == GDIGI_OK) status = handle_message(session, &message);
            gdigi_message_clear(&message);
            if (status != GDIGI_OK) result = status;
            if (!session->connected && !session->connecting) break;
        }
    }
    return result;
}
