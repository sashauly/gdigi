#include "internal.h"
#include <CoreMIDI/CoreMIDI.h>
#include <CoreFoundation/CoreFoundation.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define INPUT_CAPACITY (1024u * 1024u)
struct GdigiMidi {
    MIDIClientRef client;
    MIDIPortRef input_port, output_port;
    MIDIEndpointRef source, destination;
    pthread_mutex_t mutex;
    uint8_t input[INPUT_CAPACITY];
    size_t head, count;
    bool failed;
};
static char *endpoint_name(MIDIEndpointRef endpoint)
{
    CFStringRef name = NULL;
    CFIndex size;
    char *text;
    if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyDisplayName, &name) != noErr || !name)
        if (MIDIObjectGetStringProperty(endpoint, kMIDIPropertyName, &name) != noErr || !name) return NULL;
    size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(name), kCFStringEncodingUTF8) + 1;
    text = malloc((size_t)size);
    if (text && !CFStringGetCString(name, text, size, kCFStringEncodingUTF8)) { free(text); text = NULL; }
    CFRelease(name);
    return text;
}
GdigiStatus gdigi_midi_enumerate(GdigiMidiDevices *devices)
{
    ItemCount i;
    MIDIClientRef client;
    if (!devices) return GDIGI_INVALID;
    *devices = (GdigiMidiDevices){0};
    if (MIDIClientCreate(CFSTR("gdigi-discovery"), NULL, NULL, &client) != noErr) return GDIGI_IO;
    for (i = 0; i < MIDIGetNumberOfDestinations(); ++i) {
        char *name = endpoint_name(MIDIGetDestination(i));
        GdigiStatus status = GDIGI_OK;
        if (name && strstr(name, "DigiTech")) status = midi_add_port(devices, name);
        free(name);
        if (status != GDIGI_OK) { MIDIClientDispose(client); gdigi_midi_devices_clear(devices); return status; }
    }
    MIDIClientDispose(client);
    return GDIGI_OK;
}
static void read_packets(const MIDIPacketList *packets, void *context, void *source_context)
{
    GdigiMidi *midi = context;
    const MIDIPacket *packet = &packets->packet[0];
    UInt32 i;
    (void)source_context;
    pthread_mutex_lock(&midi->mutex);
    for (i = 0; i < packets->numPackets; ++i) {
        UInt16 j;
        for (j = 0; j < packet->length; ++j) {
            if (midi->count == INPUT_CAPACITY) { midi->failed = true; break; }
            midi->input[(midi->head + midi->count++) % INPUT_CAPACITY] = packet->data[j];
        }
        packet = MIDIPacketNext(packet);
    }
    pthread_mutex_unlock(&midi->mutex);
}
static void notification(const MIDINotification *message, void *context)
{
    GdigiMidi *midi = context;
    if (message->messageID == kMIDIMsgObjectRemoved) {
        const MIDIObjectAddRemoveNotification *removed = (const MIDIObjectAddRemoveNotification *)message;
        pthread_mutex_lock(&midi->mutex);
        if (removed->child == midi->source || removed->child == midi->destination) midi->failed = true;
        pthread_mutex_unlock(&midi->mutex);
    }
}
GdigiStatus gdigi_midi_open(const char *port, GdigiMidi **midi)
{
    GdigiMidi *result;
    ItemCount i;
    char *destination_name;
    if (!port || !midi) return GDIGI_INVALID;
    *midi = NULL;
    result = calloc(1, sizeof(*result));
    if (!result) return GDIGI_NOMEM;
    if (pthread_mutex_init(&result->mutex, NULL)) { free(result); return GDIGI_IO; }
    if (MIDIClientCreate(CFSTR("gdigi"), notification, result, &result->client) != noErr ||
        MIDIInputPortCreate(result->client, CFSTR("gdigi-in"), read_packets, result, &result->input_port) != noErr ||
        MIDIOutputPortCreate(result->client, CFSTR("gdigi-out"), &result->output_port) != noErr) goto failed;
    for (i = 0; i < MIDIGetNumberOfDestinations(); ++i) {
        MIDIEndpointRef endpoint = MIDIGetDestination(i);
        char *name = endpoint_name(endpoint);
        bool matches = name && strcmp(name, port) == 0;
        free(name);
        if (matches) { result->destination = endpoint; break; }
    }
    if (!result->destination && strncmp(port, "index:", 6) == 0) {
        char *end;
        long index = strtol(port + 6, &end, 10);
        if (end != port + 6 && !*end && index >= 0 && (ItemCount)index < MIDIGetNumberOfDestinations())
            result->destination = MIDIGetDestination((ItemCount)index);
    }
    if (!result->destination) goto failed;
    destination_name = endpoint_name(result->destination);
    for (i = 0; destination_name && i < MIDIGetNumberOfSources(); ++i) {
        MIDIEndpointRef endpoint = MIDIGetSource(i);
        char *name = endpoint_name(endpoint);
        bool matches = name && strcmp(name, destination_name) == 0;
        free(name);
        if (matches) { result->source = endpoint; break; }
    }
    free(destination_name);
    if (!result->source || MIDIPortConnectSource(result->input_port, result->source, NULL) != noErr) goto failed;
    *midi = result;
    return GDIGI_OK;
failed:
    gdigi_midi_close(result);
    return GDIGI_IO;
}
void gdigi_midi_close(GdigiMidi *midi)
{
    if (!midi) return;
    if (midi->input_port && midi->source) MIDIPortDisconnectSource(midi->input_port, midi->source);
    if (midi->client) MIDIClientDispose(midi->client);
    pthread_mutex_destroy(&midi->mutex);
    free(midi);
}
GdigiStatus gdigi_midi_read(GdigiMidi *midi, uint8_t *bytes, size_t capacity, size_t *received)
{
    size_t count, i;
    bool failed;
    if (!midi || !bytes || !received || !capacity) return GDIGI_INVALID;
    *received = 0;
    pthread_mutex_lock(&midi->mutex);
    failed = midi->failed;
    count = midi->count < capacity ? midi->count : capacity;
    for (i = 0; i < count; ++i) bytes[i] = midi->input[(midi->head + i) % INPUT_CAPACITY];
    midi->head = (midi->head + count) % INPUT_CAPACITY; midi->count -= count;
    pthread_mutex_unlock(&midi->mutex);
    if (failed) return GDIGI_IO;
    *received = count;
    return GDIGI_OK;
}
GdigiStatus gdigi_midi_write(GdigiMidi *midi, const uint8_t *bytes, size_t length, size_t *written)
{
    MIDIPacketList packets;
    MIDIPacket *packet;
    if (!midi || (!bytes && length) || !written) return GDIGI_INVALID;
    *written = 0;
    if (!length) return GDIGI_OK;
    if (length > 256) length = 256;
    packet = MIDIPacketListInit(&packets);
    if (!MIDIPacketListAdd(&packets, sizeof(packets), packet, 0, (ByteCount)length, bytes)) return GDIGI_IO;
    if (MIDISend(midi->output_port, midi->destination, &packets) != noErr) return GDIGI_IO;
    *written = length;
    return GDIGI_OK;
}
