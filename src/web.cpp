#include "web.h"

#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <algorithm>
#include <sys/time.h>
#include <WiFi.h>
#include <esp_wifi.h>

#include "page.h"
#include "reader.h"
#include "session.h"
#include "audits.h"
#include "store.h"
#include "version.h"

namespace web {

int requestScan = -1;
int requestSearch = -1;
String requestSearchQuery;
String requestSearchEpc;
int requestAudit = -1;
void (*screenRow)(int y, uint8_t* rgb) = nullptr;
String requestAuditLocation, requestAuditArea, requestAuditName;

namespace {

// The Wi-Fi driver starts with settings left in the NVS partition shared with M5Launcher (newer
// IDF), even with WiFi.persistent(false). Joins then fail with reason 2 until the protocol and
// transmit power are set explicitly. Call after every WiFi.mode() change.
void resetRadio(wifi_interface_t ifx)
{
    esp_err_t e = esp_wifi_set_protocol(ifx, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
    WiFi.setTxPower(WIFI_POWER_19_5dBm);
    uint8_t proto = 0;
    esp_wifi_get_protocol(ifx, &proto);
    Serial.printf("[wifi] radio reset (%s): protocol 0x%02x, set_protocol %d\n", ifx == WIFI_IF_STA ? "sta" : "ap", proto, e);
}

WebServer server(80);
bool isRunning = false;
bool onHome = false;      // joined the home network rather than running the hotspot
String apSsid;
String joinedSsid;        // the saved network joined, when onHome
uint32_t version = 1;     // item/settings version; the page re-renders when it moves

String jsonStr(const String& s)
{
    String out = "\"";
    for (size_t i = 0; i < s.length(); ++i) {
        char c = s[i];
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if ((uint8_t)c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); out += b; }
        else out += c;
    }
    return out + "\"";
}

void sendJson(const String& body) { server.send(200, "application/json", body); }
void sendOk(const String& extra = "") { sendJson("{\"ok\":true,\"version\":" + String(version) + extra + "}"); }
void sendErr(const String& msg) { server.send(400, "application/json", "{\"ok\":false,\"error\":" + jsonStr(msg) + "}"); }

void sendCsv(const String& name, const String& body)
{
    server.sendHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
    server.send(200, "text/csv", body);
}

void auditSummaryJson(const audits::Summary& a, String& s)
{
    s += "{\"id\":" + jsonStr(a.id) + ",\"name\":" + jsonStr(a.name) + ",\"location\":" + jsonStr(a.location) +
         ",\"area\":" + jsonStr(a.area) + ",\"by\":" + jsonStr(a.by) + ",\"started\":" + jsonStr(store::isoTime(a.started)) +
         ",\"updated\":" + jsonStr(store::isoTime(a.updated)) + ",\"finished\":" + String(a.finished ? "true" : "false") +
         ",\"found\":" + String(a.found) + ",\"missing\":" + String(a.missing) + ",\"elsewhere\":" + String(a.elsewhere) + ",\"moved\":" + String(a.moved) +
         ",\"unknown\":" + String(a.unknown) + "}";
}

void handleIndex() { server.send_P(200, "text/html; charset=utf-8", PAGE_HTML); }

void handleState()
{
    uint32_t now = millis();
    // No battery clock: take the time from the browser until NTP (or a browser) has set it.
    if (!store::now() && server.hasArg("t")) {
        uint64_t ms = strtoull(server.arg("t").c_str(), nullptr, 10);
        if (ms > 1700000000000ULL) {
            struct timeval tv = {(time_t)(ms / 1000), (suseconds_t)((ms % 1000) * 1000)};
            settimeofday(&tv, nullptr);
            Serial.printf("[time] set from browser: %s\n", store::isoTime(store::now()).c_str());
        }
    }
    // The browser's time zone, for dates shown on the device's screen.
    if (server.hasArg("tz")) {
        int tz = constrain((int)server.arg("tz").toInt(), -840, 840);
        if (tz != store::settings.tzMinutes) { store::settings.tzMinutes = tz; store::saveSettings(); }
    }
    String s;
    s.reserve(1024 + session::seen.size() * 64);
    s += "{\"version\":" + String(version);
    s += ",\"device\":" + jsonStr(store::deviceId);
    s += ",\"app\":\"" APP_VERSION "\"";
    s += ",\"clock\":" + String(store::now() ? "true" : "false");
    s += ",\"current\":{\"location\":" + jsonStr(store::settings.hereLocation) + ",\"area\":" + jsonStr(store::settings.hereArea) + "}";
    s += ",\"storage\":" + String(store::ready ? "true" : "false");
    s += ",\"heap\":" + String(ESP.getFreeHeap());
    s += ",\"reader\":{\"alive\":" + String(reader::alive() ? "true" : "false") +
         ",\"version\":" + jsonStr(reader::version()) +
         ",\"scanning\":" + String(reader::scanning() ? "true" : "false") +
         ",\"rate\":" + String(reader::readsPerSecond()) + ",\"power\":" + String(reader::power()) + "}";
    s += ",\"seen\":[";
    for (size_t i = 0; i < session::seen.size(); ++i) {
        const auto& x = session::seen[i];
        if (i) s += ',';
        s += "{\"epc\":\"" + x.epc + "\",\"count\":" + String(x.count) + ",\"rssi\":" + String(x.rssi) +
             ",\"age\":" + String((now - x.last) / 1000) + "}";
    }
    s += "]";
    const auto& a = session::audit;
    s += ",\"audit\":";
    if (a.active) {
        s += "{\"id\":" + jsonStr(a.id) + ",\"name\":" + jsonStr(a.name) + ",\"location\":" + jsonStr(a.location) +
             ",\"area\":" + jsonStr(a.area) + ",\"got\":[";
        for (size_t i = 0; i < a.got.size(); ++i) s += (i ? ",\"" : "\"") + a.got[i] + "\"";
        s += "],\"moved\":[";
        for (size_t i = 0; i < a.moved.size(); ++i)
            s += String(i ? "," : "") + "{\"epc\":\"" + a.moved[i].epc + "\",\"from\":" + jsonStr(a.moved[i].from) + "}";
        s += "]}";
    } else s += "null";
    const auto& q = session::search;
    s += ",\"search\":";
    if (q.active) {
        s += "{\"q\":" + jsonStr(q.query) + ",\"targets\":[";
        for (size_t i = 0; i < q.targets.size(); ++i) {
            if (i) s += ',';
            s += "{\"epc\":\"" + q.targets[i] + "\",\"age\":" +
                 String(q.foundAt[i] ? (long)((now - q.foundAt[i]) / 1000) : -1L) + "}";
        }
        s += "],\"last\":";
        if (q.lastAt) s += "{\"epc\":\"" + q.lastEpc + "\",\"right\":" + String(q.lastRight ? "true" : "false") +
                           ",\"ms\":" + String(now - q.lastAt) + "}";
        else s += "null";
        s += "}";
    } else s += "null";
    if (server.arg("v") == String(version)) {
        s += "}";
        return sendJson(s);
    }
    // Items and types changed: stream them a record at a time (details can be large).
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");
    s += ",\"locations\":[";
    for (size_t i = 0; i < store::places.size(); ++i) {
        if (i) s += ',';
        store::placeJson(store::places[i], s);
    }
    // Saved Wi-Fi networks, for the Locations section. Never the passwords: the page is plain HTTP.
    s += "],\"wifi\":[";
    for (size_t i = 0; i < store::settings.networks.size(); ++i) {
        const auto& n = store::settings.networks[i];
        if (i) s += ',';
        s += "{\"ssid\":" + jsonStr(n.ssid) + ",\"location\":" + jsonStr(n.location) +
             ",\"secured\":" + String(n.pass.length() ? "true" : "false") +
             ",\"connected\":" + String(onHome && joinedSsid == n.ssid ? "true" : "false") + "}";
    }
    s += "],\"types\":[";
    for (size_t i = 0; i < store::types.size(); ++i) {
        if (i) s += ',';
        store::typeJson(store::types[i], s);
    }
    s += "],\"audits\":[";
    for (size_t i = 0; i < audits::list.size(); ++i) {
        if (i) s += ',';
        auditSummaryJson(audits::list[i], s);
    }
    s += "],\"items\":[";
    server.sendContent(s);
    String chunk;
    for (size_t i = 0; i < store::items.size(); ++i) {
        if (i) chunk += ',';
        store::itemJson(store::items[i], chunk);
        if (chunk.length() > 2048) { server.sendContent(chunk); chunk = ""; }
    }
    chunk += "]}";
    server.sendContent(chunk);
    server.sendContent("");
}

void handleItem()
{
    String epc = store::normEpc(server.arg("epc"));
    String name = store::clean(server.arg("name"), store::NAME_LEN);
    if (epc.length() < 4 || (epc.length() & 1)) return sendErr("The tag ID should be hex digits, like E28011...");
    if (!name.length()) return sendErr("Name is required");
    if (server.hasArg("details")) {
        // The details editor sends area, type, contents, notes and fields as JSON.
        JsonDocument d;
        if (deserializeJson(d, server.arg("details"))) return sendErr("Couldn't read the details");
        String type = store::clean(d["type"] | "", store::TYPE_LEN);
        if (type.length() && !store::typeByName(type)) return sendErr("Unknown type: add it under Types first");
        const store::Item* old = store::byEpc(epc);
        store::Item before = old ? *old : store::Item{};
        store::Item& it = store::upsert(epc, name, server.arg("location"));
        store::setDetails(it, d.as<JsonObjectConst>());
        if (!it.location.length()) it.area = "";
        if (!old || store::differs(before, it)) store::touch(it);
        else { changed(); return sendOk(); }   // saved without a change: keep its date
        if (store::notePlace(it.location, it.area)) store::savePlaces();
    } else {
        const store::Item* old = store::byEpc(epc);
        store::Item before = old ? *old : store::Item{};
        store::Item& it = store::upsert(epc, name, server.arg("location"));
        if (old && !store::differs(before, it)) return sendOk();   // no change: keep its date
        store::touch(it);
        if (store::notePlace(it.location, "")) store::savePlaces();
    }
    changed();
    if (!store::saveItems()) return sendErr("Kept until power-off, but saving to flash failed");
    sendOk();
}

void handleType()
{
    String name = store::clean(server.arg("name"), store::TYPE_LEN);
    String old = store::clean(server.arg("old"), store::TYPE_LEN);
    if (!name.length()) return sendErr("Type name is required");
    store::Type* t = old.length() ? store::typeByName(old) : nullptr;
    store::Type* clash = store::typeByName(name);
    if (clash && clash != t) return sendErr("There's already a type called " + clash->name);
    if (!t) { store::types.push_back({}); t = &store::types.back(); }
    String oldName = t->name;
    t->name = name;
    t->fields = store::clean(server.arg("fields"), 200);
    // Renaming carries the items along.
    if (oldName.length() && oldName != name)
        for (auto& it : store::items) if (it.type.equalsIgnoreCase(oldName)) { it.type = name; store::touch(it); }
    changed();
    if (!store::saveTypes() || !store::saveItems()) return sendErr("Saving to flash failed");
    sendOk();
}

void handleTypeDelete()
{
    String name = server.arg("name");
    size_t used = 0;
    for (const auto& it : store::items) used += it.type.equalsIgnoreCase(name);
    if (used) return sendErr(String(used) + (used == 1 ? " item uses" : " items use") + " this type: change them first");
    auto& v = store::types;
    auto at = std::find_if(v.begin(), v.end(), [&](const store::Type& t) { return t.name.equalsIgnoreCase(name); });
    if (at == v.end()) return sendErr("That type no longer exists");
    v.erase(at);
    changed();
    if (!store::saveTypes()) return sendErr("Saving to flash failed");
    sendOk();
}

// Locations and their areas: add, rename (items move with them), delete when unused.
size_t usedBy(const String& location, const String& area)
{
    size_t n = 0;
    for (const auto& it : store::items)
        n += it.location.equalsIgnoreCase(location) && (!area.length() || it.area.equalsIgnoreCase(area));
    return n;
}

void handlePlace()
{
    String name = store::clean(server.arg("name"), store::LOCATION_LEN);
    String old = store::clean(server.arg("old"), store::LOCATION_LEN);
    if (!name.length()) return sendErr("Location name is required");
    store::Place* p = old.length() ? store::placeByName(old) : nullptr;
    store::Place* clash = store::placeByName(name);
    if (clash && clash != p) return sendErr("There's already a location called " + clash->name);
    if (!p) { store::places.push_back({name, {}}); p = &store::places.back(); }
    String was = p->name;
    p->name = name;
    bool nets = false;
    if (was.length() && was != name) {
        for (auto& it : store::items) if (it.location.equalsIgnoreCase(was)) { it.location = name; store::touch(it); }
        for (auto& n : store::settings.networks) if (n.location.equalsIgnoreCase(was)) { n.location = name; nets = true; }
        if (store::settings.hereLocation.equalsIgnoreCase(was)) { store::settings.hereLocation = name; nets = true; }
    }
    changed();
    if (nets) store::saveSettings();
    if (!store::savePlaces() || !store::saveItems()) return sendErr("Saving to flash failed");
    sendOk();
}

void handlePlaceDelete()
{
    String name = server.arg("name");
    size_t used = usedBy(name, "");
    if (used) return sendErr(String(used) + (used == 1 ? " item is" : " items are") + " at this location: move them first");
    auto& v = store::places;
    auto at = std::find_if(v.begin(), v.end(), [&](const store::Place& p) { return p.name.equalsIgnoreCase(name); });
    if (at == v.end()) return sendErr("That location no longer exists");
    v.erase(at);
    // Its Wi-Fi network stays saved, no longer linked to a location.
    bool nets = false;
    for (auto& n : store::settings.networks) if (n.location.equalsIgnoreCase(name)) { n.location = ""; nets = true; }
    if (nets) store::saveSettings();
    changed();
    if (!store::savePlaces()) return sendErr("Saving to flash failed");
    sendOk();
}

// A location's Wi-Fi network: one per location. ssid "" removes it. An empty password keeps the saved
// one when the network is already saved (the page never gets passwords back); for a new network it
// means an open network. A network another location had moves here.
void handlePlaceWifi()
{
    store::Place* p = store::placeByName(server.arg("location"));
    if (!p) return sendErr("That location no longer exists");
    String ssid = server.arg("ssid"), pass = server.arg("pass");
    ssid.trim();
    if (ssid.length() > 32) return sendErr("A Wi-Fi name is at most 32 characters");
    if (pass.length() > 63) return sendErr("A Wi-Fi password is at most 63 characters");
    if (pass.length() && pass.length() < 8) return sendErr("A Wi-Fi password has at least 8 characters");
    auto& nets = store::settings.networks;
    const store::WifiNet* had = ssid.length() ? store::networkBySsid(ssid) : nullptr;
    if (had && !pass.length()) pass = had->pass;
    // The location's previous network is forgotten (it was only there for this location).
    for (size_t i = nets.size(); i-- > 0;)
        if (nets[i].location.equalsIgnoreCase(p->name) && nets[i].ssid != ssid) nets.erase(nets.begin() + i);
    if (ssid.length()) store::rememberNetwork(ssid, pass, p->name);
    changed();
    if (!store::saveSettings()) return sendErr("Saving to flash failed");
    sendOk();
}

// Forgets a saved network (one not linked to a location, or any).
void handleWifiDelete()
{
    if (!store::forgetNetwork(server.arg("ssid"))) return sendErr("That network isn't saved");
    changed();
    if (!store::saveSettings()) return sendErr("Saving to flash failed");
    sendOk();
}

void handleArea()
{
    store::Place* p = store::placeByName(server.arg("location"));
    if (!p) return sendErr("That location no longer exists");
    String name = store::clean(server.arg("name"), store::AREA_LEN);
    String old = store::clean(server.arg("old"), store::AREA_LEN);
    if (!name.length()) return sendErr("Area name is required");
    for (const auto& a : p->areas)
        if (a.equalsIgnoreCase(name) && !a.equalsIgnoreCase(old)) return sendErr(p->name + " already has " + a);
    bool renamed = false;
    if (old.length())
        for (auto& a : p->areas)
            if (a.equalsIgnoreCase(old)) { a = name; renamed = true; }
    if (!renamed) p->areas.push_back(name);
    if (renamed)
        for (auto& it : store::items)
            if (it.location.equalsIgnoreCase(p->name) && it.area.equalsIgnoreCase(old)) { it.area = name; store::touch(it); }
    changed();
    if (!store::savePlaces() || !store::saveItems()) return sendErr("Saving to flash failed");
    sendOk();
}

void handleAreaDelete()
{
    store::Place* p = store::placeByName(server.arg("location"));
    String name = server.arg("name");
    if (!p) return sendErr("That location no longer exists");
    size_t used = usedBy(p->name, name);
    if (used) return sendErr(String(used) + (used == 1 ? " item is" : " items are") + " in this area: move them first");
    auto& v = p->areas;
    auto at = std::find_if(v.begin(), v.end(), [&](const String& a) { return a.equalsIgnoreCase(name); });
    if (at == v.end()) return sendErr("That area no longer exists");
    v.erase(at);
    changed();
    if (!store::savePlaces()) return sendErr("Saving to flash failed");
    sendOk();
}

void handleExportJson()
{
    server.sendHeader("Content-Disposition", "attachment; filename=\"items.json\"");
    server.sendHeader("Access-Control-Allow-Origin", "*");   // "Merge from another Cardputer" fetches it
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");
    String s = "{\"schema\":\"tag-n-track\",\"version\":1,\n\"locations\":[\n";
    for (size_t i = 0; i < store::places.size(); ++i) {
        if (i) s += ",\n";
        store::placeJson(store::places[i], s);
    }
    s += "\n],\n\"types\":[\n";
    for (size_t i = 0; i < store::types.size(); ++i) {
        if (i) s += ",\n";
        store::typeJson(store::types[i], s);
    }
    s += "\n],\n\"items\":[\n";
    for (size_t i = 0; i < store::items.size(); ++i) {
        if (i) s += ",\n";
        store::itemJson(store::items[i], s);
        if (s.length() > 2048) { server.sendContent(s); s = ""; }
    }
    s += "\n],\n\"deleted_audits\":" + audits::deletedJson() + ",\n\"audits\":[\n";
    server.sendContent(s);
    audits::eachFile([](const String& c) { server.sendContent(c); });
    server.sendContent("\n]}\n");
    server.sendContent("");
}

void handleDelete()
{
    if (!store::remove(server.arg("epc"))) return sendErr("That item no longer exists");
    changed();
    if (!store::saveItems()) return sendErr("Saving to flash failed");
    sendOk();
}

void handleImport()
{
    size_t skipped = 0, typesTaken = 0, taken = 0, older = 0, same = 0;
    String text = server.hasArg("text") ? server.arg("text") : server.arg("csv");
    int first = 0;
    while (first < (int)text.length() && isspace((unsigned char)text[first])) ++first;
    bool json = first < (int)text.length() && (text[first] == '{' || text[first] == '[');
    audits::Merge am;
    if (!json && audits::isAuditCsv(text.substring(first))) {
        am = audits::importCsv(text.substring(first));
        changed();
        if (!am.taken && !am.older && !am.same && !am.deletedHere) return sendErr("No usable audits in that file");
        return sendOk(",\"taken\":0,\"skipped\":0,\"types\":0,\"older\":0,\"same\":0,\"audits\":" + String(am.taken) +
                      ",\"auditsOlder\":" + String(am.older) + ",\"auditsSame\":" + String(am.same) +
                      ",\"auditsDeletedHere\":" + String(am.deletedHere));
    }
    if (json && text.indexOf("\"audits\"") >= 0) am = audits::importJson(text);
    if (json) {
        String err;
        taken = store::importJson(text, skipped, typesTaken, err, older, &same, server.arg("peer") == "1");
        if (err.length() && !taken && !typesTaken) return sendErr(err);
    } else {
        taken = store::importCsv(text, skipped, older, &same);
    }
    if (!taken && !typesTaken && older + skipped + same == 0 && json && !am.taken && !am.removed)
        return sendErr("The file was empty");
    if (!taken && !typesTaken && !older && !same)
        return sendErr(skipped ? (json ? "No usable items: each needs an epc and a name" : "No usable rows: expected epc,name,location")
                               : "The file was empty");
    changed();
    if (!store::saveTypes() || !store::savePlaces() || !store::saveItems())
        return sendErr("Imported until power-off, but saving to flash failed");
    sendOk(",\"taken\":" + String(taken) + ",\"skipped\":" + String(skipped) + ",\"types\":" + String(typesTaken) +
           ",\"older\":" + String(older) + ",\"same\":" + String(same) + ",\"audits\":" + String(am.taken) +
           ",\"auditsOlder\":" + String(am.older) + ",\"auditsSame\":" + String(am.same) + ",\"auditsRemoved\":" + String(am.removed) +
           ",\"auditsDeletedHere\":" + String(am.deletedHere));
}

// Where you are: new tags and audits get this location.
void handleCurrent()
{
    String loc = store::clean(server.arg("location"), store::LOCATION_LEN);
    if (loc.length()) {
        store::Place* p = store::placeByName(loc);
        if (!p) return sendErr("No location called \"" + loc + "\"");
        loc = p->name;
    }
    store::settings.hereLocation = loc;
    store::settings.hereArea = "";
    store::saveSettings();
    changed();
    sendOk();
}

// Audits are started and finished by main (requestAudit), so the screen follows.
void handleAuditStart()
{
    String loc = store::clean(server.arg("location"), store::LOCATION_LEN);
    if (loc.length()) {
        store::Place* p = store::placeByName(loc);
        if (!p) return sendErr("No location called \"" + loc + "\"");
        loc = p->name;
    }
    requestAudit = 1;
    requestAuditLocation = loc;
    requestAuditArea = "";   // audits cover a whole location
    requestAuditName = store::clean(server.arg("name"), audits::NAME_LEN);
    sendOk();
}

void handleAuditFinish()
{
    if (!session::audit.active) return sendErr("No audit is running");
    requestAudit = 0;
    sendOk(String(",\"empty\":") + (session::audit.got.empty() ? "true" : "false"));
}

void handleAuditName()
{
    String id = server.arg("id"), name = store::clean(server.arg("name"), audits::NAME_LEN);
    if (session::audit.active && session::audit.id == id) {
        session::audit.name = name;
        session::saveAudit();
    } else if (!audits::rename(id, name)) {
        return sendErr("No such audit");
    }
    changed();
    sendOk();
}

void handleAuditDelete()
{
    String id = server.arg("id");
    if (session::audit.active && session::audit.id == id) session::audit = session::Audit{};   // cancel it
    if (!audits::remove(id)) return sendErr("No such audit");
    changed();
    sendOk();
}

void handleAuditGet()
{
    audits::Summary s;
    std::vector<audits::Entry> entries;
    String id = server.arg("id");
    if (session::audit.active && session::audit.id == id) session::saveAudit();
    if (!audits::load(id, s, entries)) return sendErr("No such audit");
    String out;
    auditSummaryJson(s, out);
    out.remove(out.length() - 1);
    out += ",\"items\":[";
    for (size_t i = 0; i < entries.size(); ++i) {
        if (i) out += ',';
        out += "{\"epc\":" + jsonStr(entries[i].epc) + ",\"name\":" + jsonStr(entries[i].name) +
               ",\"place\":" + jsonStr(entries[i].place) + ",\"status\":" + jsonStr(entries[i].status) + "}";
    }
    out += "]}";
    sendJson(out);
}

// Everything the user entered: items, locations, types (back to the starters), audits,
// the scan list and any running audit or search. Wi-Fi and reader settings stay.
void handleClearAll()
{
    if (server.arg("confirm") != "yes") return sendErr("Not confirmed");
    session::audit = session::Audit{};
    session::clear();
    requestSearch = 0;
    requestScan = 0;
    audits::clearAll();
    bool ok = store::clearAll();
    changed();
    Serial.println("[web] cleared all data");
    if (!ok) return sendErr("Cleared, but saving to flash failed");
    sendOk();
}

// The screen as a 24-bit BMP (bottom-up rows, BGR), streamed a row at a time.
void handleScreen()
{
    if (!screenRow) return sendErr("No screen");
    const uint32_t rowBytes = SCREEN_W * 3, size = 54 + rowBytes * SCREEN_H;   // 720: already a multiple of 4
    uint8_t h[54] = {'B', 'M'};
    auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; ++i) h[at + i] = v >> (8 * i); };
    put32(2, size);
    put32(10, 54);
    put32(14, 40);
    put32(18, SCREEN_W);
    put32(22, SCREEN_H);
    h[26] = 1;
    h[28] = 24;
    put32(34, rowBytes * SCREEN_H);
    server.sendHeader("Cache-Control", "no-store");
    server.setContentLength(size);
    server.send(200, "image/bmp", "");
    server.sendContent((const char*)h, sizeof h);
    static uint8_t rgb[SCREEN_W * 3], bgr[SCREEN_W * 3 * 9];
    int n = 0;
    for (int y = SCREEN_H - 1; y >= 0; --y) {
        screenRow(y, rgb);
        for (int x = 0; x < SCREEN_W; ++x) {
            bgr[n * rowBytes + x * 3] = rgb[x * 3 + 2];
            bgr[n * rowBytes + x * 3 + 1] = rgb[x * 3 + 1];
            bgr[n * rowBytes + x * 3 + 2] = rgb[x * 3];
        }
        if (++n == 9 || y == 0) { server.sendContent((const char*)bgr, n * rowBytes); n = 0; }
    }
}

