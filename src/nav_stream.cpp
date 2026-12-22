#include "nav_stream.h"
#include "hud_settings.h"
#include "ai_voice.h"
#include "app_link.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <nav_protocol.h>
#include <esp_heap_caps.h>
#include <new>
#include <atomic>
#include <algorithm>

namespace {
uint8_t* front;
uint8_t* back;
hudnav::Receiver* receiver;
SemaphoreHandle_t guard;
NimBLECharacteristic* acknowledgement;
NimBLECharacteristic* incomingChannel;
NimBLEService* navigationService;
NimBLEServer* navigationServer;
uint32_t displayedFrame = 0;
uint32_t controlSent = 0;
bool ready = false;
bool cleared = false;
std::atomic<bool> clearPending{false};
// Wallpaper: the phone sends [6] and then one 320x240 JPEG over the map transfer.
bool wallpaperNext = false, wallpaperReady = false;
uint8_t* wallpaper = nullptr;
size_t wallpaperSize = 0;
// Camera pictures come the same way after [8]; only the newest one is kept.
bool cameraNext = false, cameraReady = false;
uint8_t* camera = nullptr;
size_t cameraSize = 0;
size_t readySize = 0;
hudnav::MapMotion pendingMotion, receivingMotion;
uint32_t frames = 0, rejected = 0;
std::atomic<bool> externalGuidance{false};
std::atomic<int> speedTenths{-1};
std::atomic<uint32_t> speedAt{0};
class SpeedInput : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& peer) override {
        if (!peer.isEncrypted()) return;
        const auto value=ch->getValue();
        if (value.size()!=2) return;
        const int speed=value[0] | (uint16_t(value[1])<<8);
        if (speed>3000 && speed!=65535) return;
        speedTenths=speed==65535 ? -1 : speed; speedAt=millis();
    }
} speedInput;
portMUX_TYPE infoLock = portMUX_INITIALIZER_UNLOCKED;
TripInfo trip;
SafetyInfo safety;
uint8_t lastAlertSeq = 0;
std::atomic<uint8_t> pendingAlertTone{0};
WeatherInfo weather;
TodayDistance today;
uint32_t le32(const uint8_t* p) { return p[0] | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24; }
uint16_t le16(const uint8_t* p) { return p[0] | uint16_t(p[1])<<8; }
class InfoInput : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* ch, NimBLEConnInfo& peer) override {
        if (!peer.isEncrypted()) return;
        const auto value=ch->getValue();
        receive(value.data(),value.size());
    }
public:
    void receive(const uint8_t* b,size_t n) {
        TripInfo next;
        if (hudnav::decodeTrip(b,n,next)) {
            next.active=true; next.receivedAt=millis()|1;
            portENTER_CRITICAL(&infoLock); trip=next; portEXIT_CRITICAL(&infoLock);
        } else if (n==1 && b[0]==2) {
            portENTER_CRITICAL(&infoLock); trip=TripInfo{}; safety=SafetyInfo{}; portEXIT_CRITICAL(&infoLock);
        } else if (hudnav::SafetySummary safetyNext; hudnav::decodeSafety(b,n,safetyNext)) {
            SafetyInfo next; static_cast<hudnav::SafetySummary&>(next)=safetyNext;
            next.valid=true; next.receivedAt=millis()|1;
            bool queueTone=false;
            portENTER_CRITICAL(&infoLock);
            safety=next;
            if (safetyNext.alertTone && safetyNext.alertSeq && safetyNext.alertSeq!=lastAlertSeq) {
                lastAlertSeq=safetyNext.alertSeq; queueTone=true;
            }
            portEXIT_CRITICAL(&infoLock);
            if (queueTone) pendingAlertTone.store(safetyNext.alertTone);
        } else if (n==9 && b[0]==4) {
            TodayDistance next; next.valid=true; next.metres=le32(b+1); next.dayKey=le32(b+5);
            portENTER_CRITICAL(&infoLock); today=next; portEXIT_CRITICAL(&infoLock);
        } else if (n==12 && b[0]==3) {
            WeatherInfo next; next.valid=true;
            // Bytes 10-11: minutes since the phone fetched this forecast (0 from older apps).
            // The phone re-sends its cached copy every minute, so without the age a
            // forecast that could not be refreshed would look new forever.
            next.receivedAt=millis()-uint32_t(le16(b+10))*60000UL;
            // b[1] > 100 (the phone sends 255): the rain outlook could not be fetched.
            next.rainKnown=b[1]<=100;
            next.rainChance=next.rainKnown ? b[1] : 0; next.rainInMinutes=next.rainKnown ? le16(b+2) : 0xFFFF;
            next.tempTenths=int16_t(le16(b+4)); next.sunriseMinute=le16(b+6); next.sunsetMinute=le16(b+8);
            portENTER_CRITICAL(&infoLock); weather=next; portEXIT_CRITICAL(&infoLock);
        } else appLinkReceive(b,n);
    }
} infoInput;
class Incoming : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& peer) override {
        if (!peer.isEncrypted() || !guard) return;
        const auto& value = characteristic->getValue();
        receive({value.data(), value.size()}, peer.getConnHandle());
    }
