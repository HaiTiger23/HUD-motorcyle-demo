#include "transition.h"
#include "lcd_dma.h"
#include <Arduino.h>
#include <algorithm>
#include <esp_heap_caps.h>

namespace {
constexpr int W = 320, H = 240;
constexpr float SETTLE_RESPONSE = 0.30f;       // seconds; critically damped, like iOS
constexpr float FOLLOW_TIME = 0.012f;          // hides the steps between touch samples
constexpr float FLICK = 0.25f;                 // px/ms
constexpr int SCAN_LINES = LCD_LINES;          // 320 visible plus blanking
constexpr uint32_t LEAD_US = 7300;             // work done before the panel starts a new frame
// The panel takes a new scroll position over when it starts a frame. The command is sent just
// before the last visible line of the old one: later, the page could move one frame after the
// bar that was drawn for it, and the bar would flicker.
constexpr uint32_t SCROLL_US = 170;
constexpr uint32_t CHUNK_US = 750;             // sending CHUNK full columns
constexpr int STEP_MAX = 36;                   // columns that can be sent in one panel frame
constexpr int CHUNK = 6;                       // columns sent at once while following the panel
constexpr uint32_t refreshPeriod = LV_DEF_REFR_PERIOD;
constexpr int BAR_ROWS_MAX = 40, BLOCK = 40;   // the bar is redrawn in blocks of columns

lv_display_t* display = nullptr;
uint16_t* strips[2] = {};
size_t stripPixels = 0;
uint16_t* frames[2] = {};                      // full screens in PSRAM, panel byte order
int live = 0;                                  // frame that mirrors the LVGL tree
bool flipped = false;
bool resend = true;                            // the next refresh may not skip equal pixels

bool active = false, dragging = false, cancelling = false, captured = false;
Motion motion = Motion::NextPage;
TransitionApply applyState = nullptr;
int fromState = 0, toState = 0;
float position = 0, velocity = 0, target = 0;  // pixels exposed, px/s
int exposed = 0;                               // what the panel currently shows
bool dirty = false;
lv_area_t dirtyArea;
uint32_t scanPeriod = 12400 * SCAN_LINES / 324;                   // one panel frame; measured at start-up
uint32_t frameAt = 0;                          // when the panel starts a new frame
bool synced = false;
int barRows = 0;
bool (*showBar)(bool) = nullptr;
bool barFixed = false;                         // this transition keeps the bar in place
uint16_t* barMemory = nullptr;                 // the bar rows as they are in panel memory
uint16_t* plainBar[2] = {};                    // old and new page behind the bar's text
uint32_t edgePrepareUs = 0;                    // the same with the columns at the edge
uint32_t prepareUs = 0;                        // longest time for the first half of the bar
uint32_t lateScrolls = 0;                      // steps in which the bar may have flickered
struct Ink { uint16_t x, y, color; };
Ink* ink[2] = {};                              // the bar text of both pages, block by block
int inkCount[2][W / BLOCK] = {};
uint32_t lastStepUs = 0, startedUs = 0, captureUs = 0, worstUs = 0, steps = 0;

bool horizontal() { return motion == Motion::NextPage || motion == Motion::PreviousPage; }
int extent() { return horizontal() ? W : H; }

// The strip that is not being sent. Everything a transition sends must come from here:
// at most the other strip is still in flight. The strips change places only on sending.
int nextStrip = 0;
uint16_t* freeStrip() {
    lcdDmaWaitBelow(2);
    return strips[nextStrip];
}
void sendStrip(const lv_area_t& area) {
    lcdDmaFlush(display, &area, reinterpret_cast<uint8_t*>(strips[nextStrip]));
    nextStrip ^= 1;
}

void sendArea(const uint16_t* frame, int x1, int y1, int x2, int y2) {
    if (x1 > x2 || y1 > y2) return;
    const int width = x2 - x1 + 1;
    const int rows = std::max(1, int(stripPixels) / width);
    for (int y = y1; y <= y2; y += rows) {
        const int last = std::min(y2, y + rows - 1);
        uint16_t* const strip = freeStrip();
        uint16_t* out = strip;
        for (int row = y; row <= last; ++row, out += width)
            memcpy(out, frame + row * W + x1, width * 2);
        const lv_area_t area{x1, y, x2, last};
        sendStrip(area);
    }
}

// Screen area uncovered between two amounts. A page keeps its own columns in panel
// memory; only the scroll start decides where they appear, so no copy is ever shifted.
void sendExposed(const uint16_t* frame, int a, int b) {
    if (a >= b) return;
    const int top = barFixed ? barRows : 0;
    switch (motion) {
    case Motion::NextPage:     sendArea(frame, a, top, b - 1, H - 1); break;
    case Motion::PreviousPage: sendArea(frame, W - b, top, W - a - 1, H - 1); break;
    case Motion::RevealDown:   sendArea(frame, 0, a, W - 1, b - 1); break;
    case Motion::RevealUp:     sendArea(frame, 0, H - b, W - 1, H - a - 1); break;
    }
}

void setScroll(int amount) {
    int line = motion == Motion::NextPage ? amount : W - amount;
    if (flipped) line = W - line;
    lcdDmaScroll(uint16_t(line % W));
}

// The bar between two screen columns (within one block) for a scroll amount. The page behind
// it slides, its text does not.
void composeBar(int amount, int x, int count, uint16_t* out) {
    const bool next = motion == Motion::NextPage;
    const int column = (x + (next ? amount : W - amount)) % W, block = x / BLOCK;
    const bool fresh = next ? x >= W - amount : x < amount;
    for (int y = 0; y < barRows; ++y) memcpy(out + y * count, plainBar[fresh] + y * W + column, count * 2);
    const Ink* dots = ink[fresh] + block * BLOCK * BAR_ROWS_MAX;
    for (int i = 0; i < inkCount[fresh][block]; ++i) {
        const int at = dots[i].x - x;
        if (at >= 0 && at < count) out[dots[i].y * count + at] = dots[i].color;
    }
}

// Sends only the box that differs from the panel's memory, and that is little: most of the
// bar is plain background that looks the same wherever it is.
void drawBar(int amount, int x, int count) {
    uint16_t* const out = freeStrip();
    composeBar(amount, x, count, out);
    const int column = (x + (motion == Motion::NextPage ? amount : W - amount)) % W;
    int left = count, right = -1, top = -1, bottom = -1;
    for (int y = 0; y < barRows; ++y) {
        uint16_t* const sent = barMemory + y * W + column;
        const uint16_t* const now = out + y * count;
        int a = 0, b = count - 1;
        while (a < count && now[a] == sent[a]) ++a;
        if (a == count) continue;
        while (now[b] == sent[b]) --b;
        left = std::min(left, a); right = std::max(right, b);
        if (top < 0) top = y;
        bottom = y;
        memcpy(sent + a, now + a, (b - a + 1) * 2);
    }
    if (top < 0) return;
    const int columns = right - left + 1;
    for (int y = top; y <= bottom; ++y) memmove(out + (y - top) * columns, out + y * count + left, columns * 2);
    sendStrip({column + left, top, column + right, bottom});
}

// Goes through one half of the bar in the order the panel scans it. Columns that change ends of
// the screen are left out of the first half: sendEdge() sends them together with their page.
void drawHalfBar(int amount, bool first) {
    constexpr int BLOCKS = W / BLOCK;
    const bool next = motion == Motion::NextPage;
    const int shift = next ? amount - exposed : exposed - amount;      // where a column was before
    const int seam = next ? W - amount : amount;                       // between the two pages
    for (int block = first ? 0 : BLOCKS / 2; block < (first ? BLOCKS / 2 : BLOCKS); ++block) {
        const int left = flipped ? W - BLOCK * (block + 1) : BLOCK * block, end = left + BLOCK;
        for (int x = left; x < end;) {
            int stop = end;
            for (int cut : {seam, W - shift, -shift}) if (cut > x && cut < stop) stop = cut;
            const bool wrapped = x + shift >= W || x + shift < 0;
            if (!first || !wrapped || !synced) drawBar(amount, x, stop - x);
            x = stop;
        }
    }
}

// The columns that change ends of the screen, bar included, made ready before the race with
// the panel begins: reading them out of PSRAM column by column would be too slow for it.
// Rows the panel already has are left out.
struct Run { lv_area_t area; uint16_t* pixels; };
uint16_t* edgePixels = nullptr;                // STEP_MAX full columns, internal memory
Run* edgeRuns = nullptr;
constexpr int EDGE_RUNS_MAX = (STEP_MAX / CHUNK) * 10;
int edgeRunEnd[STEP_MAX / CHUNK] = {};         // runs of each chunk

void prepareEdge(int amount, int first, int size, const uint16_t* page, const uint16_t* known) {
    static uint16_t bar[CHUNK * BAR_ROWS_MAX];
    const int top = barFixed ? barRows : 0;
    // Row by row: whole cache lines, not one per pixel.
    static bool differs[STEP_MAX / CHUNK][H];
    const int chunks = (size + CHUNK - 1) / CHUNK;
    auto place = [&](int chunk, int& column, int& count) {
        const int done = chunk * CHUNK; count = std::min(CHUNK, size - done);
        column = flipped ? first + size - done - count : first + done;
    };
    for (int y = top; y < H; ++y) for (int chunk = 0; chunk < chunks; ++chunk) {
        int column, count; place(chunk, column, count);
        const uint16_t* const now = page + y * W + column;
        differs[chunk][y] = !known || memcmp(now, known + y * W + column, count * 2);
        memcpy(edgePixels + chunk * CHUNK * H + y * count, now, count * 2);
    }
    int runs = 0;
    for (int chunk = 0; chunk < chunks; ++chunk) {
        int column, count; place(chunk, column, count);
        uint16_t* const pixels = edgePixels + chunk * CHUNK * H;
        if (top) {
            const int done = chunk * CHUNK;
            composeBar(amount, flipped ? W - done - count : done, count, bar);
            for (int y = 0; y < top; ++y) {
                uint16_t* const has = barMemory + y * W + column;
                differs[chunk][y] = memcmp(bar + y * count, has, count * 2);
                memcpy(has, bar + y * count, count * 2);
                memcpy(pixels + y * count, bar + y * count, count * 2);
            }
        }
        for (int y = 0; y < H;) {
            if (!differs[chunk][y]) { ++y; continue; }
            int last = y;                      // equal gaps of this size cost less than a new window
            for (int row = y + 1; row < H && row - last <= 30; ++row) if (differs[chunk][row]) last = row;
            edgeRuns[runs++] = {{column, y, column + count - 1, last}, pixels + y * count};
            y = last + 1;
        }
        edgeRunEnd[chunk] = runs;
    }
}

// Lists the pixels of a page's bar that are text rather than background.
void collectInk(int page, const uint16_t* frame) {
    for (int block = 0; block < W / BLOCK; ++block) {
        Ink* const dots = ink[page] + block * BLOCK * BAR_ROWS_MAX;
        int found = 0;
        for (int y = 0; y < barRows; ++y)
            for (int x = block * BLOCK; x < (block + 1) * BLOCK; ++x)
                if (frame[y * W + x] != plainBar[page][y * W + x]) dots[found++] = {uint16_t(x), uint16_t(y), frame[y * W + x]};
        inkCount[page][block] = found;
    }
}

void waitUntil(uint32_t us) {
    // Never longer than two panel frames, whatever the target is.
    const uint32_t start = micros();
    while (int32_t(us - micros()) > 0 && micros() - start < 25000) delayMicroseconds(5);
}

// Time of the next frame start that leaves enough room to prepare it.
void findNextFrame() {
    const uint32_t asked = micros();
    const int line = lcdDmaScanLine();
    synced = line >= 0 && edgePixels && edgeRuns;
    const uint32_t now = micros();
    uint32_t next = synced ? asked + (now - asked) / 2 + scanPeriod * uint32_t(SCAN_LINES - line) / SCAN_LINES : lastStepUs + scanPeriod;
    while (int32_t(next - now) < int32_t(LEAD_US)) next += scanPeriod;
    frameAt = next;
}

#ifdef HUD_UI_TEST
int scrollLineMin = 999, scrollLineMax = 0, edgeCount = 0, edgeLate = 0; int32_t edgeWorst = -9999;
// Was a chunk of new columns complete before the panel showed its first column?
void checkEdge(int line) {
    lcdDmaWait();
    const int32_t over = int32_t(micros() - frameAt) - int32_t((LCD_BACK_PORCH + line) * scanPeriod / SCAN_LINES);
    edgeWorst = std::max(edgeWorst, over); ++edgeCount; if (over > 0) ++edgeLate;
}
#endif

void moveTo(int amount) {
    amount = std::max(0, std::min(extent(), amount));
    if (horizontal() && synced) amount = std::max(exposed - STEP_MAX, std::min(exposed + STEP_MAX, amount));
    if (amount == exposed) return;
    if (!frameAt) findNextFrame();             // finished early, outside the regular steps
    if (!horizontal()) {
        if (amount > exposed) sendExposed(frames[live], exposed, amount);
        else sendExposed(frames[live ^ 1], amount, exposed);
        exposed = amount;
        return;
    }
    // Half of the bar is drawn where the panel has already passed, the scroll changes between
    // two frames, and the other half is drawn before the panel gets there.
    const uint32_t began = micros();
    if (barFixed) drawHalfBar(amount, true);
    prepareUs = std::max(prepareUs, uint32_t(micros() - began));
    const bool grows = amount > exposed;
    const uint16_t* const page = frames[grows ? live : live ^ 1];
    const int a = std::min(exposed, amount), b = std::max(exposed, amount), size = b - a;
    const bool leftEdge = (motion == Motion::PreviousPage) == grows;
    auto lines = [](int count) { return uint32_t(count) * scanPeriod / SCAN_LINES; };
    const uint32_t shownAt = frameAt - lines(LCD_FRONT_PORCH), scrollAt = shownAt - SCROLL_US;
    auto scroll = [&] {
        lcdDmaWait();
        if (synced) waitUntil(scrollAt);
        setScroll(amount);
        if (synced && int32_t(micros() - shownAt) > 0) ++lateScrolls;
#ifdef HUD_UI_TEST
        if (synced && steps % 4 == 0) {        // where the panel really was
            const int line = lcdDmaScanLine();
            scrollLineMin = std::min(scrollLineMin, line); scrollLineMax = std::max(scrollLineMax, line);
        }
#endif
    };
    if (synced && leftEdge != flipped) {
        // These columns are the last the panel shows of this frame and the first of the next
        // one. Follow it closely: a column may change as soon as it has been shown at its old
        // place, and has to be complete before it is shown at the new one.
        const int first = motion == Motion::NextPage ? a : W - b;
        // Panel memory still holds the other page there, unless something was redrawn meanwhile.
        const uint16_t* const known = dirty ? nullptr : frames[grows ? live ^ 1 : live];
        prepareEdge(amount, first, size, page, known);
        edgePrepareUs = std::max(edgePrepareUs, uint32_t(micros() - began));
        bool scrolled = false; int run = 0;
        for (int done = 0; done < size; done += CHUNK) {
            const int count = std::min(CHUNK, size - done);
            if (!scrolled) lcdDmaWait();       // queued columns would hold the scroll command up
            uint32_t from = micros();
            if (!done) {
                const uint32_t passed = frameAt - lines(LCD_FRONT_PORCH + size - count - 1);
                if (int32_t(passed - from) > 0) from = passed;
            }
            if (!scrolled && int32_t(from + CHUNK_US - scrollAt) > 0) { scroll(); scrolled = true; }
            waitUntil(from);
            for (; run < edgeRunEnd[done / CHUNK]; ++run) {
                lcdDmaWaitBelow(2);
                lcdDmaFlush(display, &edgeRuns[run].area, reinterpret_cast<uint8_t*>(edgeRuns[run].pixels));
            }
#ifdef HUD_UI_TEST
            checkEdge(done);
#endif
        }
        if (!scrolled) scroll();
        if (barFixed) drawHalfBar(amount, false);
    } else {
        if (!synced) sendExposed(page, a, b);
        scroll();
        if (barFixed) drawHalfBar(amount, false);
        if (synced) sendExposed(page, a, b);   // the last columns the panel gets to
    }
    exposed = amount;
}

void begin(Motion next, TransitionApply apply, int from, int to) {
    transitionFinish();
    lv_refr_now(display);                      // the old frame must match the panel
    lcdDmaWait();
    motion = next; applyState = apply; fromState = from; toState = to;
    position = velocity = 0; target = 0; exposed = 0;
    cancelling = dirty = captured = false;
    active = true;                             // from here LVGL renders into frames[live] only
    startedUs = micros();
    const size_t barBytes = barRows * W * 2;
    barFixed = horizontal() && showBar && plainBar[0] && plainBar[1] && ink[0] && ink[1] && barMemory && showBar(false);
    if (barFixed) {
        memcpy(plainBar[1], frames[live], barBytes);
        memcpy(barMemory, frames[live], barBytes);
        lv_refr_now(display);
        memcpy(plainBar[0], frames[live], barBytes);
        memcpy(frames[live], plainBar[1], barBytes);
    }
    live ^= 1;
    apply(to);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(display);
    if (showBar && horizontal()) {
        memcpy(plainBar[1], frames[live], barBytes);
        if (!showBar(true)) barFixed = false;  // one of the pages covers the bar
        lv_refr_now(display);
        if (barFixed) { collectInk(0, frames[live ^ 1]); collectInk(1, frames[live]); }
    }
    captured = true;
    // Whatever changes now is drawn after the slide; drawing it at once would make it stutter.
    lv_timer_set_period(lv_display_get_refr_timer(display), 60000);
    lastStepUs = micros();
    captureUs = lastStepUs - startedUs;
    startedUs = lastStepUs; worstUs = 0; steps = 0; lateScrolls = 0;
    frameAt = 0;
}

void measureScan() {
    // Two readings 100 ms apart; the nominal period tells how many frames lie between.
    const int first = lcdDmaScanLine(); const uint32_t a = micros();
    delay(100);
    const int second = lcdDmaScanLine(); const uint32_t b = micros();
    if (first < 0 || second < 0) return;
    const float part = float(second - first) / SCAN_LINES;
    const float frames = roundf(float(b - a) / scanPeriod - part) + part;
    const float period = float(b - a) / frames;
    if (period > 10000 && period < 20000) scanPeriod = uint32_t(period);
}

void complete() {
    // The last columns in as many frames as they need.
    while (exposed != int(target)) {
        moveTo(int(target));
        frameAt = 0;
        if (exposed != int(target)) { findNextFrame(); waitUntil(frameAt - LEAD_US); }
    }
    if (cancelling) {
        lcdDmaWait();
        live ^= 1;
        active = false;
        applyState(fromState);
        lv_obj_invalidate(lv_screen_active()); // same picture; brings LVGL back in step
    } else {
        // Whatever LVGL changed after its columns had already been sent.
        if (dirty) sendArea(frames[live], dirtyArea.x1, dirtyArea.y1, dirtyArea.x2, dirtyArea.y2);
        lcdDmaWait();
        active = false;
    }
    dragging = false;
    lv_timer_set_period(lv_display_get_refr_timer(display), refreshPeriod);
    lv_timer_ready(lv_display_get_refr_timer(display));
    const uint32_t us = std::max<uint32_t>(1, micros() - startedUs);
    Serial.printf("Transition: %s; motion=%u; prepare=%ums; steps=%u in %ums (%.0f fps); worst=%.1fms; late=%u\n",
                  cancelling ? "cancelled" : "done", unsigned(motion), unsigned(captureUs / 1000), unsigned(steps),
                  unsigned(us / 1000), steps * 1e6 / us, worstUs / 1000.0, unsigned(lateScrolls));
#ifdef HUD_UI_TEST
    Serial.printf("Scroll set at panel line %d..%d of %d; half bar %u us, with edge %u us\n", scrollLineMin, scrollLineMax, SCAN_LINES, unsigned(prepareUs), unsigned(edgePrepareUs)); edgePrepareUs = 0;
    Serial.printf("New columns: %d chunks, %d shown too early, worst %d us\n", edgeCount, edgeLate, int(edgeWorst));
    edgeCount = edgeLate = 0; edgeWorst = -9999;
    prepareUs = 0;
    scrollLineMin = 999; scrollLineMax = 0;
#endif
}
}