void handleScan()
{
    requestScan = server.arg("on") == "1" ? 1 : 0;
    sendOk();
}

void handleSearch()
{
    String q = store::clean(server.arg("q"), 60);
    if (!q.length()) return sendErr("Type something to find");
    String only = store::normEpc(server.arg("epc"));
    size_t n = 0;
    for (const auto& it : store::items) n += store::contentsMatch(it, q) && (!only.length() || it.epc == only);
    if (!n) return sendErr("Nothing's contents match \"" + q + "\"");
    requestSearchQuery = q;
    requestSearchEpc = only;
    requestSearch = 1;
    sendOk(",\"targets\":" + String(n));
}

void handleSearchStop()
{
    requestSearch = 0;
    sendOk();
}

void handleClear()
{
    session::clear();
    sendOk();
}

String homeError;          // why the last join failed, for the screen and serial
volatile int lastReason = 0;

const char* authName(wifi_auth_mode_t a)
{
    switch (a) {
        case WIFI_AUTH_OPEN: return "open";
        case WIFI_AUTH_WEP: return "WEP";
        case WIFI_AUTH_WPA_PSK: return "WPA";
        case WIFI_AUTH_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
        default: return "other";
    }
}

String reasonText(int r)
{
    switch (r) {
        case 15: case 204: return "wrong password?";
        case 2: return "router didn't answer (auth expired)";
        case 201: return "network not found";
        case 202: return "auth failed";
        case 203: return "association failed";
        case 200: return "beacon timeout (weak signal)";
        case 205: return "connection failed";
        default: return "reason " + String(r);
    }
}

