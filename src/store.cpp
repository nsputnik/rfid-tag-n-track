#include "store.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include "textstream.h"
#include <esp_mac.h>
#include <esp_partition.h>
#include <sys/time.h>
#include <time.h>
#include <algorithm>

namespace store {

Settings settings;
std::vector<Item> items;
std::vector<Type> types;
std::vector<Place> places;
bool ready = false;
String deviceId;

namespace {

const String P_ITEMS = String(DIR) + "/items.jsonl";
const String P_TYPES = String(DIR) + "/types.jsonl";
const String P_PLACES = String(DIR) + "/places.jsonl";
const String P_OLD_CSV = String(DIR) + "/items.csv";
const String P_SETTINGS = String(DIR) + "/settings.txt";

std::vector<String> csvSplit(const String& line)
{
    std::vector<String> out;
    String cur;
    bool inQuotes = false;
    for (size_t i = 0; i < line.length(); ++i) {
        char c = line[i];
        if (inQuotes) {
            if (c == '"' && i + 1 < line.length() && line[i + 1] == '"') { cur += '"'; ++i; }
            else if (c == '"') inQuotes = false;
            else cur += c;
        } else if (c == '"') inQuotes = true;
        else if (c == ',' || c == ';' || c == '\t') { out.push_back(cur); cur = ""; }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

// Write to a temp file, then swap it in, so a power cut mid-save leaves either
// the old file or the new one rather than half of one.
bool replaceFile(const String& path, const String& body)
{
    if (!ready) return false;
    String tmp = path + ".tmp";
    File f = LittleFS.open(tmp, FILE_WRITE);
    if (!f) return false;
    size_t n = f.print(body);
    f.close();
    if (n != body.length()) { LittleFS.remove(tmp); return false; }
    LittleFS.remove(path);
    return LittleFS.rename(tmp, path);
}

// The same, for files written a record at a time so the whole body never sits in RAM.
template <typename Fn>
bool replaceFileWith(const String& path, Fn write)
{
    if (!ready) return false;
    String tmp = path + ".tmp";
    File f = LittleFS.open(tmp, FILE_WRITE);
    if (!f) return false;
    bool ok = write(f);
    f.close();
    if (!ok) { LittleFS.remove(tmp); return false; }
    LittleFS.remove(path);
    return LittleFS.rename(tmp, path);
}

String str(JsonVariantConst v) { return v.is<const char*>() ? String(v.as<const char*>()) : String(); }

// Fills `it` from a JSON object; with `merge`, keys that are absent leave fields alone.
void itemFrom(JsonObjectConst o, Item& it, bool merge)
{
    if (!merge || o["name"].is<const char*>()) it.name = clean(str(o["name"]), NAME_LEN);
    if (!merge || o["location"].is<const char*>()) it.location = clean(str(o["location"]), LOCATION_LEN);
    if (!merge || o["type"].is<const char*>()) it.type = clean(str(o["type"]), TYPE_LEN);
    if (!merge || o["area"].is<const char*>()) it.area = clean(str(o["area"]), AREA_LEN);
    if (!merge || o["notes"].is<const char*>()) it.notes = cleanText(str(o["notes"]), NOTES_LEN);
    if (!merge || !o["updated"].isNull())
        it.updated = o["updated"].is<const char*>() ? parseTime(str(o["updated"])) : o["updated"].as<uint32_t>();
    if (!merge || o["by"].is<const char*>()) it.by = clean(str(o["by"]), 24);
    if (!merge || !o["contents"].isNull()) {
        // A string with newlines, or an array of lines.
        String c;
        if (o["contents"].is<JsonArrayConst>()) {
            for (JsonVariantConst l : o["contents"].as<JsonArrayConst>()) { if (c.length()) c += '\n'; c += str(l); }
        } else c = str(o["contents"]);
        it.contents = cleanText(c, CONTENTS_LEN);
    }
    if (!merge || !o["fields"].isNull()) {
        it.fields.clear();
        auto add = [&](const String& k, const String& v) {
            String key = clean(k, FIELD_KEY_LEN);
            if (key.length() && it.fields.size() < MAX_FIELDS) it.fields.push_back({key, cleanText(v, FIELD_VALUE_LEN)});
        };
        if (o["fields"].is<JsonArrayConst>()) {
            for (JsonVariantConst f : o["fields"].as<JsonArrayConst>()) {
                if (f.is<JsonArrayConst>()) add(str(f[0]), str(f[1]));
                else if (f.is<JsonObjectConst>()) add(str(f["key"]), str(f["value"]));
            }
        } else if (o["fields"].is<JsonObjectConst>()) {
            for (JsonPairConst kv : o["fields"].as<JsonObjectConst>()) add(kv.key().c_str(), str(kv.value()));
        }
    }
}

void typeFrom(JsonObjectConst o, Type& t)
{
    t.name = clean(str(o["name"]), TYPE_LEN);
    if (o["fields"].is<JsonArrayConst>()) {
        String f;
        for (JsonVariantConst k : o["fields"].as<JsonArrayConst>()) { if (f.length()) f += ", "; f += clean(str(k), FIELD_KEY_LEN); }
        t.fields = f;
    } else t.fields = clean(str(o["fields"]), 200);
}

void starterTypes()
{
    types = {{"Box", "Size, Label"},
             {"Bin", "Size, Color"},
             {"Case", "Make, Model, Color"},
             {"Equipment", "Make, Model, Serial"}};
}

void placeFrom(JsonObjectConst o, Place& p)
{
    p.name = clean(str(o["name"]), LOCATION_LEN);
    p.areas.clear();
    for (JsonVariantConst a : o["areas"].as<JsonArrayConst>()) {
        String area = clean(str(a), AREA_LEN);
        bool dup = false;
        for (const auto& x : p.areas) dup |= x.equalsIgnoreCase(area);
        if (area.length() && !dup) p.areas.push_back(area);
    }
}

void loadSettings()
{
    File f = LittleFS.open(P_SETTINGS, FILE_READ);
    if (!f) return;
    bool netLines = false;
    String homeSsid, homePass;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        line.replace("\r", "");   // no trim: Wi-Fi passwords may start or end with spaces
        int eq = line.indexOf('=');
        if (eq <= 0) continue;
        String k = line.substring(0, eq), v = line.substring(eq + 1);
        if (k == "wifi_pass") settings.wifiPass = v;
        else if (k == "net_ssid") { netLines = true; if (v.length()) settings.networks.push_back({v, "", ""}); }
        else if (k == "net_pass") { if (!settings.networks.empty()) settings.networks.back().pass = v; }
        else if (k == "net_location") { if (!settings.networks.empty()) settings.networks.back().location = v; }
        else if (k == "home_ssid") homeSsid = v;   // 1.0.0's single network
        else if (k == "home_pass") homePass = v;
        else if (k == "sound") settings.sound = v != "0";
        else if (k == "power") settings.power = constrain(v.toInt(), 5, 20);
        else if (k == "antenna") settings.antenna = v.toInt();
        else if (k == "profile") settings.profile = v.toInt();
        else if (k == "here_location") settings.hereLocation = v;
        else if (k == "here_area") settings.hereArea = v;
        else if (k == "tz_minutes") settings.tzMinutes = v.toInt();
    }
    f.close();
    // Upgrading from 1.0.0: its one home network becomes the first saved one, unlinked.
    if (!netLines && homeSsid.length()) settings.networks.push_back({homeSsid, homePass, ""});
    while (settings.networks.size() > MAX_NETWORKS) settings.networks.pop_back();
}

void loadItems()
{
    items.clear();
    File f = LittleFS.open(P_ITEMS, FILE_READ);
    if (!f) {
        // First start after the upgrade: read the old CSV (kept as it was) and convert.
        File old = LittleFS.open(P_OLD_CSV, FILE_READ);
        if (!old) return;
        String text = old.readString();
        old.close();
        size_t skipped, older;
        if (importCsv(text, skipped, older)) saveItems();
        return;
    }
    JsonDocument doc;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        if (line.length() < 2) continue;
        if (deserializeJson(doc, line) || !doc["epc"].is<const char*>()) continue;
        Item it;
        it.epc = normEpc(str(doc["epc"]));
        if (!it.epc.length()) continue;
        itemFrom(doc.as<JsonObjectConst>(), it, false);
        items.push_back(it);
    }
    f.close();
}

void loadPlaces()
{
    places.clear();
    File f = LittleFS.open(P_PLACES, FILE_READ);
    bool existed = (bool)f;
    if (f) {
        JsonDocument doc;
        while (f.available()) {
            String line = f.readStringUntil('\n');
            if (line.length() < 2 || deserializeJson(doc, line)) continue;
            Place p;
            placeFrom(doc.as<JsonObjectConst>(), p);
            if (p.name.length() && !placeByName(p.name)) places.push_back(p);
        }
        f.close();
    }
    // Locations already used by items (from before this list existed) join it.
    bool added = false;
    for (const auto& it : items) added |= notePlace(it.location, it.area);
    if (added || !existed) savePlaces();
}

void loadTypes()
{
    types.clear();
    File f = LittleFS.open(P_TYPES, FILE_READ);
    if (!f) { starterTypes(); saveTypes(); return; }
    JsonDocument doc;
    while (f.available()) {
        String line = f.readStringUntil('\n');
        if (line.length() < 2 || deserializeJson(doc, line)) continue;
        Type t;
        typeFrom(doc.as<JsonObjectConst>(), t);
        if (t.name.length() && !typeByName(t.name)) types.push_back(t);
    }
    f.close();
}

}  // namespace

std::vector<String> splitCsv(const String& line) { return csvSplit(line); }

namespace {
// True if the "spiffs" partition holds nothing at all (erased flash), as after a
// fresh full flash. Only then is formatting it safe: when installed from M5Launcher
// the partition is shared, and another app's files may be in it.
bool partitionBlank()
{
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "spiffs");
    if (!p) return false;
    static uint8_t buf[1024];
    for (size_t off = 0; off < p->size; off += sizeof buf) {
        if (esp_partition_read(p, off, buf, sizeof buf) != ESP_OK) return false;
        for (uint8_t b : buf) if (b != 0xFF) return false;
    }
    return true;
}
}  // namespace

