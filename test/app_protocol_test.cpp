// c++ -std=c++17 -fsanitize=address,undefined -Ilib/app_protocol test/app_protocol_test.cpp lib/app_protocol/app_protocol.cpp
#include "app_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string>
#include <vector>
#include <random>
using namespace hudapps;
using Bytes = std::vector<uint8_t>;
static Bytes join(Bytes head, const std::string& text) { head.insert(head.end(), text.begin(), text.end()); return head; }
int main() {
    static Data d;
    auto feed = [&](const Bytes& b, uint8_t* t = nullptr) { return decode(b.data(), b.size(), d, t); };
    // Weather: two hours, the first below zero
    assert(feed(join({0x20, 2, 10, 0, 17, 0xFB, 80, 4, 21, 0, 0x80}, "Hà Nội")) == Packet::Weather);
    assert(d.weather.count == 2 && d.weather.startHour == 17 && d.weather.hours[0].temperature == -5 && d.weather.hours[1].kind == 0x80);
    assert(std::string(d.weather.place) == "Hà Nội" && d.weather.ageMinutes == 10);
    assert(feed({0x20, 2, 0, 0, 17, 1, 1, 1}) == Packet::None);          // cut short
    assert(feed({0x20, 1, 0, 0, 24, 1, 1, 1}) == Packet::None);          // no such hour
    assert(feed({0x20, 1, 0, 0, 3, 1, 101, 1}) == Packet::None);         // rain above 100 %
    assert(feed({0x20, 1, 0, 0, 3, 1, 1, 6}) == Packet::None);           // unknown sky
    // Reminders
    assert(feed(join({0x21, 7, 1, 2, 1, 4, 3, 2, 1, 0, 0, 0, 1}, "Mua dầu")) == Packet::Reminders);
    assert(feed(join({0x21, 7, 0, 2, 0, 9, 0, 0, 0, 0, 0, 0, 0}, "Nộp phạt")) == Packet::Reminders);
    assert(d.reminders.count == 2 && d.reminders.items[1].id == 0x01020304 && d.reminders.items[1].due == 0x01000000);
    assert(std::string(d.reminders.items[0].title) == "Nộp phạt" && std::string(d.reminders.items[1].title) == "Mua dầu");
    assert(feed(join({0x21, 8, 0, 1, 0, 5, 0, 0, 0, 0, 0, 0, 0}, "Mới")) == Packet::Reminders);
    assert(d.reminders.count == 1 && !d.reminders.items[1].title[0]);    // a new list replaces the old one
    assert(feed(join({0x21, 8, 1, 1, 0, 5, 0, 0, 0, 0, 0, 0, 0}, "x")) == Packet::None);
    assert(feed({0x21, 9, 0, 0}) == Packet::Reminders && d.reminders.loaded && d.reminders.count == 0);
    assert(feed({0x21, 9, 0, 13, 0, 5, 0, 0, 0, 0, 0, 0, 0, 65}) == Packet::None);
    // A long title is cut between characters
    std::string wide; for (int i = 0; i < 70; ++i) wide += "ệ";
    assert(feed(join({0x22, 1, 0, 1}, wide)) == Packet::YouTube);
    assert(std::string(d.videos.items[0].title).size() == 117);
    // State
    uint8_t topic = 0;
    assert(feed(join({0x23, 2, 3}, "Mở HUD Connect"), &topic) == Packet::State && topic == 2 && d.states[2].value == 3);
    assert(feed({0x23, 8, 0}) == Packet::None && feed({0x23, 1}) == Packet::None && feed({}) == Packet::None);
    // Packets of the other formats stay theirs
    for (uint8_t op : {1, 2, 3, 4, 5}) assert(feed({op, 0, 0, 0, 0, 0, 0, 0, 0}) == Packet::None);
    uint8_t c[COMMAND_SIZE]; command(c, Topic::Reminders, 1, 2, 0x01020304);
    assert(c[0] == 0x81 && c[1] == 3 && c[2] == 1 && c[3] == 2 && c[4] == 4 && c[7] == 1);
    std::mt19937 random(1);
    for (int i = 0; i < 300000; ++i) {
        Bytes b(random() % 60); for (auto& x : b) x = uint8_t(random());
        if (b.size()) b[0] = 0x20 + random() % 4;
        feed(b);
        assert(d.reminders.count <= LIST_MAX && d.videos.count <= LIST_MAX && d.weather.count <= HOURS_MAX);
    }
    puts("app protocol: OK");
}
