#include "audits.h"

#include <ArduinoJson.h>
#include <LittleFS.h>
#include <esp_random.h>
#include <time.h>

#include <algorithm>

#include "store.h"
#include "textstream.h"

namespace audits {

std::vector<Summary> list;
std::vector<String> deleted;

namespace {

const String DIRP = String(store::DIR) + "/audits";
const String P_DELETED = String(store::DIR) + "/audits-deleted.txt";
constexpr size_t MAX_DELETED = 300;

String str(JsonVariantConst v) { return v.is<const char*>() ? String(v.as<const char*>()) : String(); }

uint32_t timeOf(JsonVariantConst v)
{
    if (v.is<const char*>()) return store::parseTime(str(v));
    return v.as<uint32_t>();
}

String pathOf(const String& id) { return DIRP + "/" + id + ".json"; }

// Ids come from other devices too: keep them to letters, digits and dashes.
String cleanId(const String& s)
{
    String o;
    for (char c : s)
        if (isalnum((unsigned char)c) || c == '-') o += c;
    return o.substring(0, 40);
}

void summaryFrom(JsonObjectConst o, Summary& s)
{
    s.id = cleanId(str(o["id"]));
    s.name = store::clean(str(o["name"]), NAME_LEN);
    s.location = store::clean(str(o["location"]), store::LOCATION_LEN);
    s.area = store::clean(str(o["area"]), store::AREA_LEN);
    s.by = store::clean(str(o["by"]), 24);
    s.started = timeOf(o["started"]);
    s.updated = timeOf(o["updated"]);
    s.finished = o["finished"] | false;
    s.found = s.missing = s.elsewhere = s.unknown = s.moved = 0;
}

void count(Summary& s, const String& status)
{
    if (status == "found") s.found++;
    else if (status == "moved") { s.found++; s.moved++; }
    else if (status == "missing") s.missing++;
    else if (status == "elsewhere") s.elsewhere++;
    else s.unknown++;
}

void headerJson(const Summary& s, JsonDocument& d)
{
    d["id"] = s.id;
    if (s.name.length()) d["name"] = s.name;
    d["location"] = s.location;
    if (s.area.length()) d["area"] = s.area;
    if (s.started) d["started"] = store::isoTime(s.started);
    if (s.updated) d["updated"] = store::isoTime(s.updated);
    d["finished"] = s.finished;
    d["by"] = s.by;
}

bool writeFile(const Summary& s, const std::vector<Entry>& entries)
{
    if (!store::ready) return false;
    String path = pathOf(s.id), tmp = path + ".tmp";
    File f = LittleFS.open(tmp, FILE_WRITE);
    if (!f) return false;
    JsonDocument d;
    headerJson(s, d);
    String head;
    serializeJson(d, head);
    head.remove(head.length() - 1);   // drop the closing brace; the items follow
    f.print(head);
    f.print(",\"items\":[");
    for (size_t i = 0; i < entries.size(); ++i) {
        JsonDocument e;
        e["epc"] = entries[i].epc;
        if (entries[i].name.length()) e["name"] = entries[i].name;
        if (entries[i].place.length()) e["place"] = entries[i].place;
        e["status"] = entries[i].status;
        if (i) f.print(',');
        serializeJson(e, f);
    }
    f.print("]}\n");
    bool ok = f.getWriteError() == 0;
    f.close();
    if (!ok) { LittleFS.remove(tmp); return false; }
    LittleFS.remove(path);
    return LittleFS.rename(tmp, path);
}

void sortList()
{
    // Newest first; undated (time unknown) ones at the top, since they're from this session.
    std::sort(list.begin(), list.end(), [](const Summary& a, const Summary& b) {
        uint32_t ta = a.started ? a.started : UINT32_MAX, tb = b.started ? b.started : UINT32_MAX;
        return ta > tb;
    });
}

bool saveDeleted()
{
    if (!store::ready) return false;
    File f = LittleFS.open(P_DELETED, FILE_WRITE);
    if (!f) return false;
    for (const auto& id : deleted) f.println(id);
    f.close();
    return true;
}

bool isDeleted(const String& id) { return std::find(deleted.begin(), deleted.end(), id) != deleted.end(); }

void prune()
{
    while (list.size() > MAX_AUDITS) {
        // The oldest dated, finished one.
        auto victim = list.end();
        for (auto it = list.begin(); it != list.end(); ++it)
            if (it->finished && it->started && (victim == list.end() || it->started < victim->started)) victim = it;
        if (victim == list.end()) break;
        LittleFS.remove(pathOf(victim->id));
        list.erase(victim);
    }
}

// Merges one audit (a whole object with "items") into ours.
void mergeOne(JsonObjectConst o, Merge& m)
{
    Summary s;
    summaryFrom(o, s);
    if (!s.id.length()) return;
    if (isDeleted(s.id)) { m.deletedHere++; return; }
    if (Summary* mine = byId(s.id)) {
        if (s.updated && mine->updated && s.updated < mine->updated) { m.older++; return; }
        if (s.updated && mine->updated && s.updated == mine->updated) { m.same++; return; }
        if (!s.updated && mine->updated) { m.older++; return; }
    }
    std::vector<Entry> entries;
    for (JsonObjectConst e : o["items"].as<JsonArrayConst>()) {
        Entry x;
        x.epc = store::normEpc(str(e["epc"]));
        if (!x.epc.length()) continue;
        x.name = store::clean(str(e["name"]), store::NAME_LEN);
        x.place = store::clean(str(e["place"]), store::LOCATION_LEN + store::AREA_LEN + 3);
        x.status = str(e["status"]);
        if (x.status != "found" && x.status != "moved" && x.status != "missing" && x.status != "elsewhere") x.status = "unknown";
        entries.push_back(x);
    }
    if (save(s, entries)) m.taken++;
}

}  // namespace

Summary* byId(const String& id)
{
    for (auto& s : list) if (s.id == id) return &s;
    return nullptr;
}

String newId()
{
    char buf[24];
    snprintf(buf, sizeof buf, "%s-%08lx", store::deviceId.substring(5).c_str(), (unsigned long)esp_random());
    return buf;
}

void begin()
{
    list.clear();
    deleted.clear();
    if (!store::ready) return;
    if (!LittleFS.exists(DIRP)) LittleFS.mkdir(DIRP);
    if (File f = LittleFS.open(P_DELETED, FILE_READ)) {
        while (f.available()) {
            String l = f.readStringUntil('\n');
            l.trim();
            if (l.length()) deleted.push_back(l);
        }
        f.close();
    }
    File dir = LittleFS.open(DIRP);
    if (!dir || !dir.isDirectory()) return;
    // Read each file's header and count its statuses, without keeping the item list.
    JsonDocument filter;
    for (const char* k : {"id", "name", "location", "area", "started", "updated", "finished", "by"}) filter[k] = true;
    filter["items"][0]["status"] = true;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
        String nm = f.name();
        if (!nm.endsWith(".json")) { f.close(); continue; }
        JsonDocument d;
        DeserializationError e = deserializeJson(d, f, DeserializationOption::Filter(filter));
        f.close();
        if (e) { Serial.printf("[audits] %s unreadable: %s\n", nm.c_str(), e.c_str()); continue; }
        Summary s;
        summaryFrom(d.as<JsonObjectConst>(), s);
        if (!s.id.length()) continue;
        for (JsonObjectConst x : d["items"].as<JsonArrayConst>()) count(s, str(x["status"]));
        // Left running with nothing read (power lost before finishing): not worth keeping.
        if (!s.finished && !s.found && !s.elsewhere && !s.unknown && s.by == store::deviceId) {
            LittleFS.remove(pathOf(s.id));
            Serial.printf("[audits] dropped empty unfinished %s\n", s.id.c_str());
            continue;
        }
        list.push_back(s);
    }
    sortList();
    Serial.printf("[audits] %u saved, %u deleted ids\n", (unsigned)list.size(), (unsigned)deleted.size());
}

