/*
 * CoreMIDI backend for gdigi (macOS).
 */

#ifdef __APPLE__

#include <CoreMIDI/CoreMIDI.h>
#include <CoreFoundation/CoreFoundation.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include "midi.h"

#define READ_BUF_SIZE 4096

static MIDIClientRef client = 0;
static MIDIPortRef input_port = 0;
static MIDIPortRef output_port = 0;
static MIDIEndpointRef dest_endpoint = 0;

static unsigned char read_buf[READ_BUF_SIZE];
static volatile unsigned int read_head = 0;
static volatile unsigned int read_tail = 0;
static pthread_mutex_t read_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t read_cond = PTHREAD_COND_INITIALIZER;
static int wake_pipe[2] = {-1, -1};

static void push_byte(unsigned char b)
{
    unsigned int next;
    pthread_mutex_lock(&read_mutex);
    next = (read_head + 1) % READ_BUF_SIZE;
    if (next != read_tail) {
        read_buf[read_head] = b;
        read_head = next;
        pthread_cond_signal(&read_cond);
        if (wake_pipe[1] != -1) {
            const char c = 1;
            (void)write(wake_pipe[1], &c, 1);
        }
    }
    pthread_mutex_unlock(&read_mutex);
}

static void midi_read_proc(const MIDIPacketList *pktlist, void *readProcRefCon, void *srcConnRefCon)
{
    UInt32 i;
    const MIDIPacket *packet = &pktlist->packet[0];
    (void)readProcRefCon;
    (void)srcConnRefCon;

    for (i = 0; i < pktlist->numPackets; i++) {
        UInt16 j;
        for (j = 0; j < packet->length; j++) {
            unsigned char b = packet->data[j];
            if (b != 0xFE) /* ignore active sensing */
                push_byte(b);
        }
        packet = MIDIPacketNext(packet);
    }
}

static char *cfstring_to_c(CFStringRef s)
{
    CFIndex len;
    char *buf;
    if (!s) return NULL;
    len = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1;
    buf = (char *)malloc(len);
    if (!buf) return NULL;
    if (!CFStringGetCString(s, buf, len, kCFStringEncodingUTF8)) {
        free(buf);
        return NULL;
    }
    return buf;
}

static char *endpoint_name(MIDIEndpointRef ep)
{
    CFStringRef name = NULL;
    char *cname;
    if (MIDIObjectGetStringProperty(ep, kMIDIPropertyDisplayName, &name) != noErr || !name) {
        if (MIDIObjectGetStringProperty(ep, kMIDIPropertyName, &name) != noErr || !name)
            return g_strdup("Unknown");
    }
    cname = cfstring_to_c(name);
    CFRelease(name);
    if (!cname) return g_strdup("Unknown");
    return cname;
}

static MIDIEndpointRef find_destination_by_name(const char *port)
{
    ItemCount n = MIDIGetNumberOfDestinations();
    ItemCount i;
    for (i = 0; i < n; i++) {
        MIDIEndpointRef ep = MIDIGetDestination(i);
        char *name = endpoint_name(ep);
        gboolean match = (g_strcmp0(name, port) == 0);
        g_free(name);
        if (match)
            return ep;
    }
    return 0;
}

static MIDIEndpointRef find_source_by_name(const char *port)
{
    ItemCount n = MIDIGetNumberOfSources();
    ItemCount i;
    for (i = 0; i < n; i++) {
        MIDIEndpointRef ep = MIDIGetSource(i);
        char *name = endpoint_name(ep);
        gboolean match = (g_strcmp0(name, port) == 0);
        g_free(name);
        if (match)
            return ep;
    }
    return 0;
}

static void connect_sources_matching(MIDIEndpointRef dest)
{
    /* Connect any sources whose name matches the destination name (same device). */
    char *dname = endpoint_name(dest);
    ItemCount n = MIDIGetNumberOfSources();
    ItemCount i;
    int connected = 0;

    for (i = 0; i < n; i++) {
        MIDIEndpointRef src = MIDIGetSource(i);
        char *sname = endpoint_name(src);
        if (g_strcmp0(sname, dname) == 0) {
            if (MIDIPortConnectSource(input_port, src, NULL) == noErr)
                connected++;
        }
        g_free(sname);
    }

    /* Fallback: connect all sources if no name match (better than silence). */
    if (connected == 0) {
        for (i = 0; i < n; i++) {
            MIDIPortConnectSource(input_port, MIDIGetSource(i), NULL);
        }
    }
    g_free(dname);
}

