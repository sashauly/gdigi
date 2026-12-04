#ifndef GDIGI_GUI_H
#define GDIGI_GUI_H
#include <gtk/gtk.h>
#include "gdigi.h"
#include "midi.h"
struct GdigiController;
void show_error_message(GtkWidget *parent, const char *message);
void apply_setting_param_to_gui(const SettingParam *parameter);
void gui_create(struct GdigiController *controller);
void gui_free(void);
gboolean unsupported_device_dialog(const Device **device);
gint select_device_dialog(const GdigiMidiDevices *devices);
#endif