bool save(Summary s, const std::vector<Entry>& entries)
{
    s.found = s.missing = s.elsewhere = s.unknown = s.moved = 0;
    for (const auto& e : entries) count(s, e.status);
    bool ok = writeFile(s, entries);
    if (Summary* old = byId(s.id)) {
        // Keep this boot's millis() marks: they date the audit once the clock is set.
        if (!s.startMs) s.startMs = old->startMs;
        if (!s.updMs) s.updMs = old->updMs;
        *old = s;
    } else {
        list.push_back(s);
    }
    sortList();
    prune();
    return ok;
}

bool load(const String& id, Summary& s, std::vector<Entry>& entries)
{
    entries.clear();
    File f = LittleFS.open(pathOf(cleanId(id)), FILE_READ);
    if (!f) return false;
    JsonDocument d;
    DeserializationError e = deserializeJson(d, f);
    f.close();
    if (e) return false;
    summaryFrom(d.as<JsonObjectConst>(), s);
    for (JsonObjectConst x : d["items"].as<JsonArrayConst>()) {
        Entry en;
        en.epc = str(x["epc"]);
        en.name = str(x["name"]);
        en.place = str(x["place"]);
        en.status = str(x["status"]);
        count(s, en.status);
        entries.push_back(en);
    }
    if (Summary* mine = byId(s.id)) { s.startMs = mine->startMs; s.updMs = mine->updMs; }
    return true;
}