bool clearAll()
{
    items.clear();
    places.clear();
    types.clear();
    starterTypes();
    settings.hereLocation = settings.hereArea = "";
    if (ready) LittleFS.remove(P_OLD_CSV);   // so the old list isn't migrated back in
    return saveItems() & savePlaces() & saveTypes() & saveSettings();
}

bool begin()
{
    // Label "spiffs" in whatever partition table is running: Launcher's when
    // installed from it. A failed mount is formatted only if the partition is blank.
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    char id[16];
    snprintf(id, sizeof id, "Tags-%02X%02X", mac[4], mac[5]);
    deviceId = id;
    ready = LittleFS.begin(false, "/littlefs", 10, "spiffs");
    if (!ready && partitionBlank()) {
        Serial.println("[store] spiffs partition is blank: formatting it for LittleFS");
        ready = LittleFS.begin(true, "/littlefs", 10, "spiffs");
    }
    if (ready) {
        if (!LittleFS.exists(DIR)) LittleFS.mkdir(DIR);
        loadSettings();
        loadTypes();
        loadItems();
        loadPlaces();
    }
    if (!settings.wifiPass.length()) {
        char buf[9];
        snprintf(buf, sizeof buf, "%08lu", (unsigned long)(esp_random() % 100000000UL));
        settings.wifiPass = buf;
        saveSettings();
    }
    return ready;
}

