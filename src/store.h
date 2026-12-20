#pragma once
// Named tags and settings, kept in the Cardputer's internal flash (LittleFS)
// under /uhfinv. The microSD doesn't answer while the UHF cap is fitted (the cap shares its
// pins: it holds one high and loads the shared SPI lines), so nothing here touches SD.
//
//   items.jsonl    one JSON object per line: epc, name, location, area, type,
//                  notes, contents, fields [[key, value], ...]
//   types.jsonl    one per line: name, fields (template keys)
//   places.jsonl   one per line: name (a location), areas [...]
//   items.csv      the old format; read once if items.jsonl doesn't exist yet
//   settings.txt   key=value
//
// The LittleFS partition is M5Launcher's shared "spiffs", which may also hold other
// apps' files (Meshtastic's settings). It is formatted only if completely blank (a
// fresh full flash); otherwise a failed mount keeps items in memory only, and the
// screen says so.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>

namespace store {

constexpr const char* DIR = "/uhfinv";
constexpr size_t NAME_LEN = 32, LOCATION_LEN = 24, AREA_LEN = 32, TYPE_LEN = 24;
constexpr size_t NOTES_LEN = 1000, CONTENTS_LEN = 2000;
constexpr size_t FIELD_KEY_LEN = 24, FIELD_VALUE_LEN = 120, MAX_FIELDS = 16;

struct Field {
    String key, value;
};

struct Item {
    String epc;        // uppercase hex, no separators
    String name;
    String location;   // a place the user defines (Home, Studio); audits group by it
    String area;       // somewhere within it (Shelf 3, Hall closet), user-defined per location
    String type;       // name of an entry in `types`, or ""
    String notes;      // free text, may hold newlines
    String contents;   // untagged things inside (a box's contents), one per line
    std::vector<Field> fields;
    uint32_t updated = 0;   // last change, Unix seconds UTC; 0 = unknown, STAMP_PENDING = changed
                            // while the clock wasn't set (stamped once it is)
    String by;              // device that made the last change, e.g. "Tags-1F4C"
};
constexpr uint32_t STAMP_PENDING = 1;

// An open list: the user adds, renames and retires types from the web page.
struct Type {
    String name;
    String fields;            // suggested custom field keys, comma-separated
};

// User-defined locations, each with its own areas. Items may only refer to these;
// saving an item with a new one adds it (see notePlace).
struct Place {
    String name;
    std::vector<String> areas;
};

// A saved Wi-Fi network, optionally linked to one of the locations: joining it (when the
// current location's network isn't in range) makes that the current location.
struct WifiNet {
    String ssid, pass;
    String location;              // "" = not linked
};
constexpr size_t MAX_NETWORKS = 8;

struct Settings {
    String wifiPass;              // the device's own hotspot
    std::vector<WifiNet> networks;   // saved networks, most recently joined first
    bool sound = true;
    int power = 20;               // reader output, dBm
    int antenna = -1;             // reader antenna port; -1 = module default
    int profile = 0xD1;           // RF link profile; D1 reads ~3x better than D0 here
    String hereLocation;          // the current location: new tags and audits get it
    String hereArea;              // unused (kept empty): areas change too often to preset
    int tzMinutes = 0;            // the browser's offset from UTC, for dates on the screen
};

extern Settings settings;

WifiNet* networkBySsid(const String& ssid);
// Adds or updates a saved network and moves it to the front (oldest dropped past MAX_NETWORKS).
void rememberNetwork(const String& ssid, const String& pass, const String& location);
bool forgetNetwork(const String& ssid);
extern std::vector<Item> items;
extern std::vector<Type> types;
extern std::vector<Place> places;
extern bool ready;                // LittleFS mounted
extern String deviceId;           // "Tags-1F4C", from the Wi-Fi MAC

bool begin();
bool saveSettings();
bool saveItems();
bool saveTypes();
bool savePlaces();
// Deletes every item and location; types go back to the starter set. Settings stay
// (the current location is cleared).
bool clearAll();

Item* byEpc(const String& epc);
Item& upsert(const String& epc, const String& name, const String& location);
bool remove(const String& epc);

// Time. The Cardputer has no battery clock: the time comes from NTP on home Wi-Fi
// or from a browser using the web page. now() is 0 until then.
uint32_t now();
void touch(Item& it);            // marks a change: now (or pending) and this device
// True if the two differ in anything a person entered (name, place, type, notes, contents, fields):
// saving without a change must not move the item's date.
bool differs(const Item& a, const Item& b);
size_t stampPending();           // once the clock is set; returns how many were stamped
String isoTime(uint32_t t);      // "2026-12-12T15:04:05Z", "" for 0/pending
uint32_t parseTime(const String& s);   // ISO 8601 (UTC) or Unix seconds; 0 if unreadable

Type* typeByName(const String& name);
Place* placeByName(const String& name);
// Adds the location (and the area under it) to `places` if missing. True if anything was added.
bool notePlace(const String& location, const String& area);
// True if any line of the item's contents contains `query` (case-insensitive).
bool contentsMatch(const Item& it, const String& query);
String placeText(const Item& it);           // "Studio / Shelf 3", "Studio" or "" (ASCII for the screen)
std::vector<String> locations();             // distinct, sorted, non-empty
size_t countAt(const String& location);      // "" = all items

// Adds or updates items from CSV text (epc,name[,location[,area]]); a header row is
// skipped. Returns the number of rows taken; `skipped` counts unusable ones.
// A header row naming the columns (as in items.csv: epc,name,location,area,type,contents,
// notes,fields,updated,by) is read by name; " | " in contents/notes/fields becomes a new line.
size_t importCsv(const String& text, size_t& skipped, size_t& older, size_t* same = nullptr);
String itemsCsv();

// JSON: the full-fidelity format, the same document the server side will use.
//   {"schema":"tag-n-track","version":1,"locations":[...],"types":[...],"items":[...]}
// importJson also takes a bare array of items, or JSON Lines. Merges by EPC
// (types and locations by name); keys missing from a record leave the field unchanged.
// Merging: when both sides carry a timestamp the newer record wins and an older one
// is counted in `older` and left alone; a record without one is applied (and stamped now).
// `same` counts records identical in time to ours (already up to date). With `peer`
// (merging from another Cardputer) a record without a timestamp counts as the oldest:
// it never overwrites one of ours that has a time, and it isn't stamped as new.
size_t importJson(const String& text, size_t& skipped, size_t& typesTaken, String& error, size_t& older,
                  size_t* same = nullptr, bool peer = false);
void placeJson(const Place& p, String& out);
void itemJson(const Item& it, String& out);   // appends one object
// Replaces area, type, notes, contents and fields from a details object (name and location untouched).
void setDetails(Item& it, JsonObjectConst o);
void typeJson(const Type& t, String& out);
String csvField(const String& s);
std::vector<String> splitCsv(const String& line);   // one CSV line into fields (quotes honoured)
String normEpc(const String& s);              // uppercase hex only
String clean(const String& s, size_t max);    // printable ASCII, trimmed, capped
String cleanText(const String& s, size_t max);  // the same, but keeps newlines
String shortEpc(const String& epc);           // "…5C3F6E" for lists
String newTagLabel(const String& epc);        // "New tag 5C3F6E" for tags not in the list

}  // namespace store