bool remove(const String& id)
{
    auto it = std::find_if(list.begin(), list.end(), [&](const Summary& s) { return s.id == id; });
    if (it == list.end()) return false;
    LittleFS.remove(pathOf(id));
    list.erase(it);
    if (!isDeleted(id)) {
        deleted.push_back(id);
        if (deleted.size() > MAX_DELETED) deleted.erase(deleted.begin());
        saveDeleted();
    }
    return true;
}

bool discard(const String& id)
{
    auto it = std::find_if(list.begin(), list.end(), [&](const Summary& s) { return s.id == id; });
    if (it == list.end()) return false;
    LittleFS.remove(pathOf(id));
    list.erase(it);
    return true;
}

void clearAll()
{
    for (const auto& s : list) LittleFS.remove(pathOf(s.id));
    list.clear();
    deleted.clear();
    if (store::ready) LittleFS.remove(P_DELETED);
}

bool rename(const String& id, const String& name)
{
    Summary s;
    std::vector<Entry> entries;
    if (!load(id, s, entries)) return false;
    s.name = store::clean(name, NAME_LEN);
    uint32_t now = store::now();
    s.updated = now;
    s.updMs = now ? 0 : millis();
    return save(s, entries);
}

size_t dateUndated()
{
    uint32_t now = store::now();
    if (!now) return 0;
    size_t n = 0;
    std::vector<String> ids;
    for (auto& s : list)
        if ((!s.started && s.startMs) || (!s.updated && s.updMs)) ids.push_back(s.id);
    for (const auto& id : ids) {
        Summary s;
        std::vector<Entry> entries;
        if (!load(id, s, entries)) continue;
        uint32_t ms = millis();
        if (!s.started && s.startMs) s.started = now - (ms - s.startMs) / 1000;
        if (!s.updated && s.updMs) s.updated = now - (ms - s.updMs) / 1000;
        s.startMs = s.updMs = 0;
        save(s, entries);
        if (Summary* m = byId(id)) m->startMs = m->updMs = 0;
        n++;
    }
    return n;
}

String scopeText(const Summary& s)
{
    if (!s.location.length()) return "All items";
    return s.area.length() ? s.location + " / " + s.area : s.location;
}

String localTime(uint32_t t)
{
    if (!t) return "time unknown";
    time_t tt = (time_t)t + store::settings.tzMinutes * 60;
    struct tm g;
    gmtime_r(&tt, &g);
    char buf[24];
    strftime(buf, sizeof buf, "%b %d %H:%M", &g);
    return buf;
}

void eachFile(void (*send)(const String&))
{
    bool first = true;
    for (const auto& s : list) {
        File f = LittleFS.open(pathOf(s.id), FILE_READ);
        if (!f) continue;
        if (!first) send(",\n");
        first = false;
        String chunk;
        while (f.available()) {
            chunk += (char)f.read();
            if (chunk.length() >= 1024) { send(chunk); chunk = ""; }
        }
        f.close();
        chunk.trim();
        if (chunk.length()) send(chunk);
    }
}

String deletedJson()
{
    String s = "[";
    for (size_t i = 0; i < deleted.size(); ++i) s += (i ? ",\"" : "\"") + deleted[i] + "\"";
    return s + "]";
}

