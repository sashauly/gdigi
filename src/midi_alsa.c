/*
 * ALSA rawmidi backend for gdigi.
 */

#ifndef __APPLE__

#include <alsa/asoundlib.h>
#include <poll.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "midi.h"

static snd_rawmidi_t *output = NULL;
static snd_rawmidi_t *input = NULL;

gboolean midi_open(const char *port)
{
    int err;

    err = snd_rawmidi_open(&input, &output, port, SND_RAWMIDI_SYNC);
    if (err) {
        fprintf(stderr, "snd_rawmidi_open %s failed: %d\n", port, err);
        return TRUE;
    }

    err = snd_rawmidi_nonblock(output, 0);
    if (err) {
        fprintf(stderr, "snd_rawmidi_nonblock failed: %d\n", err);
        return TRUE;
    }

    snd_rawmidi_read(input, NULL, 0); /* trigger reading */

    return FALSE;
}

void midi_close(void)
{
    if (output != NULL) {
        snd_rawmidi_drain(output);
        snd_rawmidi_close(output);
        output = NULL;
    }

    if (input != NULL) {
        snd_rawmidi_drain(input);
        snd_rawmidi_close(input);
        input = NULL;
    }
}

int midi_send(const char *data, int length)
{
    return snd_rawmidi_write(output, data, length);
}

int midi_read(unsigned char *buf, int len)
{
    return snd_rawmidi_read(input, buf, len);
}

int midi_get_poll_fd(void)
{
    return -1;
}

int midi_poll_descriptors(struct pollfd *pfds, unsigned int space)
{
    return snd_rawmidi_poll_descriptors(input, pfds, space);
}

int midi_poll_descriptors_count(void)
{
    return snd_rawmidi_poll_descriptors_count(input);
}

int midi_poll_descriptors_revents(struct pollfd *pfds, unsigned int nfds, unsigned short *revents)
{
    return snd_rawmidi_poll_descriptors_revents(input, pfds, nfds, revents);
}

GList *midi_list_devices(void)
{
    GList *devices = NULL;
    gint card_num = -1;

    while (!snd_card_next(&card_num) && (card_num > -1)) {
        char *name;
        snd_card_get_longname(card_num, &name);
        if (strspn(name, "DigiTech") > 0) {
            devices = g_list_append(devices, g_strdup_printf("hw:%d,0,0", card_num));
        }
        free(name);
    }

    return devices;
}

void midi_free_device_list(GList *devices)
{
    g_list_free_full(devices, g_free);
}

#endif
