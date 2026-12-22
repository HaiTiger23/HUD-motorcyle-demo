#include "app_link.h"
#include "nav_stream.h"
#include <Arduino.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <new>

namespace {
hudapps::Data* data = nullptr;
SemaphoreHandle_t lock;
std::atomic<uint32_t> revision{0}, weatherAt{0};
std::atomic<uint32_t> stateAt[8];
}

void appLinkBegin() {
    lock = xSemaphoreCreateMutex();
    void* const memory = heap_caps_malloc(sizeof(hudapps::Data), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (memory && lock) data = new (memory) hudapps::Data;
}

void appLinkReset() {
    if (!data) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    for (auto& state : data->states) state = hudapps::State{};       // lists and weather stay readable
    xSemaphoreGive(lock);
    for (auto& at : stateAt) at = 0;
    ++revision;
}

bool appLinkReceive(const uint8_t* bytes, size_t size) {
    if (!data) return false;
    uint8_t topic = 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    const auto packet = hudapps::decode(bytes, size, *data, &topic);
    const uint32_t age = data->weather.ageMinutes * 60000UL;
    xSemaphoreGive(lock);
    if (packet == hudapps::Packet::None) return false;
    const uint32_t now = millis() | 1;
    if (packet == hudapps::Packet::Weather) { weatherAt = now - age; topic = uint8_t(hudapps::Topic::Weather); }
    if (packet == hudapps::Packet::Reminders) topic = uint8_t(hudapps::Topic::Reminders);
    if (packet == hudapps::Packet::YouTube) topic = uint8_t(hudapps::Topic::YouTube);
    stateAt[topic] = now;
    ++revision;
    return true;
}

uint32_t appLinkRevision() { return revision; }
uint32_t appLinkWeatherAt() { return weatherAt; }
uint32_t appLinkStateAt(hudapps::Topic topic) { return stateAt[uint8_t(topic)]; }

void appLinkRead(hudapps::Data& out) {
    if (!data) { out = hudapps::Data{}; return; }
    xSemaphoreTake(lock, portMAX_DELAY); out = *data; xSemaphoreGive(lock);
}

hudapps::State appLinkState(hudapps::Topic topic) {
    hudapps::State state;
    if (!data) return state;
    xSemaphoreTake(lock, portMAX_DELAY); state = data->states[uint8_t(topic)]; xSemaphoreGive(lock);
    return state;
}

bool appLinkSend(hudapps::Topic topic, uint8_t action, uint8_t extra, uint32_t value) {
    uint8_t bytes[hudapps::COMMAND_SIZE];
    hudapps::command(bytes, topic, action, extra, value);
    return navStreamAppCommand(bytes, sizeof(bytes));
}
