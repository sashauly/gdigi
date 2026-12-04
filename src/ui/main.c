#include <gtk/gtk.h>
#include <stdlib.h>
#include "controller.h"
#include "gui.h"
#include "midi.h"

int main(int argc, char **argv)
{
    gchar *device_port = NULL, *debug_flags = NULL;
    GOptionEntry options[] = {
        {"device", 'd', 0, G_OPTION_ARG_STRING, &device_port, "MIDI device port to use", NULL},
        /* Retain the existing long-option spelling and -D behavior. */
        {"debug-flags <flags>", 'D', 0, G_OPTION_ARG_STRING, &debug_flags,
         "Debug flags: a=all, d=sent, h=received, H=hex, m=messages, s=startup, g=groups, x=XML, v=verbose", "flags"},
        {NULL}
    };
    GOptionContext *context = g_option_context_new(NULL);
    GError *error = NULL;
    GdigiController *controller;
    g_option_context_add_main_entries(context, options, NULL);
    g_option_context_add_group(context, gtk_get_option_group(TRUE));
    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_printerr("%s\n", error->message); g_error_free(error); g_option_context_free(context);
        g_free(device_port); g_free(debug_flags); return EXIT_FAILURE;
    }
    g_option_context_free(context);
    if (!device_port) {
        GdigiMidiDevices devices = {0};
        GdigiStatus status = gdigi_midi_enumerate(&devices);
        if (status == GDIGI_OK && devices.count) {
            int selected = devices.count == 1 ? 0 : select_device_dialog(&devices);
            if (selected < 0) { gdigi_midi_devices_clear(&devices); g_free(debug_flags); return EXIT_SUCCESS; }
            device_port = g_strdup(devices.ports[selected]);
        } else if (status != GDIGI_OK) g_printerr("MIDI discovery: %s\n", gdigi_status_string(status));
        gdigi_midi_devices_clear(&devices);
    }
    controller = controller_new(gdigi_supported_device(0), debug_flags);
    g_free(debug_flags);
    if (!controller) { g_printerr("Out of memory\n"); g_free(device_port); return EXIT_FAILURE; }
    gui_create(controller);
    if (device_port) {
        GdigiStatus status = controller_connect(controller, device_port);
        if (status != GDIGI_OK) show_error_message(NULL, "Unable to open MIDI device; continuing offline");
    }
    g_free(device_port);
    gtk_main();
    controller_set_view(controller, NULL, NULL);
    gui_free();
    controller_free(controller);
    return EXIT_SUCCESS;
}