bool saveSettings()
{
    String s;
    s += "wifi_pass=" + settings.wifiPass + "\n";
    for (const auto& n : settings.networks) {
        s += "net_ssid=" + n.ssid + "\n";
        s += "net_pass=" + n.pass + "\n";
        s += "net_location=" + n.location + "\n";
    }
    // Also the most recent one in 1.0.0's keys, so going back to 1.0.0 keeps a network.
    s += "home_ssid=" + (settings.networks.empty() ? String() : settings.networks[0].ssid) + "\n";
    s += "home_pass=" + (settings.networks.empty() ? String() : settings.networks[0].pass) + "\n";
    s += "sound=" + String(settings.sound ? 1 : 0) + "\n";
    s += "power=" + String(settings.power) + "\n";
    s += "antenna=" + String(settings.antenna) + "\n";
    s += "profile=" + String(settings.profile) + "\n";
    s += "here_location=" + settings.hereLocation + "\n";
    s += "here_area=" + settings.hereArea + "\n";
    s += "tz_minutes=" + String(settings.tzMinutes) + "\n";
    return replaceFile(P_SETTINGS, s);
}

WifiNet* networkBySsid(const String& ssid)
{
    for (auto& n : settings.networks) if (n.ssid == ssid) return &n;
    return nullptr;
}

