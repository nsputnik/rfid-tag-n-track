#pragma once
// Web page for naming tags, importing/exporting lists and watching scans,
// served on the home network (tags.local) or the device's own hotspot.
// Runs alongside everything else; handle() is called from loop().
#include <Arduino.h>

namespace web {

// Joins a saved network (only `only`, if given; see joinSaved in web.cpp), else starts the
// device's own hotspot. hotspotOnly skips the saved networks.
bool start(const String& only = "", bool hotspotOnly = false);
void stop();
bool running();
void handle();

// True when on a saved network rather than the hotspot.
bool home();
bool homeConnected();
String homeFailReason();   // why the last home join failed ("" if it didn't)
String ssid();       // network in use: the saved network joined, or the hotspot's name
String password();   // hotspot password
String ip();
int clients();       // hotspot only

// Bumped whenever items or settings change, from either side, so the page
// re-fetches the item list.
void changed();

// Screenshots: /screen.bmp returns the last frame drawn. main supplies the pixels:
// one row of 240 pixels as RGB888 per call.
constexpr int SCREEN_W = 240, SCREEN_H = 135;
extern void (*screenRow)(int y, uint8_t* rgb);

// Set by the page's scan buttons; main applies them so the screen stays in step.
extern int requestScan;   // -1 none, 0 stop, 1 start
extern int requestSearch;          // -1 none, 0 stop, 1 start with requestSearchQuery
extern String requestSearchQuery;
extern String requestSearchEpc;   // "" = every match
extern int requestAudit;          // -1 none, 0 finish, 1 start with the fields below
extern String requestAuditLocation, requestAuditArea, requestAuditName;

}  // namespace web
