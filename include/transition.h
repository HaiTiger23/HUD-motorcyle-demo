#pragma once
#include <lvgl.h>

// Full-screen transitions at panel speed. Sending a whole 320x240 frame takes 31 ms at
// 40 MHz (80 MHz corrupts pixels on this board), so nothing here resends the screen:
// pages slide with the ILI9341's hardware scroll and sheets are revealed in place. Each
// step only transfers the columns or rows that have just been exposed.
enum class Motion : uint8_t { NextPage, PreviousPage, RevealDown, RevealUp };

// Applies a UI state (for example "show page N") to the LVGL tree.
using TransitionApply = void (*)(int);

// Needs the lcd_dma driver. The strips are LVGL's own draw buffers.
// Top rows that stay in place while pages slide (clock, battery). show() draws or hides
// them and tells whether the current page has them.
void transitionSetBar(int rows, bool (*show)(bool visible));

bool transitionBegin(lv_display_t* display, uint16_t* stripA, uint16_t* stripB, size_t stripPixels);
void transitionFlush(lv_display_t* display, const lv_area_t* area, uint8_t* pixels);
void transitionSetFlipped(bool flipped);   // HUD mounted upside down
void transitionResend();                   // panel memory no longer matches; send everything once
const uint16_t* transitionScreen();        // what the panel shows, panel byte order
#ifdef HUD_UI_TEST
int transitionErrors();                    // compares panel memory with the expected picture
#endif
bool transitionReady();
bool transitionActive();

// Runs apply(to) and animates from the old screen to the new one. Without a usable
// display it only applies the state.
void transitionStart(Motion motion, TransitionApply apply, int to);

// Finger-driven version: start, follow, release. A cancelled drag runs apply(from).
void transitionDragStart(Motion motion, TransitionApply apply, int from, int to);
void transitionDragTo(float pixels);
bool transitionDragEnd(float pixelsPerMs);  // true when the new screen stays

void transitionTick();      // once per main loop
void transitionFinish();    // jump to the end state