void rememberNetwork(const String& ssid, const String& pass, const String& location)
{
    forgetNetwork(ssid);
    settings.networks.insert(settings.networks.begin(), {ssid, pass, location});
    while (settings.networks.size() > MAX_NETWORKS) settings.networks.pop_back();
}

bool forgetNetwork(const String& ssid)
{
    auto& v = settings.networks;
    for (auto i = v.begin(); i != v.end(); ++i)
        if (i->ssid == ssid) { v.erase(i); return true; }
    return false;
}

String itemsCsv()
{
    // Spreadsheet export: one row per item, newlines flattened. JSON is the lossless format.
    auto flat = [](String v) { v.replace("\r", ""); v.replace("\n", " | "); return csvField(v); };
    String s = "epc,name,location,area,type,contents,notes,fields,updated,by\n";
    for (const auto& it : items) {
        String f;
        for (const auto& kv : it.fields) { if (f.length()) f += " | "; f += kv.key + ": " + kv.value; }
        s += it.epc + "," + csvField(it.name) + "," + csvField(it.location) + "," + csvField(it.area) + "," +
             csvField(it.type) + "," + flat(it.contents) + "," + flat(it.notes) + "," + flat(f) + "," +
             isoTime(it.updated) + "," + csvField(it.by) + "\n";
    }
    return s;
}

void setDetails(Item& it, JsonObjectConst o)
{
    String name = it.name, location = it.location;   // set by upsert
    itemFrom(o, it, false);
    it.name = name;
    it.location = location;
}

void itemJson(const Item& it, String& out)
{
    JsonDocument d;
    d["epc"] = it.epc;
    d["name"] = it.name;
    d["location"] = it.location;
    if (it.type.length()) d["type"] = it.type;
    if (it.area.length()) d["area"] = it.area;
    if (it.notes.length()) d["notes"] = it.notes;
    if (it.contents.length()) d["contents"] = it.contents;
    if (it.updated > STAMP_PENDING) d["updated"] = isoTime(it.updated);
    else if (it.updated == STAMP_PENDING) d["updated"] = it.updated;   // kept across reboots until stamped
    if (it.by.length()) d["by"] = it.by;
    if (!it.fields.empty()) {
        JsonArray a = d["fields"].to<JsonArray>();
        for (const auto& kv : it.fields) { JsonArray p = a.add<JsonArray>(); p.add(kv.key); p.add(kv.value); }
    }
    String one;
    serializeJson(d, one);   // serializeJson replaces a String's contents, so append by hand
    out += one;
}