// Tries one network; true once joined. Sets homeError (and logs) when it fails.
bool joinOne(const store::WifiNet& net, int rssi, const String& security)
{
    wifi_event_id_t ev = WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        lastReason = info.wifi_sta_disconnected.reason;
        Serial.printf("[wifi] disconnected, reason %d\n", lastReason);
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    Serial.printf("[wifi] joining \"%s\" (%s, %d dBm, pw %u chars)\n", net.ssid.c_str(), security.c_str(), rssi,
                  net.pass.length());
    lastReason = 0;
    resetRadio(WIFI_IF_STA);
    WiFi.begin(net.ssid.c_str(), net.pass.c_str());
    uint32_t until = millis() + 15000;
    while (WiFi.status() != WL_CONNECTED && millis() < until) {
        delay(100);
        if (lastReason == 15 || lastReason == 204) break;   // handshake failed: password
    }
    WiFi.removeEvent(ev);
    if (WiFi.status() == WL_CONNECTED) {
        Serial.printf("[wifi] joined, ip %s, rssi %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
        return true;
    }
    homeError = net.ssid + ": " + (lastReason ? reasonText(lastReason) : String("timed out")) + " (" + security +
                (rssi ? ", " + String(rssi) + " dBm" : String()) + ", pw " + String(net.pass.length()) + " chars)";
    Serial.printf("[wifi] join failed: %s\n", homeError.c_str());
    WiFi.disconnect(false);   // stay in station mode for the next try
    delay(100);
    return false;
}

// Joins a saved network: `only` if given, else the one linked to the current location if it's in
// range, else the strongest other saved network in range (main then switches the current location
// to that network's). With none seen in the scans, tries the current location's network (or the
// most recent one) anyway: one scan can miss a beacon, and hidden networks never show.
bool joinSaved(const String& only)
{
    const auto& st = store::settings;
    homeError = "";
    joinedSsid = "";
    std::vector<const store::WifiNet*> saved;
    for (const auto& n : st.networks) if (!only.length() || n.ssid == only) saved.push_back(&n);
    if (saved.empty()) return false;
    Serial.printf("[wifi] current location: %s\n", st.hereLocation.length() ? st.hereLocation.c_str() : "(not set)");
    for (auto* s : saved)
        Serial.printf("[wifi] saved: %-32s location %s\n", s->ssid.c_str(), s->location.length() ? s->location.c_str() : "(none)");
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("tags");
    resetRadio(WIFI_IF_STA);

    struct Seen { const store::WifiNet* net; int rssi; String security; };
    std::vector<Seen> seen;
    for (int attempt = 0; attempt < 3 && seen.empty(); ++attempt) {
        int n = WiFi.scanNetworks();
        Serial.printf("[wifi] scan %d: %d networks (2.4 GHz only)\n", attempt + 1, n);
        for (int i = 0; i < n; ++i) {
            const store::WifiNet* mine = nullptr;
            for (auto* s : saved) if (WiFi.SSID(i) == s->ssid) mine = s;
            Serial.printf("[wifi] %s %-32s ch %2d  %4d dBm  %s\n", mine ? "*" : " ", WiFi.SSID(i).c_str(),
                          WiFi.channel(i), WiFi.RSSI(i), authName(WiFi.encryptionType(i)));
            if (!mine) continue;
            bool dup = false;
            for (auto& e : seen) if (e.net == mine) { dup = true; e.rssi = std::max(e.rssi, (int)WiFi.RSSI(i)); }
            if (!dup) seen.push_back({mine, WiFi.RSSI(i), authName(WiFi.encryptionType(i))});
        }
        WiFi.scanDelete();
    }
    auto here = [&](const store::WifiNet* n) {
        return st.hereLocation.length() && n->location.equalsIgnoreCase(st.hereLocation);
    };
    if (seen.empty()) {
        const store::WifiNet* guess = saved[0];
        for (auto* s : saved) if (here(s)) { guess = s; break; }
        Serial.printf("[wifi] no saved network seen in 3 scans; trying %s anyway\n", guess->ssid.c_str());
        seen.push_back({guess, 0, "not seen in scan"});
    }
    // The current location's network first, then the rest by signal.
    std::sort(seen.begin(), seen.end(), [&](const Seen& a, const Seen& b) {
        if (here(a.net) != here(b.net)) return here(a.net);
        return a.rssi > b.rssi;
    });
    for (const auto& e : seen)
        Serial.printf("[wifi] candidate %s%s\n", e.net->ssid.c_str(), here(e.net) ? " (current location's network)" : "");
    String errors;
    for (size_t i = 0; i < seen.size() && i < 3; ++i) {
        if (joinOne(*seen[i].net, seen[i].rssi, seen[i].security)) {
            joinedSsid = seen[i].net->ssid;
            configTime(0, 0, "pool.ntp.org", "time.google.com");   // UTC; item timestamps need real time
            return true;
        }
        errors += (errors.length() ? "; " : "") + homeError;
    }
    homeError = errors;
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    delay(100);
    return false;
}

bool startHotspot()
{
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char buf[24];
    snprintf(buf, sizeof buf, "Tags-%02X%02X", mac[4], mac[5]);
    apSsid = buf;
    WiFi.mode(WIFI_AP);
    resetRadio(WIFI_IF_AP);
    if (WiFi.softAP(apSsid.c_str(), store::settings.wifiPass.c_str())) {
        Serial.printf("[wifi] hotspot %s up, %s\n", apSsid.c_str(), WiFi.softAPIP().toString().c_str());
        return true;
    }
    WiFi.mode(WIFI_OFF);
    return false;
}

}  // namespace

