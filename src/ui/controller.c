#include "controller.h"
#include "midi.h"
#include <glib.h>
#include <stdio.h>
#include <string.h>

typedef struct { GdigiBytes bytes; size_t offset; } Transmission;
struct GdigiController {
    GdigiSession *session;
    GdigiMidi *midi;
    GQueue outgoing;
    guint timer;
    bool processing, debug_hex, debug_messages;
    GdigiViewEvent view;
    void *view_data;
};
static uint64_t now_ms(void) { return (uint64_t)(g_get_monotonic_time() / 1000); }
static void clear_transmissions(GdigiController *controller)
{
    Transmission *transmission;
    while ((transmission = g_queue_pop_head(&controller->outgoing))) {
        gdigi_bytes_clear(&transmission->bytes);
        g_free(transmission);
    }
}
static void report(GdigiController *controller, GdigiStatus status)
{
    GdigiEvent event = {0};
    if (status == GDIGI_OK) return;
    event.type = GDIGI_EVENT_ERROR; event.status = status;
    if (controller->view) controller->view(controller, &event, controller->view_data);
}
static void dump(GdigiController *controller, const char *direction, const uint8_t *data, size_t length)
{
    size_t i;
    if (!controller->debug_hex && !controller->debug_messages) return;
    fprintf(stderr, "%s %zu MIDI bytes", direction, length);
    if (controller->debug_hex) for (i = 0; i < length; ++i) fprintf(stderr, " %02x", data[i]);
    fputc('\n', stderr);
}
static void drain_events(GdigiController *controller)
{
    GdigiEvent event;
    while (gdigi_session_next_event(controller->session, &event)) {
        if (event.type == GDIGI_EVENT_SEND) {
            Transmission *transmission = g_new0(Transmission, 1);
            transmission->bytes = event.bytes; event.bytes = (GdigiBytes){0};
            g_queue_push_tail(&controller->outgoing, transmission);
        } else {
            if (event.type == GDIGI_EVENT_DISCONNECTED) {
                clear_transmissions(controller);
                gdigi_midi_close(controller->midi); controller->midi = NULL;
            }
            if (controller->view) controller->view(controller, &event, controller->view_data);
            if (event.type == GDIGI_EVENT_CONNECTED && gdigi_session_connected(controller->session)) {
                const Device *device = gdigi_session_device(controller->session);
                int i;
                report(controller, gdigi_session_refresh(controller->session));
                for (i = 0; i < device->n_banks; ++i)
                    report(controller, gdigi_session_request_names(controller->session, device->banks[i].bank));
            }
        }
        gdigi_event_clear(&event);
    }
}
static GdigiStatus write_pending(GdigiController *controller)
{
    unsigned int budget = 32;
    while (controller->midi && !g_queue_is_empty(&controller->outgoing) && budget--) {
        Transmission *transmission = g_queue_peek_head(&controller->outgoing);
        size_t written;
        GdigiStatus status = gdigi_midi_write(controller->midi,
            transmission->bytes.data + transmission->offset,
            transmission->bytes.length - transmission->offset, &written);
        if (status != GDIGI_OK) return status;
        if (!written) break;
        dump(controller, "Sending", transmission->bytes.data + transmission->offset, written);
        transmission->offset += written;
        if (transmission->offset == transmission->bytes.length) {
            g_queue_pop_head(&controller->outgoing);
            gdigi_bytes_clear(&transmission->bytes); g_free(transmission);
        }
    }
    return GDIGI_OK;
}
static gboolean process(gpointer data)
{
    GdigiController *controller = data;
    unsigned int budget = 32;
    GdigiStatus status;
    if (controller->processing) return G_SOURCE_CONTINUE;
    controller->processing = true;
    while (controller->midi && budget--) {
        uint8_t bytes[4096];
        size_t received;
        status = gdigi_midi_read(controller->midi, bytes, sizeof(bytes), &received);
        if (status != GDIGI_OK) { gdigi_session_disconnect(controller->session, status); break; }
        if (!received) break;
        dump(controller, "Received", bytes, received);
        status = gdigi_session_receive(controller->session, bytes, received);
        if (status != GDIGI_OK) report(controller, status);
    }
    gdigi_session_tick(controller->session, now_ms());
    drain_events(controller);
    status = write_pending(controller);
    if (status != GDIGI_OK) {
        gdigi_session_disconnect(controller->session, status);
        drain_events(controller);
    }
    controller->processing = false;
    return G_SOURCE_CONTINUE;
}
GdigiController *controller_new(const Device *profile, const char *debug_flags)
{
    GdigiController *controller = g_new0(GdigiController, 1);
    controller->session = gdigi_session_new(profile);
    if (!controller->session) { g_free(controller); return NULL; }
    g_queue_init(&controller->outgoing);
    controller->debug_hex = debug_flags && (strchr(debug_flags, 'H') || strchr(debug_flags, 'a'));
    controller->debug_messages = debug_flags && strpbrk(debug_flags, "adhmsv");
    controller->timer = g_timeout_add(10, process, controller);
    return controller;
}
void controller_set_view(GdigiController *controller, GdigiViewEvent view, void *data)
{
    controller->view = view; controller->view_data = data;
}
const GdigiSession *controller_session(const GdigiController *controller) { return controller->session; }
GdigiStatus controller_connect(GdigiController *controller, const char *port)
{
    GdigiStatus status;
    if (controller->midi) return GDIGI_BUSY;
    status = gdigi_midi_open(port, &controller->midi);
    if (status != GDIGI_OK) return status;
    status = gdigi_session_connect(controller->session, now_ms());
    if (status != GDIGI_OK) { gdigi_midi_close(controller->midi); controller->midi = NULL; }
    return status;
}
void controller_disconnect(GdigiController *controller, GdigiStatus reason)
{
    gdigi_session_disconnect(controller->session, reason);
}
GdigiStatus controller_use_profile(GdigiController *controller, const Device *profile)
{
    return gdigi_session_use_profile(controller->session, profile);
}
void controller_set_parameter(GdigiController *controller, unsigned int id, unsigned int position, unsigned int value)
{
    if (id > UINT16_MAX || position > UINT8_MAX) { report(controller, GDIGI_INVALID); return; }
    report(controller, gdigi_session_set_parameter(controller->session, (SettingParam){(uint16_t)id, (uint8_t)position, value}));
}
GdigiStatus controller_apply_preset(GdigiController *controller, const Preset *preset)
{
    return gdigi_session_apply_preset(controller->session, preset);
}
void controller_select_preset(GdigiController *controller, unsigned int bank, unsigned int index)
{
    report(controller, bank > UINT8_MAX || index > UINT8_MAX ? GDIGI_INVALID :
        gdigi_session_select_preset(controller->session, (uint8_t)bank, (uint8_t)index));
}
void controller_store_preset(GdigiController *controller, unsigned int index, const char *name)
{
    report(controller, index > UINT8_MAX ? GDIGI_INVALID : gdigi_session_store_preset(controller->session, (uint8_t)index, name));
}
void controller_free(GdigiController *controller)
{
    GdigiEvent event;
    if (!controller) return;
    g_source_remove(controller->timer);
    clear_transmissions(controller);
    gdigi_session_disconnect(controller->session, GDIGI_OK);
    /* Only a final editor-mode frame can remain after orderly disconnect. */
    while (gdigi_session_next_event(controller->session, &event)) {
        if (event.type == GDIGI_EVENT_SEND && controller->midi) {
            size_t written;
            (void)gdigi_midi_write(controller->midi, event.bytes.data, event.bytes.length, &written);
        }
        gdigi_event_clear(&event);
    }
    gdigi_midi_close(controller->midi);
    gdigi_session_free(controller->session);
    g_free(controller);
}
