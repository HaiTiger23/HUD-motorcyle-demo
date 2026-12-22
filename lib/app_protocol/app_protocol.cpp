#include "app_protocol.h"
#include <string.h>

namespace hudapps {
namespace {
uint32_t le32(const uint8_t* p) { return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

// Copies UTF-8 text, never cutting a character in half.
void copyText(char* out, size_t capacity, const uint8_t* text, size_t size) {
    size_t n = size < capacity - 1 ? size : capacity - 1;
    if (n < size) while (n && (text[n] & 0xC0) == 0x80) --n;
    memcpy(out, text, n); out[n] = 0;
}

// token, index, count, then the entry itself. count 0 empties the list.
Item* listEntry(const uint8_t* b, List& list) {
    const uint8_t token = b[1], index = b[2], count = b[3];
    if (count > LIST_MAX || (count && index >= count)) return nullptr;
    if (list.token != token || !list.loaded || list.count != count) { list = List{}; list.token = token; }
    list.loaded = true; list.count = count;
    return &list.items[count ? index : 0];
}
}

Packet decode(const uint8_t* b, size_t n, Data& data, uint8_t* topic) {
    if (!b || !n) return Packet::None;
    if (b[0] == 0x20 && n >= 5) {
        const uint8_t count = b[1]; const size_t used = 5 + size_t(count) * 3;
        if (!count || count > HOURS_MAX || b[4] > 23 || n < used || memchr(b + used, 0, n - used)) return Packet::None;
        Weather next; next.count = count; next.ageMinutes = b[2] | uint16_t(b[3]) << 8; next.startHour = b[4];
        for (int i = 0; i < count; ++i) {
            const uint8_t* h = b + 5 + i * 3;
            if (h[1] > 100 || (h[2] & 0x7F) > uint8_t(Sky::Storm)) return Packet::None;
            next.hours[i] = {int8_t(h[0]), h[1], h[2]};
        }
        copyText(next.place, sizeof(next.place), b + used, n - used);
        data.weather = next;
        return Packet::Weather;
    }
    if (b[0] == 0x21 && n >= 4) {
        const bool empty = b[3] == 0;
        if (!empty && (n < 14 || memchr(b + 13, 0, n - 13))) return Packet::None;
        Item* const item = listEntry(b, data.reminders);
        if (!item) return Packet::None;
        if (!empty) {
            item->flags = b[4]; item->id = le32(b + 5); item->due = le32(b + 9);
            copyText(item->title, sizeof(item->title), b + 13, n - 13);
        }
        return Packet::Reminders;
    }
    if (b[0] == 0x22 && n >= 4) {
        const bool empty = b[3] == 0;
        if (!empty && (n < 5 || memchr(b + 4, 0, n - 4))) return Packet::None;
        Item* const item = listEntry(b, data.videos);
        if (!item) return Packet::None;
        if (!empty) { item->id = b[2]; copyText(item->title, sizeof(item->title), b + 4, n - 4); }
        return Packet::YouTube;
    }
    if (b[0] == 0x23 && n >= 3 && b[1] < 8 && !memchr(b + 3, 0, n - 3)) {
        State& state = data.states[b[1]];
        state.value = b[2]; copyText(state.text, sizeof(state.text), b + 3, n - 3);
        if (topic) *topic = b[1];
        return Packet::State;
    }
    return Packet::None;
}

void command(uint8_t (&out)[COMMAND_SIZE], Topic topic, uint8_t action, uint8_t extra, uint32_t value) {
    out[0] = 0x81; out[1] = uint8_t(topic); out[2] = action; out[3] = extra;
    for (int i = 0; i < 4; ++i) out[4 + i] = uint8_t(value >> (8 * i));
}
}