String csv()
{
    String out = "audit_id,audit_name,location,area,started,updated,finished,by,epc,item,place,status\n";
    for (const auto& sum : list) {
        Summary s;
        std::vector<Entry> entries;
        if (!load(sum.id, s, entries)) continue;
        String head = store::csvField(s.id) + "," + store::csvField(s.name) + "," + store::csvField(s.location) + "," +
                      store::csvField(s.area) + "," + store::isoTime(s.started) + "," + store::isoTime(s.updated) + "," +
                      (s.finished ? "yes" : "no") + "," + store::csvField(s.by) + ",";
        if (entries.empty()) out += head + ",,,\n";
        for (const auto& e : entries)
            out += head + e.epc + "," + store::csvField(e.name) + "," + store::csvField(e.place) + "," + e.status + "\n";
    }
    return out;
}

Merge importJson(const String& text)
{
    Merge m;
    TextStream in(text.c_str(), text.length());
    // Deletions first, so an audit deleted over there goes here too.
    int at = text.indexOf("\"deleted_audits\"");
    if (at >= 0) {
        int colon = text.indexOf(':', at);
        in.seek(colon + 1);
        JsonDocument d;
        if (!deserializeJson(d, in)) {
            for (JsonVariantConst v : d.as<JsonArrayConst>()) {
                String id = cleanId(str(v));
                if (!id.length()) continue;
                if (byId(id)) { remove(id); m.removed++; }
                else if (!isDeleted(id)) { deleted.push_back(id); }
            }
            while (deleted.size() > MAX_DELETED) deleted.erase(deleted.begin());
            saveDeleted();
        }
    }
    at = text.indexOf("\n\"audits\":");
    if (at < 0) at = text.indexOf("\"audits\":");
    if (at < 0) return m;
    in.seek(text.indexOf(':', at) + 1);
    in.skipSpace();
    if (in.read() != '[') return m;
    for (;;) {
        in.skipSpace(",");
        if (in.peek() == ']' || in.peek() < 0) break;
        JsonDocument d;
        if (deserializeJson(d, in)) break;
        mergeOne(d.as<JsonObjectConst>(), m);
    }
    return m;
}

bool isAuditCsv(const String& text)
{
    int nl = text.indexOf('\n');
    String head = text.substring(0, nl < 0 ? text.length() : nl);
    head.toLowerCase();
    return head.indexOf("audit_id") >= 0;
}

Merge importCsv(const String& text)
{
    Merge m;
    int start = text.indexOf('\n');
    if (start < 0) return m;
    auto hf = store::splitCsv(text.substring(0, start));
    auto colOf = [&](const char* name) {
        for (int i = 0; i < (int)hf.size(); ++i) {
            String h = hf[i];
            h.trim();
            h.toLowerCase();
            if (h == name) return i;
        }
        return -1;
    };
    int cId = colOf("audit_id"), cName = colOf("audit_name"), cLoc = colOf("location"), cArea = colOf("area"),
        cStarted = colOf("started"), cUpdated = colOf("updated"), cFin = colOf("finished"), cBy = colOf("by"),
        cEpc = colOf("epc"), cItem = colOf("item"), cPlace = colOf("place"), cStatus = colOf("status");
    if (cId < 0) return m;
    start++;
    // Rows of one audit sit together; gather them into a document, then merge it.
    JsonDocument d;
    String curId;
    auto flush = [&]() {
        if (curId.length()) mergeOne(d.as<JsonObjectConst>(), m);
        d.clear();
        curId = "";
    };
    while (start < (int)text.length()) {
        int nl = text.indexOf('\n', start);
        if (nl < 0) nl = text.length();
        String line = text.substring(start, nl);
        start = nl + 1;
        line.trim();
        if (!line.length()) continue;
        auto f = store::splitCsv(line);
        auto col = [&](int c) { return c >= 0 && c < (int)f.size() ? f[c] : String(); };
        String id = cleanId(col(cId));
        if (!id.length()) continue;
        if (id != curId) {
            flush();
            curId = id;
            d["id"] = id;
            d["name"] = col(cName);
            d["location"] = col(cLoc);
            d["area"] = col(cArea);
            d["started"] = col(cStarted);
            d["updated"] = col(cUpdated);
            String fin = col(cFin);
            fin.toLowerCase();
            d["finished"] = fin == "yes" || fin == "true" || fin == "1";
            d["by"] = col(cBy);
            d["items"].to<JsonArray>();
        }
        String epc = col(cEpc);
        if (!epc.length()) continue;
        JsonObject e = d["items"].add<JsonObject>();
        e["epc"] = epc;
        e["name"] = col(cItem);
        e["place"] = col(cPlace);
        e["status"] = col(cStatus);
    }
    flush();
    return m;
}

}  // namespace audits