bool transitionBegin(lv_display_t* target_, uint16_t* stripA, uint16_t* stripB, size_t pixels) {
    for (auto& frame : frames)
        frame = static_cast<uint16_t*>(heap_caps_calloc(W * H, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!frames[0] || !frames[1]) {
        for (auto& frame : frames) { heap_caps_free(frame); frame = nullptr; }
        return false;
    }
    display = target_; strips[0] = stripA; strips[1] = stripB; stripPixels = pixels;
    edgePixels = static_cast<uint16_t*>(heap_caps_malloc(STEP_MAX * H * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    edgeRuns = static_cast<Run*>(malloc(EDGE_RUNS_MAX * sizeof(Run)));
    lcdDmaScrollBegin();
    for (auto& bar : plainBar) bar = static_cast<uint16_t*>(heap_caps_malloc(W * BAR_ROWS_MAX * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    for (auto& dots : ink) dots = static_cast<Ink*>(heap_caps_malloc(W * BAR_ROWS_MAX * sizeof(Ink), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    barMemory = static_cast<uint16_t*>(heap_caps_malloc(W * BAR_ROWS_MAX * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    measureScan();
    Serial.printf("Panel frame: %u us\n", unsigned(scanPeriod));
#ifdef HUD_UI_TEST
    // The line counter has to run through the pause as well, at an even pace.
    { int top = 0, bad = 0, readings = 0; const int begin = lcdDmaScanLine(); const uint32_t t0 = micros(); int off = 0;
      while (micros() - t0 < 150000) {
          const uint32_t before = micros(); const int line = lcdDmaScanLine(); const uint32_t middle = before + (micros() - before) / 2;
          ++readings; if (line < 0) { ++bad; continue; }
          top = std::max(top, line);
          const int expected = int((begin + uint64_t(middle - t0) * SCAN_LINES / scanPeriod) % SCAN_LINES);
          int away = abs(line - expected); away = std::min(away, SCAN_LINES - away); off = std::max(off, away);
      }
      Serial.printf("Scan check: readings=%d failed=%d highest=%d of %d, at most %d lines off\n", readings, bad, top, SCAN_LINES, off); }
#endif
    lv_display_add_event_cb(display, [](lv_event_t*) { if (!active) resend = false; }, LV_EVENT_RENDER_READY, nullptr);
    // LVGL draws into the same strips that a transition sends from.
    lv_display_add_event_cb(display, [](lv_event_t*) { if (active) lcdDmaWait(); }, LV_EVENT_RENDER_START, nullptr);
    return true;
}

// While a list scrolls nearly everything changes. Comparing would only delay the transfer, so
// the next strips are sent at once and copied meanwhile.
static int sendWhole = 0;

// Sends only the part of a strip that differs from what the panel already shows.
static void flushChanged(lv_display_t* source, const lv_area_t* area, uint16_t* pixels) {
    const int width = area->x2 - area->x1 + 1, height = area->y2 - area->y1 + 1;
    int left = width, right = -1, top = -1, bottom = -1;
    for (int y = 0; y < height; ++y) {
        const uint16_t* now = pixels + y * width;
        const uint16_t* shown = frames[live] + (area->y1 + y) * W + area->x1;
        int a = 0;
        while (a < width && now[a] == shown[a]) ++a;
        if (a == width) continue;
        int b = width - 1;
        while (now[b] == shown[b]) --b;
        left = std::min(left, a); right = std::max(right, b);
        if (top < 0) top = y;
        bottom = y;
        memcpy(frames[live] + (area->y1 + y) * W + area->x1 + a, now + a, (b - a + 1) * 2);
    }
    if (top < 0) { lv_display_flush_ready(source); return; }
    if ((right - left + 1) * (bottom - top + 1) > width * height * 3 / 4 && height > 8) sendWhole = 12;
    left &= ~1; right = std::min(width - 1, right | 1);      // keep the DMA start word aligned
    const int columns = right - left + 1;
    if (columns < width) {
        for (int y = top; y <= bottom; ++y)
            memmove(pixels + (y - top) * columns, pixels + y * width + left, columns * 2);
    } else pixels += top * width;
    const lv_area_t changed{area->x1 + left, area->y1 + top, area->x1 + right, area->y1 + bottom};
    lcdDmaFlush(source, &changed, reinterpret_cast<uint8_t*>(pixels));
}

void transitionFlush(lv_display_t* source, const lv_area_t* area, uint8_t* pixels) {
    if (display && !active && !resend && !(sendWhole && sendWhole--)) {
        flushChanged(source, area, reinterpret_cast<uint16_t*>(pixels));
        return;
    }
    if (!active) lcdDmaFlush(source, area, pixels);
    // LVGL reuses the strip only after this callback returns, so copying while the DMA
    // is still sending it is safe.
    if (display) {
        const int width = area->x2 - area->x1 + 1;
        auto in = reinterpret_cast<const uint16_t*>(pixels);
        for (int y = area->y1; y <= area->y2; ++y, in += width)
            memcpy(frames[live] + y * W + area->x1, in, width * 2);
    }
    if (!active) return;
    if (captured) {
        if (!dirty) dirtyArea = *area;
        else {
            dirtyArea.x1 = std::min(dirtyArea.x1, area->x1); dirtyArea.y1 = std::min(dirtyArea.y1, area->y1);
            dirtyArea.x2 = std::max(dirtyArea.x2, area->x2); dirtyArea.y2 = std::max(dirtyArea.y2, area->y2);
        }
        dirty = true;
    }
    lv_display_flush_ready(source);
}

void transitionSetBar(int rows, bool (*show)(bool)) {
    barRows = std::min(rows, BAR_ROWS_MAX); showBar = show;
}
#ifdef HUD_UI_TEST
// Pixels on the panel that differ from what the current state should show.
int transitionErrors() {
    static uint16_t row[W];
    int errors = 0;
    lcdDmaWait();
    const bool next = motion == Motion::NextPage;
    const int amount = active ? exposed : 0;
    for (int y = 0; y < H; ++y) {
        if (!lcdDmaReadRow(y, row)) return -1;
        for (int x = 0; x < W; ++x) {
            uint16_t expected = frames[live][y * W + x];
            if (active) {
                const int column = (x + (next ? amount : W - amount)) % W;
                const bool fresh = next ? x >= W - amount : x < amount;
                const uint16_t* page = frames[fresh ? live : live ^ 1];
                expected = page[y * W + column];
                if (barFixed && y < barRows) {
                    const uint16_t behind = plainBar[fresh][y * W + x], front = page[y * W + x];
                    expected = front != behind ? front : plainBar[fresh][y * W + column];
                }
                if (row[column] != expected) ++errors;
            } else if (row[x] != expected) ++errors;
        }
    }
    return errors;
}
#endif
const uint16_t* transitionScreen() { return frames[live]; }
void transitionResend() { resend = true; }
void transitionSetFlipped(bool value) { flipped = value; }
bool transitionReady() { return display != nullptr; }
bool transitionActive() { return active; }

void transitionStart(Motion next, TransitionApply apply, int to) {
    if (!display) { apply(to); return; }
    begin(next, apply, to, to);
    dragging = false;
    target = extent();
}

void transitionDragStart(Motion next, TransitionApply apply, int from, int to) {
    if (!display) return;
    begin(next, apply, from, to);
    dragging = true;
}

void transitionDragTo(float pixels) {
    if (active && dragging) target = std::max(0.0f, std::min(float(extent()), pixels));
}

bool transitionDragEnd(float speed) {
    if (!active || !dragging) return true;
    dragging = false;
    const bool keep = speed > FLICK || (speed > -FLICK && target + speed * 150 > extent() / 2);
    velocity = speed * 1000;
    target = keep ? extent() : 0;
    cancelling = !keep;
    return keep;
}

void transitionTick() {
    if (!active) return;
    // One step per panel frame, started just early enough to be ready for it.
    if (!frameAt) findNextFrame();
    const int32_t early = int32_t(frameAt - LEAD_US - micros());
    if (early > 1500) return;
    if (early > 0) waitUntil(frameAt - LEAD_US);
    else if (early < -300) { findNextFrame(); return; }
    const uint32_t now = micros(), elapsed = now - lastStepUs;
    lastStepUs = now;
    ++steps; worstUs = std::max(worstUs, elapsed);
    const float dt = std::min(elapsed / 1e6f, 0.05f);
    if (dragging) {
        position += (target - position) * (1 - expf(-dt / FOLLOW_TIME));
        moveTo(int(lroundf(position)));
        frameAt = 0;
        return;
    }
    const float omega = 2 * PI / SETTLE_RESPONSE;
    const float offset = position - target, c = velocity + omega * offset, decay = expf(-omega * dt);
    position = target + (offset + c * dt) * decay;
    velocity = (velocity - omega * c * dt) * decay;
    const bool passed = cancelling ? position <= 1 : position >= extent() - 1;
    if (passed) complete();
    else moveTo(int(lroundf(position)));
    frameAt = 0;
}

void transitionFinish() {
    if (!active) return;
    if (dragging) { dragging = false; cancelling = false; target = extent(); }
    complete();
}
