#include "apps.h"

// Apps that need HUD Connect on the iPhone: find it, its camera, YouTube.
namespace hud_ui {
using hudapps::Topic;
namespace {
constexpr uint32_t ANSWER_MS = 6000;
const char* const OPEN_PHONE = "Mở HUD Connect bản mới trên iPhone";

// ---- Find the iPhone
lv_obj_t *findButton, *findText, *findHint;
uint32_t findAskedAt = 0; int findShown = -1; bool findOn = false;

void onFind(lv_event_t*) {
    findOn = !findOn;
    const bool sent = appLinkSend(Topic::Find, findOn ? 1 : 0);
    if (!sent) findOn = false;
    findAskedAt = findOn ? millis() | 1 : 0; findShown = -1;
    if (!sent) { findShown = 9; lv_label_set_text(findHint, "Chưa kết nối iPhone"); }
}
void findOpen(lv_obj_t* page, bool) {
    findButton = box(page, 82, 4, 136, 136, 0x30D159); lv_obj_set_style_radius(findButton, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(findButton, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(findButton, onFind, LV_EVENT_CLICKED, nullptr);
    findText = label(findButton, 0, 40, 136, "", 0x000000, &hud_font_vietnamese_24);
    lv_obj_set_style_text_align(findText, LV_TEXT_ALIGN_CENTER, 0);
    findHint = centred(page, 156, "", MUTED);
    findShown = -1; findOn = false; findAskedAt = 0;
}
void findTick(uint32_t now) {
    if (findShown == 9 && !findOn) return;
    const uint32_t answered = appLinkStateAt(Topic::Find);
    const bool fresh = findAskedAt && answered && int32_t(answered - findAskedAt) >= 0;
    const auto state = appLinkState(Topic::Find);
    int view = 0;                               // 0 ready, 1 asking, 2 ringing, 3 no answer
    if (findOn) view = fresh ? (state.value ? 2 : 0) : now - findAskedAt > ANSWER_MS ? 3 : 1;
    if (findOn && fresh && !state.value) findOn = false;                // stopped on the phone
    if (view == findShown) return;
    findShown = view;
    const bool on = view == 1 || view == 2;
    lv_label_set_text(findText, on ? "Dừng\nchuông" : "Phát\nchuông");
    lv_obj_set_style_bg_color(findButton, lv_color_hex(on ? 0xFF453B : 0x30D159), 0);
    lv_label_set_text(findHint, view == 0 ? "Bấm để iPhone đổ chuông" : view == 1 ? "Đang gọi iPhone..." : view == 2 ? "iPhone đang đổ chuông" : OPEN_PHONE);
}
void findClose() { if (findOn) appLinkSend(Topic::Find, 0); findOn = false; }

// ---- Camera
constexpr size_t JPEG_MAX = 48 * 1024;
uint8_t* jpeg = nullptr; uint16_t* pixels[2] = {};
int pixelShown = 0; bool decoding = false, cameraOpen = false, fresh = false;
lv_image_dsc_t picture{};
lv_obj_t *cameraImage, *cameraText, *shutter, *timerText;
uint32_t aliveAt = 0, pictureAt = 0, openedAt = 0, savedAt = 0, frames = 0, countdownAt = 0;
uint32_t stateSeen = 0;

lv_obj_t* roundButton(lv_obj_t* page, int x, int y, int size, const char* icon, lv_event_cb_t action) {
    auto button = box(page, x, y, size, size, 0x3A3A3E); lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_bg_color(button, lv_color_hex(0x6A6A70), LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, action, LV_EVENT_CLICKED, nullptr);
    lv_obj_center(label(button, 0, 0, LV_SIZE_CONTENT, icon, 0xFFFFFF, &lv_font_montserrat_18));
    return button;
}
void cameraOpenPage(lv_obj_t* page, bool) {
    if (!jpeg) {
        jpeg = static_cast<uint8_t*>(heap_caps_malloc(JPEG_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        for (auto& buffer : pixels) buffer = static_cast<uint16_t*>(heap_caps_calloc(320 * 240, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    appFullScreen(true);
    auto black = box(page, 0, 0, 320, 240, 0x000000); lv_obj_set_style_radius(black, 0, 0);
    cameraImage = lv_image_create(page); lv_obj_set_pos(cameraImage, 0, 0); lv_obj_set_hidden(cameraImage, true);
    cameraText = label(page, 10, 82, 220, "Đang mở máy ảnh...", 0xFFFFFF);
    lv_obj_set_style_text_align(cameraText, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(cameraText, lv_color_hex(0x000000), 0); lv_obj_set_style_bg_opa(cameraText, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(cameraText, 14, 0); lv_obj_set_style_pad_ver(cameraText, 6, 0);
    roundButton(page, 6, 6, 48, LV_SYMBOL_LEFT, [](lv_event_t*) { appBack(); });
    roundButton(page, 262, 8, 52, LV_SYMBOL_REFRESH, [](lv_event_t*) { appLinkSend(Topic::Camera, 3); });
    shutter = box(page, 246, 84, 72, 72, 0xFFFFFF); lv_obj_set_style_radius(shutter, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(shutter, 5, 0); lv_obj_set_style_border_color(shutter, lv_color_hex(0x8E8E93), 0);
    lv_obj_set_style_bg_color(shutter, lv_color_hex(0xB0B0B5), LV_STATE_PRESSED);
    lv_obj_add_flag(shutter, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(shutter, [](lv_event_t*) { appLinkSend(Topic::Camera, 2); }, LV_EVENT_CLICKED, nullptr);
    auto timer = roundButton(page, 262, 180, 52, "3s", [](lv_event_t*) {
        if (!countdownAt && appLinkSend(Topic::Camera, 2, 3)) countdownAt = millis() | 1;
    });
    timerText = lv_obj_get_child(timer, 0);
    aliveAt = pictureAt = savedAt = countdownAt = 0; openedAt = millis(); fresh = false; cameraOpen = true;
    stateSeen = appLinkStateAt(Topic::Camera);
    size_t ignored; if (jpeg) navStreamTakeCamera(jpeg, JPEG_MAX, ignored);      // left from the last time
}
void cameraTick(uint32_t now) {
    if (!aliveAt || now - aliveAt > 4000) { aliveAt = now | 1; appLinkSend(Topic::Camera, 1); }   // also keeps the phone sending
    if (countdownAt) {
        const int left = 3 - int((now - countdownAt) / 1000);
        char text[8]; snprintf(text, sizeof(text), "%d", std::max(left, 1));
        setIfChanged(timerText, left > 0 ? text : "3s");
        if (left <= 0) countdownAt = 0;
    }
    if (fresh) {
        fresh = false; ++frames; pictureAt = now | 1;
        lv_image_cache_drop(&picture);
        picture.header.magic = LV_IMAGE_HEADER_MAGIC; picture.header.cf = LV_COLOR_FORMAT_RGB565;
        picture.header.w = 320; picture.header.h = 240; picture.header.stride = 640;
        picture.data = reinterpret_cast<const uint8_t*>(pixels[pixelShown]); picture.data_size = 320 * 240 * 2;
        lv_image_set_src(cameraImage, &picture); lv_obj_set_hidden(cameraImage, false); lv_obj_invalidate(cameraImage);
    }
    const auto state = appLinkState(Topic::Camera);
    const uint32_t stateAt = appLinkStateAt(Topic::Camera);
    if (stateAt != stateSeen) { stateSeen = stateAt; if (state.value == 2) savedAt = now | 1; }
    const char* text = "";
    if (savedAt && now - savedAt < 1500) text = "Đã lưu ảnh";
    else if (state.value == 3 && state.text[0]) text = state.text;
    else if (!pictureAt) text = now - openedAt < ANSWER_MS ? "Đang mở máy ảnh..." : OPEN_PHONE;
    else if (now - pictureAt > 3000) text = "Mất hình từ iPhone";
    setIfChanged(cameraText, text);
    lv_obj_set_hidden(cameraText, !text[0]);
}
void cameraClose() { cameraOpen = false; appLinkSend(Topic::Camera, 0); }

// ---- YouTube: the phone searches and plays, the HUD is the microphone and the remote control.
// State from the phone: 1 playing, 3 paused (text = title), 2 a message, 4 nothing found, 0 stopped.
uint32_t listShown = UINT32_MAX, askedAt = 0, stateShown = 0, youtubeOpenedAt = 0;
uint32_t micPressedAt = 0, micStartedAt = 0;
bool listAsked = false, listLate = false, micOn = false, micLatched = false, searching = false;
char spoken[96];
lv_obj_t *nowPlaying, *playIcon, *micButton;

void micSend() { aiVoiceStop(); micOn = micLatched = false; searching = true; askedAt = millis() | 1; }
void micCancel() { if (micOn) aiVoiceCancel(); micOn = micLatched = false; }
// Hold to talk, or tap once to start and once more to send; the same as the map's microphone.
void onMic(lv_event_t* event) {
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_PRESSED) {
        if (micOn) { micSend(); return; }
        if (!aiVoiceStart(2)) { appNotice("YouTube", "Mic chưa sẵn sàng. Kiểm tra kết nối iPhone.", 0xFF9F0B); return; }
        micOn = true; micLatched = searching = false; spoken[0] = 0; micPressedAt = micStartedAt = millis();
    } else if (code == LV_EVENT_RELEASED && micOn && !micLatched) {
        if (millis() - micPressedAt < 600) micLatched = true; else micSend();
    } else if ((code == LV_EVENT_PRESS_LOST || code == LV_EVENT_INDEV_RESET) && !micLatched) micCancel();
}
bool phonePlayer() { const auto value = appLinkState(Topic::YouTube).value; return value == 1 || value == 3; }
void onVideo(lv_event_t* event) {
    const auto& videos = appData().videos;
    const uint32_t index = uint32_t(uintptr_t(lv_event_get_user_data(event)));
    if (!appLinkSend(Topic::YouTube, 1, uint8_t(index), videos.token)) { appNotice("YouTube", "Chưa kết nối iPhone.", 0xFF9F0B); return; }
    askedAt = millis() | 1; searching = false;
}
void onTransport(lv_event_t* event) {
    const int which = int(intptr_t(lv_event_get_user_data(event)));         // 0 previous, 1 play or pause, 2 next
    if (phonePlayer()) { const uint8_t action[] = {4, 2, 3}; appLinkSend(Topic::YouTube, action[which]); }
    else phoneLinkMusicCommand(which == 0 ? PhoneMusicCommand::Previous : which == 2 ? PhoneMusicCommand::Next : playCommand());
}
void youtubeOpen(lv_obj_t* page, bool first) {
    if (first) {
        listAsked = listLate = searching = micOn = micLatched = false; youtubeOpenedAt = millis(); askedAt = 0;
        stateShown = appLinkStateAt(Topic::YouTube);
    }
    listShown = appLinkRevision();
    const auto& videos = appData().videos;
    auto list = appScroller(page, 0, 124);
    for (int i = 0; i < videos.count; ++i) {
        auto card = appCard(list, i * 46, 42, onVideo, reinterpret_cast<void*>(uintptr_t(i)));
        lv_obj_set_style_radius(card, 16, 0);
        label(card, 14, 10, 20, LV_SYMBOL_PLAY, 0xFF453B, &lv_font_montserrat_16);
        appTitle(card, 40, 8, 246, videos.items[i].title, WHITE);
    }
    if (!videos.count) {
        centred(list, 26, videos.loaded ? "Giữ mic, nói tên bài hát" : listLate ? OPEN_PHONE : "Đang lấy danh sách...", WHITE);
        if (videos.loaded) centred(list, 58, "Kết quả tìm được sẽ hiện ở đây.", MUTED, &hud_font_vietnamese_14);
    }
    nowPlaying = centred(page, 128, "", MUTED, &hud_font_vietnamese_14);
    lv_label_set_long_mode(nowPlaying, LV_LABEL_LONG_MODE_DOTS); lv_obj_set_height(nowPlaying, 20);
    micButton = iconButton(page, 0, 152, 90, LV_SYMBOL_AUDIO, [](lv_event_t*) {}, nullptr);
    lv_obj_set_height(micButton, 48); lv_obj_set_style_bg_color(micButton, lv_color_hex(0xD70015), 0);
    auto mic = lv_obj_get_child(micButton, 0); lv_label_set_text(mic, "Mic");
    lv_obj_set_style_text_font(mic, textFont, 0); lv_obj_set_style_text_color(mic, lv_color_hex(0xFFFFFF), 0); lv_obj_center(mic);
    for (auto code : {LV_EVENT_PRESSED, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST, LV_EVENT_INDEV_RESET})
        lv_obj_add_event_cb(micButton, onMic, code, nullptr);
    const char* icons[] = {LV_SYMBOL_PREV, LV_SYMBOL_PLAY, LV_SYMBOL_NEXT};
    for (int i = 0; i < 3; ++i) {
        auto button = iconButton(page, 96 + i * 69, 152, 66, icons[i], onTransport, reinterpret_cast<void*>(intptr_t(i)));
        lv_obj_set_height(button, 48);
        if (i == 1) playIcon = lv_obj_get_child(button, 0);
    }
}
void youtubeTick(uint32_t now) {
    if (!listAsked) { listAsked = true; appLinkSend(Topic::YouTube, 0); }
    if (micOn && now - micStartedAt > 10000) micSend();
    const uint32_t stateAt = appLinkStateAt(Topic::YouTube);
    const auto state = appLinkState(Topic::YouTube);
    const bool answered = askedAt && stateAt && int32_t(stateAt - askedAt) >= 0;
    const bool phone = state.value == 1 || state.value == 3;
    char line[160] = "";
    if (micOn || searching) {
        static AiVoiceView* voice = static_cast<AiVoiceView*>(heap_caps_malloc(sizeof(AiVoiceView), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (voice) { aiVoiceRead(*voice); if (voice->question[0]) strlcpy(spoken, voice->question, sizeof(spoken)); }
        if (micOn) strlcpy(line, spoken[0] ? spoken : micLatched ? "Đang nghe... bấm mic lần nữa để tìm" : "Đang nghe... nói tên bài hát", sizeof(line));
        else if (answered || now - askedAt > 25000 || (voice && !voice->busy && now - askedAt > 2000 && !spoken[0])) {
            searching = false;
            if (!answered) { askedAt = 0; appNotice("YouTube", spoken[0] ? "Chưa có kết quả. Kiểm tra mạng và HUD Connect." : "Chưa nghe rõ. Giữ mic rồi nói lại nhé.", 0xFF9F0B); }
        } else snprintf(line, sizeof(line), spoken[0] ? "Đang tìm: %s" : "Đang nhận dạng...", spoken);
    }
    if (!line[0]) {
        if (askedAt && !answered) strlcpy(line, now - askedAt < ANSWER_MS ? "Đang mở trên iPhone..." : OPEN_PHONE, sizeof(line));
        else if (state.value && state.text[0]) strlcpy(line, state.text, sizeof(line));
        else if (musicAvailable) strlcpy(line, lv_label_get_text(musicTitle), sizeof(line));
        if (askedAt && now - askedAt > 9000) askedAt = 0;
    }
    if (strcmp(lv_label_get_text(nowPlaying), line)) setFontSafeText(nowPlaying, line, true);
    setIfChanged(playIcon, (phone ? state.value == 1 : musicPlaying) ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    bgColorIfChanged(micButton, micOn ? 0xFF6961 : 0xD70015);
    const bool timeOut = !listLate && !appData().videos.loaded && now - youtubeOpenedAt > 8000;
    if (timeOut) listLate = true;
    // Redraw once, when a new list has arrived completely; never under a finger on the microphone.
    static uint8_t token = 0; static bool loaded = false;
    const auto& videos = appData().videos;
    const bool changed = videos.token != token || videos.loaded != loaded;
    if (!micOn && (timeOut || (changed && listShown != appLinkRevision() && now - stateAt > 150))) { token = videos.token; loaded = videos.loaded; appRebuild(); }
}
void youtubeClose() { micCancel(); searching = false; }
}

bool cameraShown() { return cameraOpen; }
bool cameraDecoding() { return decoding; }
uint32_t cameraFrames() { return frames; }

// The map's decoder does the work; while it is busy with a camera picture the map waits.
void cameraDecodeTick() {
    if (decoding) {
        const int state = mapDecodeState.load(std::memory_order_acquire);
        if (state != MAP_DONE && state != MAP_FAILED) return;
        decoding = false; mapDecodeState.store(MAP_IDLE, std::memory_order_relaxed);
        if (state == MAP_DONE) { pixelShown ^= 1; fresh = true; }
    }
    if (!cameraOpen || !jpeg || !pixels[0] || !pixels[1] || fresh || mapDecodeState.load(std::memory_order_acquire) != MAP_IDLE) return;
    size_t size = 0;
    if (navStreamTakeCamera(jpeg, JPEG_MAX, size)) decoding = startPictureDecode(jpeg, size, pixels[pixelShown ^ 1]);
}

#ifdef HUD_UI_TEST
void cameraTestPicture() {
    if (!pixels[0]) return;
    for (int y = 0; y < 240; ++y) for (int x = 0; x < 320; ++x) {
        const bool inside = x >= 30 && x < 210;
        pixels[pixelShown][y * 320 + x] = inside ? uint16_t((y / 8) << 11 | (x / 5) << 5 | (31 - y / 8)) : 0;
    }
    fresh = true; cameraTick(millis());
}
#endif
const App findApp{findOpen, findTick, findClose, nullptr};
const App cameraApp{cameraOpenPage, cameraTick, cameraClose, nullptr};
const App youtubeApp{youtubeOpen, youtubeTick, youtubeClose, nullptr};
}  // namespace hud_ui
