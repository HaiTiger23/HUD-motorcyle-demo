#pragma once
#include <stddef.h>
#include <stdint.h>

// Data for the apps on the HUD. The phone writes these packets to the info characteristic
// (ee43a106), the HUD sends its commands as notifications on ee43a102.
namespace hudapps {
enum class Topic : uint8_t { Find = 1, Camera = 2, Reminders = 3, YouTube = 5, Weather = 6 };

struct Hour { int8_t temperature; uint8_t rain, kind; };     // kind: Sky, +0x80 at night
enum class Sky : uint8_t { Clear, Partly, Cloud, Fog, Rain, Storm };
constexpr int HOURS_MAX = 24, LIST_MAX = 12;

struct Weather {
    uint8_t count = 0, startHour = 0;      // startHour: local hour of the first entry
    uint16_t ageMinutes = 0;               // since the start of that hour, when it was sent
    Hour hours[HOURS_MAX] = {};
    char place[48] = {};
};
struct Item { uint32_t id = 0, due = 0; uint8_t flags = 0; char title[120] = {}; };
constexpr uint8_t DUE_HAS_TIME = 1, COMPLETED = 2;
struct List { bool loaded = false; uint8_t token = 0, count = 0; Item items[LIST_MAX]; };
struct State { uint8_t value = 0; char text[96] = {}; };

enum class Packet : uint8_t { None, Weather, Reminders, YouTube, State };
struct Data { Weather weather; List reminders, videos; State states[8]; };

// Returns what the packet changed; None when it is not one of these or is malformed.
Packet decode(const uint8_t* bytes, size_t size, Data& data, uint8_t* topic = nullptr);
// 8 bytes: never 5 (image acknowledgement) or 10 (map control), which share the channel.
constexpr size_t COMMAND_SIZE = 8;
void command(uint8_t (&out)[COMMAND_SIZE], Topic topic, uint8_t action, uint8_t extra, uint32_t value);
}