gboolean midi_open(const char *port)
{
    MIDIEndpointRef src;

    if (pipe(wake_pipe) != 0) {
        perror("pipe");
        return TRUE;
    }
    fcntl(wake_pipe[0], F_SETFL, O_NONBLOCK);
    fcntl(wake_pipe[1], F_SETFL, O_NONBLOCK);

    if (MIDIClientCreate(CFSTR("gdigi"), NULL, NULL, &client) != noErr) {
        fprintf(stderr, "MIDIClientCreate failed\n");
        return TRUE;
    }
    if (MIDIInputPortCreate(client, CFSTR("gdigi-in"), midi_read_proc, NULL, &input_port) != noErr) {
        fprintf(stderr, "MIDIInputPortCreate failed\n");
        return TRUE;
    }
    if (MIDIOutputPortCreate(client, CFSTR("gdigi-out"), &output_port) != noErr) {
        fprintf(stderr, "MIDIOutputPortCreate failed\n");
        return TRUE;
    }

    dest_endpoint = find_destination_by_name(port);
    if (!dest_endpoint) {
        /* Try index-based: port like "index:N" */
        if (g_str_has_prefix(port, "index:")) {
            int idx = atoi(port + 6);
            if (idx >= 0 && (ItemCount)idx < MIDIGetNumberOfDestinations())
                dest_endpoint = MIDIGetDestination((ItemCount)idx);
        }
    }
    if (!dest_endpoint) {
        /* Last resort: first destination */
        if (MIDIGetNumberOfDestinations() > 0)
            dest_endpoint = MIDIGetDestination(0);
    }
    if (!dest_endpoint) {
        fprintf(stderr, "No MIDI destination found for %s\n", port);
        return TRUE;
    }

    src = find_source_by_name(port);
    if (src) {
        MIDIPortConnectSource(input_port, src, NULL);
    } else {
        connect_sources_matching(dest_endpoint);
    }

    return FALSE;
}

void midi_close(void)
{
    if (client) {
        MIDIClientDispose(client);
        client = 0;
        input_port = 0;
        output_port = 0;
        dest_endpoint = 0;
    }
    if (wake_pipe[0] != -1) { close(wake_pipe[0]); wake_pipe[0] = -1; }
    if (wake_pipe[1] != -1) { close(wake_pipe[1]); wake_pipe[1] = -1; }
}

int midi_send(const char *data, int length)
{
    MIDIPacketList pktlist;
    MIDIPacket *cur;
    OSStatus st;

    cur = MIDIPacketListInit(&pktlist);
    cur = MIDIPacketListAdd(&pktlist, sizeof(pktlist), cur, 0, (ByteCount)length, (const Byte *)data);
    if (!cur)
        return -1;
    st = MIDISend(output_port, dest_endpoint, &pktlist);
    return (st == noErr) ? length : -1;
}

int midi_read(unsigned char *buf, int len)
{
    int n = 0;
    char drain[64];
    pthread_mutex_lock(&read_mutex);
    while (read_head == read_tail)
        pthread_cond_wait(&read_cond, &read_mutex);
    while (read_head != read_tail && n < len) {
        buf[n++] = read_buf[read_tail];
        read_tail = (read_tail + 1) % READ_BUF_SIZE;
    }
    pthread_mutex_unlock(&read_mutex);
    if (wake_pipe[0] != -1)
        while (read(wake_pipe[0], drain, sizeof(drain)) > 0) {}
    return n;
}

int midi_get_poll_fd(void)
{
    return wake_pipe[0];
}

GList *midi_list_devices(void)
{
    GList *devices = NULL;
    ItemCount n = MIDIGetNumberOfDestinations();
    ItemCount i;
    for (i = 0; i < n; i++) {
        MIDIEndpointRef ep = MIDIGetDestination(i);
        char *name = endpoint_name(ep);
        /* Only show DigiTech devices, like ALSA backend */
        if (strstr(name, "DigiTech") != NULL)
            devices = g_list_append(devices, g_strdup(name));
        else
            g_free(name);
    }
    return devices;
}

void midi_free_device_list(GList *devices)
{
    g_list_free_full(devices, g_free);
}

#endif
