#pragma once
#include <app_protocol.h>

// What the phone has sent for the apps. Written by the Bluetooth task, read by the UI.
void appLinkBegin();
void appLinkReset();                                    // the phone has gone
bool appLinkReceive(const uint8_t* bytes, size_t size);
uint32_t appLinkRevision();                             // changes with every accepted packet
void appLinkRead(hudapps::Data& out);
hudapps::State appLinkState(hudapps::Topic topic);
uint32_t appLinkStateAt(hudapps::Topic topic);          // millis() of its last packet, 0 = none
uint32_t appLinkWeatherAt();                            // millis() at which its first hour began
bool appLinkSend(hudapps::Topic topic, uint8_t action, uint8_t extra = 0, uint32_t value = 0);