void typeJson(const Type& t, String& out)
{
    JsonDocument d;
    d["name"] = t.name;
    JsonArray a = d["fields"].to<JsonArray>();
    int start = 0;
    while (start <= (int)t.fields.length()) {
        int c = t.fields.indexOf(',', start);
        if (c < 0) c = t.fields.length();
        String k = t.fields.substring(start, c);
        k.trim();
        if (k.length()) a.add(k);
        start = c + 1;
    }
    String one;
    serializeJson(d, one);   // serializeJson replaces a String's contents, so append by hand
    out += one;
}

bool saveItems()
{
    return replaceFileWith(P_ITEMS, [](File& f) {
        String line;
        for (const auto& it : items) {
            line = "";
            itemJson(it, line);
            line += '\n';
            if (f.print(line) != line.length()) return false;
        }
        return true;
    });
}

void placeJson(const Place& p, String& out)
{
    JsonDocument d;
    d["name"] = p.name;
    JsonArray a = d["areas"].to<JsonArray>();
    for (const auto& x : p.areas) a.add(x);
    String one;
    serializeJson(d, one);
    out += one;
}

bool savePlaces()
{
    return replaceFileWith(P_PLACES, [](File& f) {
        String line;
        for (const auto& p : places) {
            line = "";
            placeJson(p, line);
            line += '\n';
            if (f.print(line) != line.length()) return false;
        }
        return true;
    });
}

bool saveTypes()
{
    return replaceFileWith(P_TYPES, [](File& f) {
        String line;
        for (const auto& t : types) {
            line = "";
            typeJson(t, line);
            line += '\n';
            if (f.print(line) != line.length()) return false;
        }
        return true;
    });
}

Item* byEpc(const String& epc)
{
    String e = normEpc(epc);
    for (auto& it : items) if (it.epc == e) return &it;
    return nullptr;
}

Item& upsert(const String& epc, const String& name, const String& location)
{
    String e = normEpc(epc);
    Item* it = byEpc(e);
    if (!it) {
        items.push_back(Item{});
        it = &items.back();
        it->epc = e;
    }
    it->name = clean(name, NAME_LEN);
    it->location = clean(location, LOCATION_LEN);
    return *it;
}

bool remove(const String& epc)
{
    String e = normEpc(epc);
    auto it = std::find_if(items.begin(), items.end(), [&](const Item& i) { return i.epc == e; });
    if (it == items.end()) return false;
    items.erase(it);
    return true;
}

Type* typeByName(const String& name)
{
    for (auto& t : types) if (t.name.equalsIgnoreCase(name)) return &t;
    return nullptr;
}

uint32_t now()
{
    time_t t = time(nullptr);
    return t > 1700000000 ? (uint32_t)t : 0;   // before late 2023 = never set
}

bool differs(const Item& a, const Item& b)
{
    if (a.name != b.name || a.location != b.location || a.area != b.area || a.type != b.type ||
        a.notes != b.notes || a.contents != b.contents || a.fields.size() != b.fields.size())
        return true;
    for (size_t i = 0; i < a.fields.size(); ++i)
        if (a.fields[i].key != b.fields[i].key || a.fields[i].value != b.fields[i].value) return true;
    return false;
}

void touch(Item& it)
{
    uint32_t t = now();
    it.updated = t ? t : STAMP_PENDING;
    it.by = deviceId;
}

size_t stampPending()
{
    uint32_t t = now();
    if (!t) return 0;
    size_t n = 0;
    for (auto& it : items) if (it.updated == STAMP_PENDING) { it.updated = t; n++; }
    return n;
}

String isoTime(uint32_t t)
{
    if (t <= STAMP_PENDING) return "";
    time_t tt = t;
    struct tm g;
    gmtime_r(&tt, &g);
    char buf[24];
    strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &g);
    return buf;
}