public:
    struct Bytes {
        const uint8_t* bytes; size_t count;
        const uint8_t* data() const { return bytes; }
        size_t size() const { return count; }
        uint8_t operator[](size_t i) const { return bytes[i]; }
    };
    void receive(Bytes value, uint16_t peer) {
        xSemaphoreTake(guard, portMAX_DELAY);
        if (value.size() == 2 && value[0] == 5 && value[1] < 2) {
            externalGuidance = value[1];
            pendingMotion = {};
            xSemaphoreGive(guard); return;
        }
        if (value.size() && value[0] == 7) {
            pendingMotion = {};
            if (hudnav::decodeMapMotion(value.data(), value.size(), pendingMotion)) {
                pendingMotion.startedAt = millis();
                externalGuidance = false;
            }
            xSemaphoreGive(guard); return;
        }
        if (value.size() == 1 && value[0] == 6) {
            receiver->reset(); receiver->expect(hudnav::WALL_WIDTH, hudnav::WALL_HEIGHT);
            wallpaperNext = true; cameraNext = false;
            xSemaphoreGive(guard); return;
        }
        if (value.size() == 1 && value[0] == 8) {
            receiver->reset(); receiver->expect(hudnav::WIDTH, hudnav::HEIGHT);
            cameraNext = camera != nullptr; wallpaperNext = false;
            xSemaphoreGive(guard); return;
        }
        if (value.size() == 1 && value[0] == 4) {
            receiver->reset(); ready = false; cleared = true; clearPending.store(true);
            externalGuidance = false;
            pendingMotion = {}; receivingMotion = {};
            xSemaphoreGive(guard);
            bool wasSim = false;
            portENTER_CRITICAL(&infoLock);
            wasSim = trip.simulating;
            trip = TripInfo{};
            portEXIT_CRITICAL(&infoLock);
            if (wasSim) { speedTenths = -1; speedAt = 0; }
            return;
        }
        hudnav::Result result = hudnav::Result::Rejected;
        if (!ready) {
            if (!wallpaperNext && !cameraNext && value.size() == 13 && value[0] == 1) {
                receivingMotion = pendingMotion.frame == le32(value.data() + 1) ? pendingMotion : hudnav::MapMotion{};
                pendingMotion = {};
                receiver->expect(receivingMotion.width(), receivingMotion.height());
            }
            result = receiver->feed(value.data(), value.size());
        }
        if (result == hudnav::Result::Complete && wallpaperNext) {
            // Kept apart from map frames: copy out and let the UI save it.
            if (wallpaper) { memcpy(wallpaper, back, receiver->size()); wallpaperSize = receiver->size(); wallpaperReady = true; }
            wallpaperNext = false; receiver->reset(); receiver->expect(hudnav::WIDTH, hudnav::HEIGHT);
        } else if (result == hudnav::Result::Complete && cameraNext) {
            memcpy(camera, back, receiver->size()); cameraSize = receiver->size(); cameraReady = true;
            cameraNext = false; receiver->reset();
        } else if (result == hudnav::Result::Complete) {
            readySize = receiver->size();
            ready = true;
            ++frames;
        } else if (result == hudnav::Result::Rejected) {
            ++rejected;
            if (wallpaperNext && value.size() == 5 && value[0] == 3) { wallpaperNext = false; receiver->expect(hudnav::WIDTH, hudnav::HEIGHT); }
            if (cameraNext && value.size() == 5 && value[0] == 3) cameraNext = false;
        }
        if (value.size() == 5 && value[0] == 3) {
            const uint8_t reply[] = {uint8_t(result == hudnav::Result::Complete ? 0 : 1),
                value[1], value[2], value[3], value[4]};
            acknowledgement->setValue(reply, sizeof(reply));
            acknowledgement->notify(peer);
        }
        xSemaphoreGive(guard);
    }
} incoming;
}
bool navStreamBegin(NimBLEServer* server) {
    navigationServer = server;
    front = static_cast<uint8_t*>(heap_caps_malloc(hudnav::MAX_IMAGE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    back = static_cast<uint8_t*>(heap_caps_malloc(hudnav::MAX_IMAGE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    guard = xSemaphoreCreateMutex();
    wallpaper = static_cast<uint8_t*>(heap_caps_malloc(hudnav::MAX_IMAGE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    camera = static_cast<uint8_t*>(heap_caps_malloc(hudnav::MAX_IMAGE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    appLinkBegin();
    if (!front || !back || !guard) return false;
    receiver = new (std::nothrow) hudnav::Receiver(back, hudnav::MAX_IMAGE);
    if (!receiver) return false;
    auto service = server->createService("ee43a100-1b32-4d0f-9ab8-2248b0a01000");
    navigationService = service;
    hudSettingsAttach(service);
    aiVoiceAttach(server,service);
    auto speed=service->createCharacteristic("ee43a104-1b32-4d0f-9ab8-2248b0a01000",
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC);
    speed->setCallbacks(&speedInput);
    auto info=service->createCharacteristic("ee43a106-1b32-4d0f-9ab8-2248b0a01000",
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC);
    info->setCallbacks(&infoInput);
    auto rx = service->createCharacteristic("ee43a101-1b32-4d0f-9ab8-2248b0a01000",
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE_ENC);
    incomingChannel = rx;
    acknowledgement = service->createCharacteristic("ee43a102-1b32-4d0f-9ab8-2248b0a01000",
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC | NIMBLE_PROPERTY::NOTIFY);
    rx->setCallbacks(&incoming);
    return true;
}
void navStreamReset() {
    aiVoiceReset(); appLinkReset();
    portENTER_CRITICAL(&infoLock); safety = SafetyInfo{}; lastAlertSeq = 0; portEXIT_CRITICAL(&infoLock);
    pendingAlertTone.store(0);
    if (!guard) return;
    xSemaphoreTake(guard, portMAX_DELAY);
    receiver->reset(); receiver->expect(hudnav::WIDTH, hudnav::HEIGHT);
    wallpaperNext = cameraNext = cameraReady = false;
    ready = false;
    cleared = true;
    clearPending.store(true);
    externalGuidance = false;
    displayedFrame = 0;
    pendingMotion = {}; receivingMotion = {};
    speedTenths=-1; speedAt=0;
    xSemaphoreGive(guard);
    portENTER_CRITICAL(&infoLock); trip=TripInfo{}; portEXIT_CRITICAL(&infoLock);
}
bool navStreamHasClearPending() { return clearPending.load(); }
bool navStreamTake(const uint8_t*& bytes, size_t& size, uint32_t& frame, hudnav::MapMotion& motion) {
    if (!guard) return false;
    xSemaphoreTake(guard, portMAX_DELAY);
    if (cleared) {
        cleared = false; clearPending.store(false); bytes = nullptr; size = 0; frame = 0; motion = {};
        xSemaphoreGive(guard); return true;
    }
    if (!ready) { xSemaphoreGive(guard); return false; }
    auto previous = front; front = back; back = previous;
    bytes = front; size = readySize;
    frame = receiver->id();
    motion = receivingMotion;
    *receiver = hudnav::Receiver(back, hudnav::MAX_IMAGE);
    ready = false;
    xSemaphoreGive(guard);
    return true;
}
void navStreamPrintStatus() {
    if (!guard) return;
    xSemaphoreTake(guard, portMAX_DELAY);
    Serial.printf("Navigation stream: frames=%u; rejected=%u; pending=%u\n", frames, rejected, ready);
    Serial.printf("Navigation guidance: external=%u\n", unsigned(externalGuidance.load()));
    Serial.printf("Navigation controls: sent=%u\n", controlSent);
    Serial.printf("Navigation GATT: channels=%u; RX=%u; TX=%u\n",
                  unsigned(navigationService->getCharacteristics().size()), incomingChannel->getHandle(),
                  acknowledgement->getHandle());
    xSemaphoreGive(guard);
    TripInfo current;
    if (navStreamTrip(current)) {
        Serial.printf("Navigation trip: simulation=%u; remaining=%u; turn=%u; following=%u; gap=%u\n",
            unsigned(current.simulating), unsigned(current.remainingMetres), unsigned(current.maneuver),
            unsigned(current.followingManeuver), unsigned(current.followingMetres));
    }
}
bool navStreamExternalGuidance() { return externalGuidance.load(); }
int navStreamSpeedTenths() { return millis()-speedAt.load()>5000 ? -1 : speedTenths.load(); }
bool navStreamControl(uint8_t command, int16_t dx, int16_t dy, uint32_t frame) {
    if (!guard || !navigationServer || navigationServer->getConnectedCount()!=1 || command<1 || command>7 ||
        dx < -320 || dx > 320 || dy < -240 || dy > 240 || (command!=4 && command!=7 && (dx || dy))) return false;
    const auto peer = navigationServer->getPeerInfo(uint8_t(0));
    if (!peer.isEncrypted()) return false;
    xSemaphoreTake(guard, portMAX_DELAY);
    const uint32_t id=frame ? frame : displayedFrame;   // a drag refers to the frame it started on
    xSemaphoreGive(guard);
    const uint8_t value[] = {0x80, command, uint8_t(id), uint8_t(id>>8), uint8_t(id>>16), uint8_t(id>>24),
        uint8_t(dx), uint8_t(uint16_t(dx)>>8), uint8_t(dy), uint8_t(uint16_t(dy)>>8)};
    const bool sent=acknowledgement->notify(value,sizeof(value),peer.getConnHandle());
    if(sent) ++controlSent;
    return sent;
}
bool navStreamTrip(TripInfo& out) {
    portENTER_CRITICAL(&infoLock); out=trip; portEXIT_CRITICAL(&infoLock);
    // The phone refreshes at least every 10 s while guiding.
    if (out.active && millis()-out.receivedAt>30000) out.active=false;
    return out.active;
}
bool navStreamSafety(SafetyInfo& out) {
    portENTER_CRITICAL(&infoLock); out=safety; portEXIT_CRITICAL(&infoLock);
    if (out.valid && millis()-out.receivedAt>15000) out.valid=false;
    return out.valid;
}
uint8_t navStreamTakeAlertTone() {
    return pendingAlertTone.exchange(0);
}
bool navStreamWeather(WeatherInfo& out) {
    portENTER_CRITICAL(&infoLock); out=weather; portEXIT_CRITICAL(&infoLock);
    if (!out.valid) return false;
    const uint32_t age=millis()-out.receivedAt;
    // Keep showing the last known temperature for up to 12 h instead of "--"; only the
    // rain outlook expires after 3 h.
    if (age>12UL*3600*1000) { out.valid=false; return false; }
    if (age>3UL*3600*1000) { out.stale=true; out.rainKnown=false; out.rainChance=0; out.rainInMinutes=0xFFFF; }
    return true;
}
bool navStreamTakeWallpaper(uint8_t* out, size_t capacity, size_t& size) {
    if (!guard) return false;
    xSemaphoreTake(guard, portMAX_DELAY);
    const bool have = wallpaperReady && wallpaperSize <= capacity;
    if (have) { memcpy(out, wallpaper, wallpaperSize); size = wallpaperSize; }
    wallpaperReady = false;
    xSemaphoreGive(guard);
    return have;
}
bool navStreamTakeCamera(uint8_t* out, size_t capacity, size_t& size) {
    if (!guard) return false;
    xSemaphoreTake(guard, portMAX_DELAY);
    const bool have = cameraReady && cameraSize <= capacity;
    if (have) { memcpy(out, camera, cameraSize); size = cameraSize; }
    cameraReady = false;
    xSemaphoreGive(guard);
    return have;
}
bool navStreamAppCommand(const uint8_t* bytes, size_t size) {
    if (!acknowledgement || !navigationServer || navigationServer->getConnectedCount() != 1) return false;
    const auto peer = navigationServer->getPeerInfo(uint8_t(0));
    return peer.isEncrypted() && acknowledgement->notify(bytes, size, peer.getConnHandle());
}
bool navStreamToday(TodayDistance& out) {
    portENTER_CRITICAL(&infoLock); out=today; portEXIT_CRITICAL(&infoLock);
    return out.valid;
}
uint32_t navStreamDisplayedFrame() {
    if (!guard) return 0;
    xSemaphoreTake(guard, portMAX_DELAY);
    const uint32_t id = displayedFrame;
    xSemaphoreGive(guard);
    return id;
}
void navStreamMarkDisplayed(uint32_t frame) {
    if (!guard) return;
    xSemaphoreTake(guard, portMAX_DELAY);
    displayedFrame = frame;
    xSemaphoreGive(guard);
}
#ifdef HUD_UI_TEST
// A packet as if the phone had written it (serial test command PKT).
void navStreamTestReceive(bool map, const uint8_t* bytes, size_t size) {
    if (map) incoming.receive({bytes, size}, 0xFFFF); else infoInput.receive(bytes, size);
}
#endif