bool start(const String& only, bool hotspotOnly)
{
    if (isRunning) return true;
    if (hotspotOnly) homeError = "";
    onHome = !hotspotOnly && joinSaved(only);
    if (!onHome && !startHotspot()) return false;
    if (onHome && MDNS.begin("tags")) MDNS.addService("http", "tcp", 80);
    server.on("/", HTTP_GET, handleIndex);
    server.on("/api/state", HTTP_GET, handleState);
    server.on("/api/item", HTTP_POST, handleItem);
    server.on("/api/delete", HTTP_POST, handleDelete);
    server.on("/api/type", HTTP_POST, handleType);
    server.on("/api/typedelete", HTTP_POST, handleTypeDelete);
    server.on("/api/place", HTTP_POST, handlePlace);
    server.on("/api/placedelete", HTTP_POST, handlePlaceDelete);
    server.on("/api/area", HTTP_POST, handleArea);
    server.on("/api/areadelete", HTTP_POST, handleAreaDelete);
    server.on("/api/placewifi", HTTP_POST, handlePlaceWifi);
    server.on("/api/wifidelete", HTTP_POST, handleWifiDelete);
    server.on("/items.json", HTTP_GET, handleExportJson);
    server.on("/api/import", HTTP_POST, handleImport);
    server.on("/api/scan", HTTP_POST, handleScan);
    server.on("/api/clear", HTTP_POST, handleClear);
    server.on("/api/search", HTTP_POST, handleSearch);
    server.on("/api/searchstop", HTTP_POST, handleSearchStop);
    server.on("/api/current", HTTP_POST, handleCurrent);
    server.on("/api/clearall", HTTP_POST, handleClearAll);
    server.on("/screen.bmp", HTTP_GET, handleScreen);
    server.on("/api/auditstart", HTTP_POST, handleAuditStart);
    server.on("/api/auditfinish", HTTP_POST, handleAuditFinish);
    server.on("/api/auditname", HTTP_POST, handleAuditName);
    server.on("/api/auditdelete", HTTP_POST, handleAuditDelete);
    server.on("/api/audit", HTTP_GET, handleAuditGet);
    server.on("/audits.csv", HTTP_GET, [] { sendCsv("audits.csv", audits::csv()); });
    server.on("/items.csv", HTTP_GET, [] { sendCsv("items.csv", store::itemsCsv()); });
    server.on("/scan.csv", HTTP_GET, [] { sendCsv("scan.csv", session::seenCsv()); });
    server.on("/audit.csv", HTTP_GET, [] {
        if (!session::audit.active) { server.send(404, "text/plain", "No audit has been run since power-on"); return; }
        sendCsv("audit.csv", session::auditCsv());
    });
    server.onNotFound([] { server.send(404, "text/plain", "not found"); });
    server.begin();
    isRunning = true;
    return true;
}

void stop()
{
    if (!isRunning) return;
    server.stop();
    if (onHome) { MDNS.end(); WiFi.disconnect(true); }
    else WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    onHome = false;
    isRunning = false;
}

bool running() { return isRunning; }
void handle() { if (isRunning) server.handleClient(); }
bool home() { return onHome; }
bool homeConnected() { return onHome && WiFi.status() == WL_CONNECTED; }
String homeFailReason() { return homeError; }
String ssid() { return onHome ? joinedSsid : apSsid; }
String password() { return store::settings.wifiPass; }
String ip() { return (onHome ? WiFi.localIP() : WiFi.softAPIP()).toString(); }
int clients() { return isRunning && !onHome ? WiFi.softAPgetStationNum() : 0; }
void changed() { version++; }

}  // namespace web