uint32_t parseTime(const String& s)
{
    String v = s;
    v.trim();
    if (!v.length()) return 0;
    int y, mo, d, h = 0, mi = 0, se = 0;
    if (sscanf(v.c_str(), "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) >= 3 ||
        sscanf(v.c_str(), "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &se) >= 3) {
        // Days from the civil date (UTC), Howard Hinnant's algorithm.
        y -= mo <= 2;
        long era = (y >= 0 ? y : y - 399) / 400;
        unsigned yoe = (unsigned)(y - era * 400);
        unsigned doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        long days = era * 146097 + (long)doe - 719468;
        long t = days * 86400L + h * 3600L + mi * 60L + se;
        return t > 0 ? (uint32_t)t : 0;
    }
    long n = v.toInt();
    return n > 0 ? (uint32_t)n : 0;
}

Place* placeByName(const String& name)
{
    for (auto& p : places) if (p.name.equalsIgnoreCase(name)) return &p;
    return nullptr;
}

bool notePlace(const String& location, const String& area)
{
    if (!location.length()) return false;
    bool added = false;
    Place* p = placeByName(location);
    if (!p) { places.push_back({location, {}}); p = &places.back(); added = true; }
    if (area.length()) {
        bool have = false;
        for (const auto& a : p->areas) have |= a.equalsIgnoreCase(area);
        if (!have) { p->areas.push_back(area); added = true; }
    }
    return added;
}

bool contentsMatch(const Item& it, const String& query)
{
    String q = query;
    q.trim();
    q.toLowerCase();
    if (!q.length() || !it.contents.length()) return false;
    String c = it.contents;
    c.toLowerCase();
    return c.indexOf(q) >= 0 && [&] {
        // Per line, so a query never matches across a line break.
        int start = 0;
        while (start <= (int)c.length()) {
            int nl = c.indexOf('\n', start);
            if (nl < 0) nl = c.length();
            if (c.substring(start, nl).indexOf(q) >= 0) return true;
            start = nl + 1;
        }
        return false;
    }();
}

String placeText(const Item& it)
{
    if (!it.location.length()) return it.area;
    return it.area.length() ? it.location + " / " + it.area : it.location;
}

size_t importJson(const String& text, size_t& skipped, size_t& typesTaken, String& error, size_t& older, size_t* same,
                  bool peer)
{
    size_t taken = 0;
    skipped = typesTaken = older = 0;
    error = "";
    TextStream in(text.c_str(), text.length());
    JsonDocument doc;

    // Reads the array at the stream position one element at a time.
    auto eachInArray = [&](auto fn) {
        in.skipSpace();
        if (in.read() != '[') return false;
        for (;;) {
            in.skipSpace(",");
            if (in.peek() == ']' || in.peek() < 0) { in.read(); return true; }
            DeserializationError e = deserializeJson(doc, in);
            if (e) { error = String("JSON error: ") + e.c_str(); return false; }
            fn(doc.as<JsonObjectConst>());
        }
    };
    auto takeItem = [&](JsonObjectConst o) {
        String epc = normEpc(str(o["epc"]));
        if (epc.length() < 4 || (epc.length() & 1)) { skipped++; return; }
        Item* it = byEpc(epc);
        bool isNew = !it;
        uint32_t theirs = o["updated"].is<const char*>() ? parseTime(str(o["updated"])) : o["updated"].as<uint32_t>();
        if (theirs <= STAMP_PENDING) theirs = 0;
        // Both stamped: the newer one wins; the same time means the same version.
        if (peer && !isNew && !theirs && it->updated) { older++; return; }
        if (!isNew && theirs && it->updated > STAMP_PENDING && theirs <= it->updated) {
            if (theirs < it->updated) older++;
            else if (same) (*same)++;
            return;
        }
        if (isNew) { items.push_back(Item{}); it = &items.back(); it->epc = epc; }
        Item before = *it;
        itemFrom(o, *it, !isNew);
        if (!it->name.length()) {
            if (isNew) items.pop_back(); else *it = before;
            skipped++;
            return;
        }
        if (theirs) { it->updated = theirs; it->by = clean(str(o["by"]), 24); }
        else if (peer) { it->updated = 0; it->by = clean(str(o["by"]), 24); }   // unknown stays unknown
        else touch(*it);   // a file without timestamps: a change made now, here
        notePlace(it->location, it->area);
        taken++;
    };
    auto takeType = [&](JsonObjectConst o) {
        Type t;
        typeFrom(o, t);
        if (!t.name.length()) return;
        if (Type* old = typeByName(t.name)) *old = t; else types.push_back(t);
        typesTaken++;
    };
    auto takePlace = [&](JsonObjectConst o) {
        Place p;
        placeFrom(o, p);
        if (!p.name.length()) return;
        for (const auto& a : p.areas) notePlace(p.name, a);
        notePlace(p.name, "");
    };
    // Finds `"key"` at the top level of an object and leaves the stream after its colon.
    auto findKey = [&](const char* key) {
        String k = String("\"") + key + "\"";
        int at = text.indexOf(k);
        if (at < 0) return false;
        int colon = text.indexOf(':', at + k.length());
        if (colon < 0) return false;
        in.seek(colon + 1);
        return true;
    };

    in.skipSpace();
    int first = in.peek();
    if (first == '[') {
        eachInArray(takeItem);
    } else if (first == '{' && (text.indexOf("\"items\"") >= 0 || text.indexOf("\"types\"") >= 0 ||
                                text.indexOf("\"locations\"") >= 0)) {
        // A whole export document: locations, types, then items.
        if (findKey("locations")) eachInArray(takePlace);
        if (!error.length() && findKey("types")) eachInArray(takeType);
        if (!error.length() && findKey("items")) eachInArray(takeItem);
    } else if (first == '{') {
        // JSON Lines (or a single object).
        while (in.available()) {
            in.skipSpace();
            if (!in.available()) break;
            DeserializationError e = deserializeJson(doc, in);
            if (e) { error = String("JSON error: ") + e.c_str(); break; }
            takeItem(doc.as<JsonObjectConst>());
        }
    } else {
        error = "That isn't JSON";
    }
    return taken;
}

std::vector<String> locations()
{
    std::vector<String> out;
    for (const auto& p : places) out.push_back(p.name);
    std::sort(out.begin(), out.end(), [](const String& a, const String& b) { return a.compareTo(b) < 0; });
    return out;
}

size_t countAt(const String& location)
{
    if (!location.length()) return items.size();
    size_t n = 0;
    for (const auto& it : items) n += it.location == location;
    return n;
}

size_t importCsv(const String& text, size_t& skipped, size_t& older, size_t* same)
{
    size_t taken = 0;
    skipped = older = 0;
    int start = 0;
    bool first = true;
    // Column positions; the defaults are the old epc,name,location,area layout.
    int cEpc = 0, cName = 1, cLoc = 2, cArea = 3, cType = -1, cContents = -1, cNotes = -1, cFields = -1, cUpdated = -1, cBy = -1;
    auto unflat = [](String v) { v.replace(" | ", "\n"); return v; };
    while (start < (int)text.length()) {
        int nl = text.indexOf('\n', start);
        if (nl < 0) nl = text.length();
        String line = text.substring(start, nl);
        start = nl + 1;
        line.trim();
        if (!line.length()) continue;
        auto f = csvSplit(line);
        // EPCs may be written with spaces, dashes or colons; anything else in
        // the first field means it isn't one (on the first line: a header).
        String raw = f[0];
        raw.trim();
        raw.replace(" ", "");
        raw.replace("-", "");
        raw.replace(":", "");
        String epc = normEpc(raw);
        bool header = first;
        first = false;
        if (!raw.length() || epc.length() != raw.length()) {
            if (!header) { skipped++; continue; }
            // A header: find the columns by name.
            cEpc = cName = cLoc = cArea = -1;
            for (int i = 0; i < (int)f.size(); ++i) {
                String h = f[i];
                h.trim();
                h.toLowerCase();
                if (h == "epc" || h == "tag" || h == "tag_id") cEpc = i;
                else if (h == "name") cName = i;
                else if (h == "location") cLoc = i;
                else if (h == "area") cArea = i;
                else if (h == "type") cType = i;
                else if (h == "contents") cContents = i;
                else if (h == "notes") cNotes = i;
                else if (h == "fields") cFields = i;
                else if (h == "updated") cUpdated = i;
                else if (h == "by") cBy = i;
            }
            if (cEpc < 0 || cName < 0) { cEpc = 0; cName = 1; cLoc = 2; cArea = 3; }
            continue;
        }
        auto col = [&](int c) { return c >= 0 && c < (int)f.size() ? f[c] : String(); };
        if (cEpc != 0) {
            String r = col(cEpc);
            r.replace(" ", ""); r.replace("-", ""); r.replace(":", "");
            epc = normEpc(r);
        }
        String name = clean(col(cName), NAME_LEN);
        if (epc.length() < 4 || (epc.length() & 1) || !name.length()) { skipped++; continue; }
        // The same rules as JSON: build a record and merge it.
        JsonDocument d;
        d["epc"] = epc;
        d["name"] = name;
        if (cLoc >= 0) d["location"] = col(cLoc);
        if (cArea >= 0) d["area"] = col(cArea);
        if (cType >= 0) d["type"] = col(cType);
        if (cContents >= 0) d["contents"] = unflat(col(cContents));
        if (cNotes >= 0) d["notes"] = unflat(col(cNotes));
        if (cFields >= 0) {
            JsonArray a = d["fields"].to<JsonArray>();
            String all = col(cFields);
            int p = 0;
            while (p < (int)all.length()) {
                int bar = all.indexOf(" | ", p);
                if (bar < 0) bar = all.length();
                String kv = all.substring(p, bar);
                int colon = kv.indexOf(':');
                if (colon > 0) {
                    JsonArray pair = a.add<JsonArray>();
                    String k = kv.substring(0, colon), v = kv.substring(colon + 1);
                    k.trim(); v.trim();
                    pair.add(k); pair.add(v);
                }
                p = bar + 3;
            }
        }
        if (cUpdated >= 0 && col(cUpdated).length()) d["updated"] = col(cUpdated);
        if (cBy >= 0) d["by"] = col(cBy);
        String one;
        serializeJson(d, one);
        size_t sk = 0, ty = 0, old = 0;
        String err;
        size_t n = importJson(one, sk, ty, err, old, same);
        taken += n;
        skipped += sk;
        older += old;
    }
    return taken;
}

String csvField(const String& s)
{
    bool quote = s.indexOf(',') >= 0 || s.indexOf('"') >= 0 || s.indexOf(';') >= 0;
    if (!quote) return s;
    String out = "\"";
    for (size_t i = 0; i < s.length(); ++i) {
        if (s[i] == '"') out += '"';
        out += s[i];
    }
    return out + "\"";
}

String normEpc(const String& s)
{
    String out;
    out.reserve(s.length());
    for (size_t i = 0; i < s.length(); ++i)
        if (isxdigit((unsigned char)s[i])) out += (char)toupper((unsigned char)s[i]);
    return out;
}

String clean(const String& s, size_t max)
{
    String out;
    for (size_t i = 0; i < s.length() && out.length() < max; ++i) {
        char c = s[i];
        if (c >= 32 && c <= 126) out += c;
    }
    out.trim();
    return out;
}

String cleanText(const String& s, size_t max)
{
    String out;
    for (size_t i = 0; i < s.length() && out.length() < max; ++i) {
        uint8_t c = s[i];
        if (c == '\n' || c >= 32 && c != 127) out += (char)c;   // keeps UTF-8 bytes for the web page
    }
    out.trim();
    return out;
}

String newTagLabel(const String& epc)
{
    return "New tag " + (epc.length() > 6 ? epc.substring(epc.length() - 6) : epc);
}

String shortEpc(const String& epc)
{
    return epc.length() > 8 ? "..." + epc.substring(epc.length() - 8) : epc;
}

}  // namespace store
