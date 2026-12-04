#ifndef GDIGI_CONTROLLER_H
#define GDIGI_CONTROLLER_H
#include "gdigi.h"
typedef struct GdigiController GdigiController;
typedef void (*GdigiViewEvent)(GdigiController *, const GdigiEvent *, void *);
GdigiController *controller_new(const Device *profile, const char *debug_flags);
void controller_free(GdigiController *controller);
void controller_set_view(GdigiController *, GdigiViewEvent, void *);
const GdigiSession *controller_session(const GdigiController *);
GdigiStatus controller_connect(GdigiController *, const char *port);
void controller_disconnect(GdigiController *, GdigiStatus reason);
GdigiStatus controller_use_profile(GdigiController *, const Device *);
void controller_set_parameter(GdigiController *, unsigned int id, unsigned int position, unsigned int value);
GdigiStatus controller_apply_preset(GdigiController *, const Preset *);
void controller_select_preset(GdigiController *, unsigned int bank, unsigned int index);
void controller_store_preset(GdigiController *, unsigned int index, const char *name);
#endif
