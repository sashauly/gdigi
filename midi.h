/*
 * MIDI backend abstraction for gdigi.
 */
#ifndef GDIGI_MIDI_H
#define GDIGI_MIDI_H

#include <glib.h>
#ifndef __APPLE__
#include <poll.h>
#endif

gboolean midi_open(const char *port);
void midi_close(void);
int midi_send(const char *data, int length);
int midi_read(unsigned char *buf, int len);
int midi_get_poll_fd(void);
GList *midi_list_devices(void); /* GList of gchar*, caller frees with midi_free_device_list */
void midi_free_device_list(GList *devices);

#ifndef __APPLE__
int midi_poll_descriptors_count(void);
int midi_poll_descriptors(struct pollfd *pfds, unsigned int space);
int midi_poll_descriptors_revents(struct pollfd *pfds, unsigned int nfds, unsigned short *revents);
#endif

#endif /* GDIGI_MIDI_H */
