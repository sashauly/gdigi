#ifndef GDIGI_SESSION_H
#define GDIGI_SESSION_H
#include "effects.h"
#include "preset.h"
typedef struct GdigiSession GdigiSession;
typedef enum {
    GDIGI_EVENT_SEND, GDIGI_EVENT_CONNECTED, GDIGI_EVENT_DISCONNECTED,
    GDIGI_EVENT_PARAMETER, GDIGI_EVENT_PRESET, GDIGI_EVENT_PRESET_NAMES,
    GDIGI_EVENT_ASSIGNMENTS, GDIGI_EVENT_ERROR
} GdigiEventType;
typedef enum { GDIGI_LOCAL, GDIGI_DEVICE } GdigiChangeOrigin;
typedef struct {
    GdigiEventType type;
    GdigiStatus status;
    GdigiChangeOrigin origin;
    SettingParam parameter;
    uint8_t bank;
    GdigiBytes bytes;
} GdigiEvent;
/* All calls on a session must run on one host-owned thread. No function waits
 * for I/O. Supply monotonic milliseconds to connect/tick. Drain events after
 * every call, send SEND bytes in order, and report I/O failure by disconnecting.
 * next_event transfers ownership; clear each event after use. */
GdigiSession *gdigi_session_new(const Device *offline_profile);
void gdigi_session_free(GdigiSession *session);
GdigiStatus gdigi_session_connect(GdigiSession *session, uint64_t now_ms);
void gdigi_session_disconnect(GdigiSession *session, GdigiStatus reason);
void gdigi_session_tick(GdigiSession *session, uint64_t now_ms);
GdigiStatus gdigi_session_receive(GdigiSession *session, const uint8_t *bytes, size_t length);
bool gdigi_session_next_event(GdigiSession *session, GdigiEvent *event);
void gdigi_event_clear(GdigiEvent *event);
bool gdigi_session_connected(const GdigiSession *session);
bool gdigi_session_connecting(const GdigiSession *session);
bool gdigi_session_busy(const GdigiSession *session);
const Device *gdigi_session_device(const GdigiSession *session);
/* Compatibility mode changes the catalog profile, never the wire identity. */
GdigiStatus gdigi_session_use_profile(GdigiSession *session, const Device *profile);
/* Borrowed views expire on the next session mutation. Current is editable
 * state; confirmed is the last observed device state. Globals are separate
 * from the preset so exporting a preset does not export device preferences. */
const Preset *gdigi_session_current(const GdigiSession *session);
const Preset *gdigi_session_confirmed(const GdigiSession *session);
const Preset *gdigi_session_globals(const GdigiSession *session);
GdigiStatus gdigi_session_set_parameter(GdigiSession *session, SettingParam parameter);
GdigiStatus gdigi_session_apply_preset(GdigiSession *session, const Preset *preset);
GdigiStatus gdigi_session_refresh(GdigiSession *session);
GdigiStatus gdigi_session_request_names(GdigiSession *session, uint8_t bank);
GdigiStatus gdigi_session_select_preset(GdigiSession *session, uint8_t bank, uint8_t index);
GdigiStatus gdigi_session_store_preset(GdigiSession *session, uint8_t index, const char *name);
size_t gdigi_session_name_count(const GdigiSession *session, uint8_t bank);
const char *gdigi_session_name(const GdigiSession *session, uint8_t bank, size_t index);
size_t gdigi_session_assignment_count(const GdigiSession *session);
const GdigiParameterKey *gdigi_session_assignment(const GdigiSession *session, size_t index);
#endif
