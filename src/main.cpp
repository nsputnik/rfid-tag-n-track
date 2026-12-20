// Cardputer ADV RFID Tag 'n Track (developed here as "UHF Inventory"): name UHF RFID tags on your things, audit a room against a list,
// and home in on one tag.
//
// Hardware: Cardputer ADV + MToolsTec UHF Expansion (UART reader, see reader.h).
// The microSD doesn't work with the cap fitted (shared pins), so items live in internal flash (store.h) and
// lists go in and out through the web page (web.h).
#include <M5Cardputer.h>
#include <WiFi.h>

#include <algorithm>

#include "audits.h"
#include "reader.h"
#include "session.h"
#include "store.h"
#include "version.h"
#include "web.h"

namespace {

constexpr uint16_t BG = 0x0000, PANEL = 0x18E3, INK = 0xFFFF, MUTED = 0x9CF3, ACCENT = 0x2E9C,
                   GOOD = 0x3666, WARN = 0xFD20, BAD = 0xF8A2;
constexpr int ROW_H = 16;

M5Canvas canvas(&M5Cardputer.Display);

enum class Screen { Scan, Edit, Picker, Details, AuditPick, Audit, PastAudits, CurrentPick, Find, SearchEntry, Search, Menu, Web, WifiScan, WifiPass, WifiLoc };
Screen screen = Screen::Scan;

String toastText;
uint16_t toastColor = ACCENT;
uint32_t toastUntil = 0;
int battery = -1;
uint32_t batteryAt = 0;
bool dirty = true;

// Scan list: shown newest first. An empty selEpc follows the newest tag.
String selEpc;
int scanFirst = 0;
uint32_t clearArmedAt = 0;     // DEL pressed once; a second press within 2 s clears

// Edit: naming a tag (new or existing). Only the name: a new tag gets the current location, and
// audits move tags between locations; areas, types and contents are set on the web page.
String editEpc, editName;
Screen editReturn = Screen::Scan;

// Picker: the item list, for browsing (ENTER edits) or choosing a tag to find.
enum class PickFor { Edit, Find };
PickFor pickFor = PickFor::Edit;
String pickFilter;
int pickSel = 0, pickFirst = 0;
// Details: one item's type, place, fields, contents and notes, read-only.
String detailEpc;
int detailFirst = 0;
Screen detailReturn = Screen::Picker;

// Audit.
int auditPickSel = 0, auditPickFirst = 0;
int auditTab = 0;              // 0 missing, 1 found, 2 not on list
int auditFirst = 0;
bool auditCompleteBeeped = false;
int pastSel = 0, pastFirst = 0;
uint32_t pastDeleteArmedAt = 0;   // DEL once arms, again within 2 s deletes
int currentSel = 0, currentFirst = 0;
uint32_t lastAuditSave = 0;
uint32_t frozenUntil = 0;
// Console "demo on": screens show a made-up network name and address, for screenshots
// that can be published. Not saved; a restart turns it off.
bool demoNames = false;
String shownIp() { return demoNames ? String("192.168.1.50") : web::ip(); }
String shownSsid() { return demoNames ? String("MyHomeWiFi") : web::ssid(); }      // console "splash": hold the start screen for a screenshot

// Find.
uint32_t nextFindBeep = 0;
// Search beeps. Right tag: three quick high pips. Wrong tag: a short and a long low
// tone, louder, since low notes are harder to hear. Each has its own speaker channel
// so its volume can differ; the master volume goes up while a search runs.
uint32_t lastRightBeep = 0, lastWrongBeep = 0;
std::vector<std::pair<String, uint32_t>> wrongBeeped;   // per-tag cooldown
// Right rises (2200 -> 2800 -> 3500 Hz); wrong falls (720 -> 540 Hz).
constexpr int RIGHT_HZ[3] = {2200, 2800, 3500}, WRONG_HZ[2] = {720, 540};
constexpr int CH_RIGHT = 6, CH_WRONG = 7;
constexpr uint8_t NORMAL_VOLUME = 120, SEARCH_VOLUME = 200, RIGHT_CH_VOLUME = 150, WRONG_CH_VOLUME = 255;
struct Note { uint32_t at; int freq, ms, ch; };
std::vector<Note> pattern;   // notes waiting to play

unsigned menuSel = 0, menuFirst = 0;

struct Network { String ssid; int rssi; bool open; bool saved; bool inRange; bool connected; };
std::vector<Network> networks;   // the Wi-Fi screen: saved networks (in range first), then the rest
unsigned netSel = 0;
String netSsid, netPass;         // the network being added or edited
bool netOpen = false;
int netLocSel = 0, netLocFirst = 0;
uint32_t netForgetArmedAt = 0;   // DEL once arms, again within 2 s forgets

// --- small helpers ------------------------------------------------------------

void beep(int freq, int ms) { if (store::settings.sound) M5Cardputer.Speaker.tone(freq, ms); }

void playPattern(std::initializer_list<std::pair<int, int>> notes, int ch)   // {freq or 0 for a rest, ms}
{
    if (!store::settings.sound) return;
    uint32_t t = millis();
    for (const auto& n : notes) {
        if (n.first) pattern.push_back({t, n.first, n.second, ch});
        t += n.second;
    }
}

void servicePattern()
{
    uint32_t now = millis();
    for (size_t i = 0; i < pattern.size();) {
        if (pattern[i].at <= now) {
            M5Cardputer.Speaker.tone(pattern[i].freq, pattern[i].ms, pattern[i].ch);
            pattern.erase(pattern.begin() + i);
        } else ++i;
    }
}

void rightBeep()
{
    // A right tag cuts off a wrong-tag tone still playing.
    pattern.erase(std::remove_if(pattern.begin(), pattern.end(), [](const Note& n) { return n.ch == CH_WRONG; }), pattern.end());
    M5Cardputer.Speaker.stop(CH_WRONG);
    playPattern({{RIGHT_HZ[0], 45}, {0, 35}, {RIGHT_HZ[1], 45}, {0, 35}, {RIGHT_HZ[2], 45}}, CH_RIGHT);
}

void wrongBeep() { playPattern({{WRONG_HZ[0], 70}, {0, 70}, {WRONG_HZ[1], 260}}, CH_WRONG); }

void toast(const String& text, uint16_t color = ACCENT)
{
    toastText = text;
    toastColor = color;
    toastUntil = millis() + 2200;
    dirty = true;
}

String fit(const String& s, int width)
{
    if (canvas.textWidth(s) <= width) return s;
    String t = s;
    while (t.length() && canvas.textWidth(t + "..") > width) t.remove(t.length() - 1);
    return t + "..";
}

String label(const String& epc)
{
    const store::Item* it = store::byEpc(epc);
    return it ? it->name : store::newTagLabel(epc);
}

// Keeps `sel` visible in a window of `rows` starting at `first`.
void keepVisible(int sel, int& first, int count, int rows)
{
    if (sel < first) first = sel;
    if (sel >= first + rows) first = sel - rows + 1;
    first = std::max(0, std::min(first, count - rows));
}

void scrollBar(int top, int rows, int first, int count)
{
    if (count <= rows) return;
    int height = rows * ROW_H;
    int thumb = std::max(6, height * rows / count);
    int pos = top + (height - thumb) * first / (count - rows);
    canvas.fillRect(238, top, 2, height, PANEL);
    canvas.fillRect(238, pos, 2, thumb, MUTED);
}

std::vector<const store::Item*> pickList()
{
    std::vector<const store::Item*> out;
    String q = pickFilter;
    q.toLowerCase();
    for (const auto& it : store::items) {
        String hay = it.name + " " + it.location + " " + it.area + " " + it.type + " " + it.contents + " " + it.epc;
        hay.toLowerCase();
        if (!q.length() || hay.indexOf(q) >= 0) out.push_back(&it);
    }
    std::sort(out.begin(), out.end(), [](const store::Item* a, const store::Item* b) {
        // Items without a location sort last.
        if (a->location.length() != 0 && b->location.length() == 0) return true;
        if (a->location.length() == 0 && b->location.length() != 0) return false;
        int c = a->location.compareTo(b->location);
        return c ? c < 0 : a->name.compareTo(b->name) < 0;
    });
    return out;
}

// Audit rows for the current tab.
std::vector<String> auditRows(int tab)
{
    std::vector<String> out;
    if (tab == 2) {
        for (auto it = session::audit.got.rbegin(); it != session::audit.got.rend(); ++it)
            if (!session::expected(*it)) out.push_back(*it);
        return out;
    }
    for (auto p : [] {
             std::vector<const store::Item*> v;
             for (const auto& it : store::items)
                 if (session::expected(it.epc)) v.push_back(&it);
             std::sort(v.begin(), v.end(), [](auto a, auto b) { return a->name.compareTo(b->name) < 0; });
             return v;
         }()) {
        bool found = session::auditGot(p->epc);
        if (found == (tab == 1)) out.push_back(p->epc);
    }
    return out;
}

// --- reader events ------------------------------------------------------------

uint32_t tagReads = 0;   // every read since boot; the console's sweep diffs it

void onTag(const String& epc, int rssi)
{
    tagReads++;
    bool fresh = session::note(epc, rssi);
    if (screen == Screen::Search) {
        int r = session::searchRead(epc);
        uint32_t now = millis();
        // The right pattern lasts 205 ms, the wrong one 400 ms.
        if (r == 1 && now - lastRightBeep >= 320) {
            rightBeep();
            lastRightBeep = now;
        } else if (r == 0 && now - lastRightBeep >= 600 && now - lastWrongBeep >= 700) {
            // Each wrong tag beeps at most every 2 s, so a shelf of tags doesn't drone.
            auto at = std::find_if(wrongBeeped.begin(), wrongBeeped.end(), [&](const auto& e) { return e.first == epc; });
            if (at == wrongBeeped.end() || now - at->second >= 2000) {
                wrongBeep();
                lastWrongBeep = now;
                if (at != wrongBeeped.end()) at->second = now;
                else {
                    if (wrongBeeped.size() >= 64) wrongBeeped.erase(wrongBeeped.begin());
                    wrongBeeped.push_back({epc, now});
                }
            }
        }
    }
    if (fresh) {
        if (screen == Screen::Search) {
            // beeped above
        } else if (screen == Screen::Audit) {
            beep(session::expected(epc) ? 2600 : 900, 40);
        } else if (screen != Screen::Find) {
            beep(store::byEpc(epc) ? 2200 : 1500, 30);
        }
        if (fresh) web::changed();   // the page's "seen" markers in the item list
    }
    dirty = true;
}

void setScanning(bool on)
{
    if (on == reader::scanning()) return;
    if (on) reader::start();
    else reader::stop();
    dirty = true;
}

// --- drawing ------------------------------------------------------------------

void header(const String& title)
{
    canvas.fillRect(0, 0, 240, 13, PANEL);
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(INK);
    canvas.drawString(fit(title, 130), 4, 3);
    String right;
    if (!reader::alive()) right += "NO READER  ";
    else if (reader::scanning()) right += String(reader::readsPerSecond()) + "/s  ";
    if (web::running()) right += "WIFI  ";
    if (battery >= 0) right += String(battery) + "%";
    canvas.setTextDatum(top_right);
    canvas.setTextColor(reader::alive() ? MUTED : BAD);
    canvas.drawString(right, 236, 3);
    if (reader::scanning() && reader::alive()) {
        int w = canvas.textWidth(right);
        canvas.fillCircle(236 - w - 6, 6, 3, (millis() / 400) % 2 ? GOOD : PANEL);
    }
}

void hint(const String& in)
{
    canvas.setFont(&fonts::Font0);
    // 40 characters fit. Squeeze the gaps between keys before anything gets cut off.
    String text = in;
    while (canvas.textWidth(text) > 236 && text.indexOf("   ") >= 0) text.replace("   ", "  ");
    while (canvas.textWidth(text) > 236 && text.indexOf("  ") >= 0) text.replace("  ", " ");
    canvas.setTextDatum(bottom_center);
    canvas.setTextColor(MUTED);
    canvas.drawString(text, 120, 134);
}

void drawToast()
{
    if (millis() >= toastUntil) return;
    canvas.setFont(&fonts::Font0);
    canvas.fillRoundRect(4, 60, 232, 14, 3, toastColor);
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(BG);
    canvas.drawString(fit(toastText, 226), 120, 67);
}

void centered(const String& text, int y, uint16_t color, const lgfx::IFont* font = &fonts::Font2)
{
    canvas.setFont(font);
    canvas.setTextDatum(middle_center);
    canvas.setTextColor(color);
    canvas.drawString(fit(text, 232), 120, y);
}

void drawScan()
{
    header("SCAN");
    const auto& seen = session::seen;
    size_t named = 0;
    for (const auto& s : seen) named += store::byEpc(s.epc) != nullptr;
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(MUTED);
    canvas.drawString(String(seen.size()) + (seen.size() == 1 ? " tag, " : " tags, ") + String(named) + " named", 4, 17);
    canvas.setTextDatum(top_right);
    canvas.drawString(String(reader::power()) + " dBm", 236, 17);

    if (seen.empty()) {
        if (!reader::alive()) {
            centered("Reader not responding", 60, BAD);
            centered("Check the UHF cap is seated", 80, MUTED, &fonts::Font0);
        } else if (reader::scanning()) {
            centered("Scanning...", 60, INK);
            centered("Range is about half a metre", 80, MUTED, &fonts::Font0);
        } else {
            centered("Press SPACE to scan", 60, INK);
            centered(store::items.empty() ? "Then ENTER on a tag to name it" : String(store::items.size()) + " items named", 80,
                     MUTED, &fonts::Font0);
        }
        hint("SPACE scan   TAB menu");
        return;
    }

    const int n = seen.size(), rows = 6, top = 28;
    int sel = 0;
    if (selEpc.length()) {
        sel = -1;
        for (int i = 0; i < n; ++i) if (seen[n - 1 - i].epc == selEpc) sel = i;
        if (sel < 0) { selEpc = ""; sel = 0; }
    }
    keepVisible(sel, scanFirst, n, rows);
    uint32_t now = millis();
    for (int r = 0; r < rows && scanFirst + r < n; ++r) {
        int i = scanFirst + r;
        const auto& s = seen[n - 1 - i];
        const store::Item* it = store::byEpc(s.epc);
        int y = top + r * ROW_H;
        bool hi = i == sel;
        if (hi) canvas.fillRect(0, y, 236, ROW_H, PANEL);
        canvas.fillCircle(7, y + 8, 2, now - s.last < 1500 ? GOOD : PANEL);
        canvas.setFont(&fonts::Font0);
        canvas.setTextDatum(middle_right);
        canvas.setTextColor(MUTED);
        String right = it ? store::placeText(*it) : String(s.count) + "x";
        canvas.drawString(fit(right, 80), 234, y + 8);
        int room = 230 - canvas.textWidth(right) - 16;
        canvas.setFont(&fonts::Font2);
        canvas.setTextDatum(middle_left);
        canvas.setTextColor(it ? (hi ? ACCENT : INK) : WARN);
        canvas.drawString(fit(it ? it->name : store::newTagLabel(s.epc), room), 14, y + 8);
    }
    scrollBar(top, rows, scanFirst, n);
    if (clearArmedAt && now - clearArmedAt < 2000) hint("Press DEL again to clear the list");
    else {
        bool known = n && store::byEpc(seen[n - 1 - sel].epc);
        hint(String(reader::scanning() ? "SPACE stop" : "SPACE scan") + (known ? "  ENTER view" : "  ENTER name") +
             "  DEL clear  TAB menu");
    }
}

void drawField(const char* name, const String& value, int y, bool active, int boxX = 66)
{
    canvas.setFont(&fonts::Font2);
    canvas.setTextDatum(middle_left);
    canvas.setTextColor(active ? INK : MUTED);
    canvas.drawString(name, 4, y + 11);
    canvas.drawRoundRect(boxX, y, 236 - boxX, 22, 3, active ? ACCENT : PANEL);
    // Show the end of a long value, where the typing is happening.
    String shown = value;
    while (shown.length() && canvas.textWidth(shown) > 236 - boxX - 14) shown.remove(0, 1);
    canvas.drawString(shown, boxX + 5, y + 11);
    if (active && (millis() / 500) % 2) canvas.fillRect(boxX + 6 + canvas.textWidth(shown), y + 4, 2, 15, ACCENT);
}

void drawEdit()
{
    const store::Item* it = store::byEpc(editEpc);
    header(it ? "RENAME TAG" : "NAME TAG");
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(MUTED);
    canvas.drawString(fit(editEpc, 232), 4, 18);
    drawField("Name", editName, 32, true);
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(MUTED);
    String loc = it ? store::placeText(*it) : store::settings.hereLocation;
    canvas.drawString(fit("Location: " + (loc.length() ? loc : String("none (an audit sets it)")) +
                          (it ? "" : " (current)"), 232), 4, 64);
    if (it) canvas.drawString("Save with an empty name to forget this tag", 4, 78);
    const auto* s = session::find(editEpc);
    if (s && millis() - s->last < 1500) {
        canvas.setTextColor(GOOD);
        canvas.drawString("in range now", 4, 104);
    }
    hint("ENTER save   ` cancel");
}

// Splits text into lines that fit `width` pixels in the current font, at spaces where possible.
std::vector<String> wrap(const String& text, int width)
{
    std::vector<String> out;
    String line;
    int i = 0, n = text.length();
    while (i <= n) {
        int sp = text.indexOf(' ', i);
        if (sp < 0) sp = n;
        String word = text.substring(i, sp);
        String tryLine = line.length() ? line + " " + word : word;
        if (canvas.textWidth(tryLine) <= width) line = tryLine;
        else {
            if (line.length()) out.push_back(line);
            line = word;
            while (canvas.textWidth(line) > width && line.length() > 1) {   // a word wider than the screen
                int cut = line.length() - 1;
                while (cut > 1 && canvas.textWidth(line.substring(0, cut)) > width) cut--;
                out.push_back(line.substring(0, cut));
                line = line.substring(cut);
            }
        }
        i = sp + 1;
    }
    if (line.length()) out.push_back(line);
    return out;
}

struct DLine { String text; uint16_t color; };

std::vector<DLine> detailLines(const store::Item& it)
{
    canvas.setFont(&fonts::Font2);
    const int W = 228;
    std::vector<DLine> v;
    auto labelled = [&](const String& key, const String& value) {
        if (value.length()) for (auto& l : wrap(key + ": " + value, W)) v.push_back({l, MUTED});
    };
    labelled("Location", it.location);
    labelled("Area", it.area);
    labelled("Type", it.type);
    for (const auto& f : it.fields)
        for (auto& l : wrap(f.key + ": " + f.value, W)) v.push_back({l, INK});
    auto block = [&](const char* title, const String& text, bool bullets) {
        if (!text.length()) return;
        v.push_back({title, ACCENT});
        int p = 0;
        while (p <= (int)text.length()) {
            int nl = text.indexOf('\n', p);
            if (nl < 0) nl = text.length();
            String line = text.substring(p, nl);
            line.trim();
            p = nl + 1;
            if (!line.length()) continue;
            auto parts = wrap(bullets ? "- " + line : line, W);
            for (size_t k = 0; k < parts.size(); ++k) v.push_back({(bullets && k ? "  " : "") + parts[k], INK});
        }
    };
    block("Contents", it.contents, true);
    block("Notes", it.notes, false);
    if (it.fields.empty() && !it.contents.length() && !it.notes.length())
        v.push_back({"No details yet: add contents and", MUTED}), v.push_back({"notes on the web page", MUTED});
    if (it.updated > store::STAMP_PENDING)
        v.push_back({"Changed " + audits::localTime(it.updated) + (it.by.length() ? " on " + it.by : String()), MUTED});
    return v;
}

void drawDetails()
{
    const store::Item* it = store::byEpc(detailEpc);
    if (!it) { screen = detailReturn; return; }
    header("DETAILS");
    canvas.setFont(&fonts::FreeSansBold9pt7b);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(INK);
    canvas.drawString(fit(it->name, 230), 4, 16);
    auto lines = detailLines(*it);
    const int rows = 5, top = 36;
    detailFirst = std::max(0, std::min(detailFirst, (int)lines.size() - rows));
    canvas.setFont(&fonts::Font2);
    for (int r = 0; r < rows && detailFirst + r < (int)lines.size(); ++r) {
        const auto& l = lines[detailFirst + r];
        canvas.setTextColor(l.color);
        canvas.drawString(l.text, 4, top + r * ROW_H);
    }
    scrollBar(top, rows, detailFirst, lines.size());
    hint(String((int)lines.size() > rows ? "; . scroll  " : "") + "ENTER rename  F find  ` back");
}

void openDetails(const String& epc, Screen back)
{
    detailEpc = epc;
    detailFirst = 0;
    detailReturn = back;
    screen = Screen::Details;
}

void drawPicker()
{
    auto list = pickList();
    header(pickFor == PickFor::Find ? "FIND: CHOOSE ITEM" : "ITEMS (" + String(store::items.size()) + ")");
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(pickFilter.length() ? INK : MUTED);
    canvas.drawString(pickFilter.length() ? "Filter: " + pickFilter + ((millis() / 500) % 2 ? "_" : "")
                                          : "Type to filter", 4, 17);
    if (list.empty()) {
        centered(store::items.empty() ? "No items yet" : "No matches", 64, MUTED);
        if (store::items.empty()) centered("Scan a tag and press ENTER to name it", 84, MUTED, &fonts::Font0);
        hint("` back");
        return;
    }
    const int n = list.size(), rows = 6, top = 28;
    pickSel = std::min(pickSel, n - 1);
    keepVisible(pickSel, pickFirst, n, rows);
    uint32_t now = millis();
    for (int r = 0; r < rows && pickFirst + r < n; ++r) {
        const auto* it = list[pickFirst + r];
        int y = top + r * ROW_H;
        bool hi = pickFirst + r == pickSel;
        if (hi) canvas.fillRect(0, y, 236, ROW_H, PANEL);
        const auto* s = session::find(it->epc);
        canvas.fillCircle(7, y + 8, 2, s ? (now - s->last < 1500 ? GOOD : MUTED) : PANEL);
        canvas.setFont(&fonts::Font0);
        canvas.setTextDatum(middle_right);
        canvas.setTextColor(MUTED);
        canvas.drawString(fit(store::placeText(*it), 80), 234, y + 8);
        int room = 230 - canvas.textWidth(fit(store::placeText(*it), 80)) - 16;
        canvas.setFont(&fonts::Font2);
        canvas.setTextDatum(middle_left);
        canvas.setTextColor(hi ? ACCENT : INK);
        canvas.drawString(fit(it->name, room), 14, y + 8);
    }
    scrollBar(top, rows, pickFirst, n);
    hint(pickFor == PickFor::Find ? "; . move  ENTER find  TAB details  ` back" : "; . move  ENTER view  type to filter  ` back");
}

// Places to audit or to be at: "All items"/"Not set", then each location. Areas
// aren't offered: you move between them freely within a location.
struct Spot { String location, area; };
std::vector<Spot> spots()
{
    std::vector<Spot> v = {{"", ""}};
    for (const auto& p : store::places) v.push_back({p.name, ""});
    return v;
}

int spotIndex(const std::vector<Spot>& v, const String& loc, const String& area)
{
    for (int i = 0; i < (int)v.size(); ++i)
        if (v[i].location.equalsIgnoreCase(loc) && v[i].area.equalsIgnoreCase(area)) return i;
    return 0;
}

String spotText(const String& loc, const String& area, const char* none)
{
    if (!loc.length()) return none;
    return area.length() ? loc + " / " + area : loc;
}

size_t countSpot(const Spot& sp)
{
    size_t n = 0;
    for (const auto& it : store::items)
        if (!sp.location.length() ||
            (it.location.equalsIgnoreCase(sp.location) && (!sp.area.length() || it.area.equalsIgnoreCase(sp.area))))
            n++;
    return n;
}

// A list of spots with one highlighted; areas are indented under their location.
void drawSpots(const std::vector<Spot>& v, int sel, int& first, const char* none, bool counts)
{
    const int n = v.size(), rows = 6, top = 18;
    keepVisible(sel, first, n, rows);
    for (int r = 0; r < rows && first + r < n; ++r) {
        int i = first + r;
        int y = top + r * ROW_H;
        bool hi = i == sel;
        if (hi) canvas.fillRect(0, y, 236, ROW_H, PANEL);
        if (counts) {
            canvas.setFont(&fonts::Font0);
            canvas.setTextDatum(middle_right);
            canvas.setTextColor(MUTED);
            canvas.drawString(String(countSpot(v[i])) + " items", 234, y + 8);
        }
        canvas.setFont(&fonts::Font2);
        canvas.setTextDatum(middle_left);
        canvas.setTextColor(hi ? ACCENT : v[i].area.length() ? MUTED : INK);
        String t = !v[i].location.length() ? String(none) : v[i].area.length() ? "- " + v[i].area : v[i].location;
        int x = v[i].area.length() ? 22 : 8;
        canvas.drawString(fit(t, 176 - x), x, y + 8);
    }
    scrollBar(top, rows, first, n);
}

void drawAuditPick()
{
    header("AUDIT: WHICH LIST?");
    if (store::items.empty()) {
        centered("Name some tags first", 60, MUTED);
        centered("An audit checks which named items are here", 80, MUTED, &fonts::Font0);
        hint("` back");
        return;
    }
    drawSpots(spots(), auditPickSel, auditPickFirst, "All items", true);
    hint("; . move   ENTER start audit   ` back");
}

void drawCurrentPick()
{
    header("CURRENT LOCATION");
    drawSpots(spots(), currentSel, currentFirst, "Not set", false);
    hint("; . move   ENTER set   ` back");
}

void drawPastAudits()
{
    header("PAST AUDITS (" + String(audits::list.size()) + ")");
    const auto& v = audits::list;
    if (v.empty()) {
        centered("No audits saved yet", 60, MUTED);
        hint("` back");
        return;
    }
    if (pastSel >= (int)v.size()) pastSel = v.size() - 1;
    const int rows = 4, top = 17;
    keepVisible(pastSel, pastFirst, v.size(), rows);
    for (int r = 0; r < rows && pastFirst + r < (int)v.size(); ++r) {
        int i = pastFirst + r;
        const auto& a = v[i];
        int y = top + r * 26;
        bool sel = i == pastSel;
        if (sel) canvas.fillRoundRect(2, y - 1, 234, 25, 3, PANEL);
        bool live = session::audit.active && session::audit.id == a.id;
        canvas.setFont(&fonts::Font2);
        canvas.setTextDatum(top_left);
        canvas.setTextColor(sel ? ACCENT : INK);
        canvas.drawString(fit(a.name.length() ? a.name : audits::scopeText(a), 150), 6, y);
        canvas.setFont(&fonts::Font0);
        canvas.setTextDatum(top_right);
        uint16_t total = a.found + a.missing;
        canvas.setTextColor(a.missing ? WARN : GOOD);
        canvas.drawString(String(a.found) + "/" + String(total) + " found", 232, y + 3);
        canvas.setTextDatum(top_left);
        canvas.setTextColor(MUTED);
        String line = (live ? String("running  ") : String()) + audits::localTime(a.started) + "  " + a.by.substring(5) +
                      (a.name.length() ? "  " + audits::scopeText(a) : String());
        canvas.drawString(fit(line, 226), 6, y + 15);
    }
    scrollBar(top, rows * 26 / ROW_H, pastFirst, v.size());
    bool armed = pastDeleteArmedAt && millis() - pastDeleteArmedAt < 2000;
    hint(armed ? "DEL again to delete it" : "; . move   DEL delete   ` back");
}

void drawAudit()
{
    const auto& a = session::audit;
    header("AUDIT: " + spotText(a.location, a.area, "ALL ITEMS"));
    size_t found, total, extra;
    session::auditCounts(found, total, extra);
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    canvas.setTextDatum(baseline_left);
    canvas.setTextColor(found == total && total ? GOOD : INK);
    String big = String(found) + " / " + String(total);
    canvas.drawString(big, 4, 36);
    int bx = 8 + canvas.textWidth(big);
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(MUTED);
    canvas.drawString(found == total && total ? "all here!" : "found", bx, 34);
    canvas.setTextDatum(baseline_right);
    canvas.drawString(String(extra) + " not on list", 236, 34);
    canvas.fillRoundRect(4, 40, 232, 5, 2, PANEL);
    if (total) canvas.fillRoundRect(4, 40, 232 * found / total, 5, 2, GOOD);

    const char* tabs[] = {"Missing", "Found", "Not on list"};
    size_t counts[] = {total - found, found, extra};
    int x = 4;
    canvas.setFont(&fonts::Font0);
    for (int t = 0; t < 3; ++t) {
        String s = String(tabs[t]) + " " + String(counts[t]);
        int w = canvas.textWidth(s) + 10;
        if (t == auditTab) canvas.fillRoundRect(x, 49, w, 12, 3, PANEL);
        canvas.setTextDatum(middle_left);
        canvas.setTextColor(t == auditTab ? (t == 0 ? BAD : ACCENT) : MUTED);
        canvas.drawString(s, x + 5, 55);
        x += w + 4;
    }
    auto rows = auditRows(auditTab);
    const int n = rows.size(), visible = 4, top = 63;
    if (auditFirst > std::max(0, n - visible)) auditFirst = std::max(0, n - visible);
    for (int r = 0; r < visible && auditFirst + r < n; ++r) {
        const String& epc = rows[auditFirst + r];
        const store::Item* it = store::byEpc(epc);
        int y = top + r * ROW_H;
        canvas.setFont(&fonts::Font0);
        canvas.setTextDatum(middle_right);
        canvas.setTextColor(MUTED);
        String right = auditTab == 2 ? (it ? (store::placeText(*it).length() ? store::placeText(*it) : String("no location")) : String("unknown")) : String();
        canvas.drawString(fit(right, 90), 234, y + 8);
        canvas.setFont(&fonts::Font2);
        canvas.setTextDatum(middle_left);
        canvas.setTextColor(auditTab == 0 ? INK : auditTab == 1 ? GOOD : (it ? WARN : MUTED));
        canvas.drawString(fit(label(epc), 230 - canvas.textWidth(right) - 12), 6, y + 8);
    }
    scrollBar(top, visible, auditFirst, n);
    if (!n) centered(auditTab == 0 ? (total ? "Nothing missing" : "No items in this list") : "None yet", top + 24, MUTED,
                     &fonts::Font0);
    hint(String(reader::scanning() ? "SPACE stop" : "SPACE scan") + "  , / list  DEL finish  ` menu");
}

void drawFind()
{
    const auto& f = session::finder;
    header(f.hunting ? "HUNT" : "FIND");
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    canvas.setTextDatum(middle_center);
    const store::Item* it = store::byEpc(f.epc);
    canvas.setTextColor(f.epc.length() && !it ? WARN : INK);
    canvas.drawString(fit(f.epc.length() ? label(f.epc) : String("Any tag"), 232), 120, 28);
    if (f.hunting && f.nearby > 1) centered(String(f.nearby) + " tags in range: showing the closest", 46, MUTED, &fonts::Font0);
    else if (it && store::placeText(*it).length()) centered("listed in " + store::placeText(*it), 46, MUTED, &fonts::Font0);
    else if (f.hunting && f.epc.length() && !it) centered("unknown tag: ENTER to name it", 46, MUTED, &fonts::Font0);

    // Meter: 20 segments, green to amber to red as it gets closer.
    int lit = (int)(f.level / 5 + 0.5f);
    for (int i = 0; i < 20; ++i) {
        int x = 6 + i * 11 + 1;
        uint16_t c = i < 10 ? GOOD : i < 16 ? WARN : BAD;
        canvas.fillRoundRect(x, 56, 9, 26, 2, i < lit ? c : PANEL);
    }
    uint32_t now = millis();
    bool inRange = f.lastRead && now - f.lastRead < 1500;
    canvas.setFont(&fonts::Font2);
    canvas.setTextDatum(middle_center);
    if (!reader::scanning()) {
        canvas.setTextColor(MUTED);
        canvas.drawString("Paused", 120, 96);
    } else if (inRange) {
        canvas.setTextColor(f.level > 75 ? BAD : f.level > 45 ? WARN : GOOD);
        canvas.drawString(f.level > 75 ? "Very close" : f.level > 45 ? "Close" : "In range", 120, 96);
    } else {
        canvas.setTextColor(MUTED);
        canvas.drawString(f.hunting ? "No tags nearby: sweep slowly"
                                    : f.lastRead ? "Lost it: keep sweeping" : "Not in range yet: sweep slowly", 120, 96);
    }
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(MUTED);
    canvas.drawString(String(session::findRate()) + " reads/s   power " + String(reader::power()) + " dBm", 120, 113);
    hint(String(reader::scanning() ? "SPACE pause" : "SPACE resume") + (f.hunting ? "  ENTER name" : "") + "  - = power  ` back");
}

enum MenuItem { M_SCAN, M_CURRENT, M_AUDIT, M_PAST, M_HUNT, M_FIND, M_SEARCH, M_ITEMS, M_WEB, M_HOME, M_WIFI_OFF, M_POWER, M_SOUND };

std::vector<String> menuItems()
{
    const auto& st = store::settings;
    return {"Scan",
            "Current Location: " + (st.hereLocation.length() ? st.hereLocation : String("not set")),
            session::audit.active ? "Audit (" + spotText(session::audit.location, session::audit.area, "all") + ")" : "Audit",
            "Past audits (" + String(audits::list.size()) + ")",
            "Hunt for tags",
            "Find a tag",
            session::search.active ? "Search (\"" + session::search.query + "\")" : "Search contents",
            "Items (" + String(store::items.size()) + ")",
            web::running() ? "Web page (Wi-Fi on)" : "Web page",
            st.networks.empty() ? String("Wi-Fi networks: none saved") : "Wi-Fi networks (" + String(st.networks.size()) + " saved)",
            web::running() ? "Turn Wi-Fi off" : "",
            "Power: " + String(reader::power()) + " dBm",
            String("Sound: ") + (st.sound ? "on" : "off")};
}

void drawMenu()
{
    header("MENU");
    auto items = menuItems();
    std::vector<int> shown;
    for (int i = 0; i < (int)items.size(); ++i) if (items[i].length()) shown.push_back(i);
    int selPos = std::find(shown.begin(), shown.end(), (int)menuSel) - shown.begin();
    const int rows = 5;
    int first = menuFirst;
    keepVisible(selPos, first, shown.size(), rows);
    menuFirst = first;
    canvas.setFont(&fonts::Font2);
    for (int r = 0; r < rows && first + r < (int)shown.size(); ++r) {
        int i = shown[first + r];
        int y = 17 + r * 21;
        bool sel = i == (int)menuSel;
        if (sel) canvas.fillRoundRect(2, y - 1, 234, 19, 3, PANEL);
        canvas.setTextDatum(top_left);
        canvas.setTextColor(sel ? ACCENT : INK);
        canvas.drawString(fit(items[i], 216), 10, y);
    }
    if ((int)shown.size() > rows) {
        int height = rows * 21, thumb = height * rows / shown.size();
        canvas.fillRect(238, 16, 2, height, PANEL);
        canvas.fillRect(238, 16 + (height - thumb) * first / (shown.size() - rows), 2, thumb, MUTED);
    }
    hint("; . move   ENTER choose   ` back");
}

void drawWeb()
{
    header("WEB PAGE");
    if (!web::running()) {
        centered("Wi-Fi did not start", 60, BAD);
        hint("` back");
        return;
    }
    canvas.fillRect(146, 16, 92, 92, INK);
    canvas.setTextDatum(top_left);
    if (web::home()) {
        String url = "http://" + shownIp() + "/";
        canvas.qrcode(url.c_str(), 148, 18, 88, 2);
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(web::homeConnected() ? MUTED : BAD);
        canvas.drawString(web::homeConnected() ? "On your network:" : "Reconnecting to:", 4, 18);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(INK);
        canvas.drawString(fit(shownSsid(), 138), 4, 28);
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(MUTED);
        canvas.drawString("Open on your computer:", 4, 50);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(ACCENT);
        canvas.drawString("tags.local", 4, 60);
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(MUTED);
        canvas.drawString("or", 4, 80);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(ACCENT);
        canvas.drawString(shownIp(), 18, 76);
    } else {
        String join = "WIFI:T:WPA;S:" + web::ssid() + ";P:" + web::password() + ";;";
        canvas.qrcode(join.c_str(), 148, 18, 88, 3);
        bool failed = web::homeFailReason().length() > 0;
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(failed ? WARN : MUTED);
        canvas.drawString(failed ? "Saved Wi-Fi failed. Hotspot:" : "1. Scan to join, or Wi-Fi:", 4, 18);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(INK);
        canvas.drawString(web::ssid(), 4, 28);
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(MUTED);
        canvas.drawString("password", 4, 47);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(INK);
        canvas.drawString(web::password(), 4, 56);
        canvas.setFont(&fonts::Font0);
        canvas.setTextColor(MUTED);
        canvas.drawString("2. Open in the browser:", 4, 76);
        canvas.setFont(&fonts::Font2);
        canvas.setTextColor(ACCENT);
        canvas.drawString(web::ip(), 4, 86);
    }
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(MUTED);
    int c = web::clients();
    String why = web::home() ? String() : web::homeFailReason();
    if (why.length() && !c) {
        canvas.setTextColor(WARN);
        canvas.drawString(fit(why, 232), 4, 112);
    } else {
        canvas.drawString(c ? String(c) + " connected" : (web::home() ? "" : "Nobody connected yet"), 4, 112);
    }
    hint("` back (Wi-Fi stays on)");
}

void drawWifiScan()
{
    header("WI-FI NETWORKS");
    unsigned count = networks.size() + 1;   // + "use the hotspot"
    unsigned first = netSel >= 5 ? netSel - 4 : 0;
    bool armed = netForgetArmedAt && millis() - netForgetArmedAt < 2000;
    for (unsigned r = 0; r < 5 && first + r < count; ++r) {
        unsigned i = first + r;
        int y = 16 + r * 21;
        bool sel = i == netSel;
        if (sel) canvas.fillRoundRect(2, y - 1, 236, 19, 3, PANEL);
        canvas.setTextDatum(top_left);
        canvas.setFont(&fonts::Font2);
        if (i == networks.size()) {
            canvas.setTextColor(sel ? ACCENT : MUTED);
            canvas.drawString("Use the hotspot this time", 10, y);
            continue;
        }
        const auto& n = networks[i];
        if (n.inRange) {
            int bars = n.rssi > -55 ? 4 : n.rssi > -67 ? 3 : n.rssi > -78 ? 2 : 1;
            for (int b = 0; b < 4; ++b)
                canvas.fillRect(222 + b * 4, y + 13 - (b + 1) * 3, 3, (b + 1) * 3, b < bars ? (sel ? ACCENT : INK) : PANEL);
        }
        int nameW = 206;
        if (n.saved) {
            canvas.fillCircle(5, y + 8, 2, n.connected ? GOOD : BAD);   // saved: green = connected now
            const auto* sv = store::networkBySsid(n.ssid);
            String right = sel && armed ? String("DEL again: forget") : sv && sv->location.length() ? sv->location
                                                                       : n.inRange ? String() : String("not in range");
            if (right.length()) {
                canvas.setFont(&fonts::Font0);
                right = fit(right, 90);
                canvas.setTextDatum(top_right);
                canvas.setTextColor(sel && armed ? WARN : MUTED);
                canvas.drawString(right, 216, y + 4);
                nameW -= canvas.textWidth(right) + 8;
                canvas.setTextDatum(top_left);
                canvas.setFont(&fonts::Font2);
            }
        }
        canvas.setTextColor(sel ? ACCENT : n.inRange ? INK : MUTED);
        canvas.drawString(fit((n.open ? "" : "* ") + n.ssid, nameW), 10, y);
    }
    if (networks.empty()) centered("No networks found", 80, MUTED);
    hint("; . move  ENTER choose  DEL forget  ` back");
}

void drawWifiLoc()
{
    header("WHERE IS THIS WI-FI?");
    drawSpots(spots(), netLocSel, netLocFirst, "No location", false);
    hint("ENTER save + join   ` back");
}

void drawWifiPass()
{
    header("HOME WI-FI");
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    canvas.setTextColor(MUTED);
    canvas.drawString("Password for", 4, 20);
    canvas.setFont(&fonts::Font2);
    canvas.setTextColor(INK);
    canvas.drawString(fit(netSsid, 232), 4, 30);
    drawField("", netPass, 52, true, 4);
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(MUTED);
    canvas.setTextDatum(top_left);
    canvas.drawString("Saved in the Cardputer's flash", 4, 84);
    hint("ENTER next   DEL erase   ` back");
}

void drawSearch()
{
    const auto& s = session::search;
    header("SEARCH");
    canvas.setTextDatum(top_left);
    canvas.setFont(&fonts::Font2);
    canvas.setTextColor(ACCENT);
    canvas.drawString(fit("\"" + s.query + "\"", 232), 4, 16);
    size_t found = 0;
    for (auto t : s.foundAt) found += t != 0;
    canvas.setFont(&fonts::Font0);
    canvas.setTextColor(MUTED);
    canvas.setTextDatum(top_right);
    canvas.drawString(String(found) + " of " + String(s.targets.size()) + " found", 236, 20);

    // The last tag read, while it's recent.
    uint32_t now = millis();
    if (s.lastAt && now - s.lastAt < 1500) {
        const store::Item* it = store::byEpc(s.lastEpc);
        String who = it ? it->name : store::newTagLabel(s.lastEpc);
        canvas.fillRoundRect(4, 36, 232, 30, 4, s.lastRight ? GOOD : PANEL);
        centered((s.lastRight ? "THIS ONE: " : "not this: ") + who, 51, s.lastRight ? BG : BAD);
    } else {
        centered(reader::scanning() ? "Sweep slowly past the shelves" : "Paused: SPACE to scan", 51, MUTED);
    }

    // The matching items, found ones ticked.
    canvas.setFont(&fonts::Font0);
    canvas.setTextDatum(top_left);
    for (size_t i = 0; i < s.targets.size() && i < 5; ++i) {
        const store::Item* it = store::byEpc(s.targets[i]);
        if (!it) continue;
        int y = 72 + (int)i * 10;
        bool hit = s.foundAt[i] != 0;
        canvas.setTextColor(hit ? GOOD : INK);
        canvas.drawString(hit ? "+" : "-", 6, y);
        canvas.drawString(fit(it->name, 110), 16, y);
        canvas.setTextColor(MUTED);
        canvas.drawString(fit(store::placeText(*it), 106), 130, y);
    }
    if (s.targets.size() > 5) {
        canvas.setTextColor(MUTED);
        canvas.drawString("+" + String(s.targets.size() - 5) + " more", 16, 122);
    }
    hint(String(reader::scanning() ? "SPACE pause" : "SPACE scan") + "  - = power  ` stop");
}

String searchText;   // what's typed on the Search contents screen (kept for next time)
int searchPick = -1;  // TAB-selected match on that screen; -1 = search them all
int searchFirst = 0;  // first match row shown

// The first contents line of `it` that contains `q`, or "".
String matchingLine(const store::Item& it, const String& q)
{
    String ql = q;
    ql.trim();
    ql.toLowerCase();
    int start = 0;
    while (ql.length() && start <= (int)it.contents.length()) {
        int nl = it.contents.indexOf('\n', start);
        if (nl < 0) nl = it.contents.length();
        String line = it.contents.substring(start, nl), low = line;
        low.toLowerCase();
        if (low.indexOf(ql) >= 0) return line;
        start = nl + 1;
    }
    return "";
}

void drawSearchEntry()
{
    header("SEARCH CONTENTS");
    drawField("", searchText, 17, true, 4);
    std::vector<const store::Item*> hits;
    String q = searchText;
    q.trim();
    if (q.length())
        for (const auto& it : store::items) if (store::contentsMatch(it, q)) hits.push_back(&it);
    canvas.setTextDatum(top_left);
    canvas.setFont(&fonts::Font0);
    if (!q.length()) {
        canvas.setTextColor(MUTED);
        canvas.drawString("Type what you're looking for,", 6, 50);
        canvas.drawString("e.g. HDMI or tape player. Every line of", 6, 62);
        canvas.drawString("every item's Contents is searched.", 6, 74);
    } else if (hits.empty()) {
        canvas.setTextColor(WARN);
        canvas.drawString("No contents line matches that", 6, 50);
    } else {
        if (searchPick >= (int)hits.size()) searchPick = -1;
        canvas.setTextColor(searchPick < 0 ? ACCENT : MUTED);
        canvas.drawString(searchPick < 0 ? String(hits.size()) + (hits.size() == 1 ? " item holds it (all):" : " items hold it (all):")
                                         : "Only item " + String(searchPick + 1) + " of " + String(hits.size()) + ":", 6, 44);
        const int rows = 3;
        int first = searchFirst;
        keepVisible(searchPick < 0 ? 0 : searchPick, first, hits.size(), rows);
        searchFirst = first;
        for (int r = 0; r < rows && first + r < (int)hits.size(); ++r) {
            int i = first + r;
            int y = 55 + r * 22;
            bool sel = i == searchPick;
            if (sel) canvas.fillRoundRect(2, y - 2, 234, 21, 3, PANEL);
            canvas.setTextColor(sel ? ACCENT : INK);
            canvas.drawString(fit(hits[i]->name, 120), 6, y);
            canvas.setTextColor(MUTED);
            canvas.setTextDatum(top_right);
            canvas.drawString(fit(store::placeText(*hits[i]), 108), 234, y);
            canvas.setTextDatum(top_left);
            canvas.setTextColor(sel ? INK : ACCENT);
            canvas.drawString(fit("  " + matchingLine(*hits[i], q), 226), 6, y + 10);
        }
        if ((int)hits.size() > rows) {
            canvas.setTextColor(MUTED);
            canvas.setTextDatum(top_right);
            canvas.drawString(String(first + 1) + "-" + String(std::min(first + rows, (int)hits.size())) + " of " + String(hits.size()), 234, 44);
            canvas.setTextDatum(top_left);
        }
    }
    hint(hits.empty() ? "type to search   ` back"
                      : searchPick < 0 ? "TAB pick one   ENTER search all   ` back" : "TAB next   ENTER search this one   ` back");
}

void draw()
{
    canvas.fillScreen(BG);
    switch (screen) {
        case Screen::Scan: drawScan(); break;
        case Screen::Edit: drawEdit(); break;
        case Screen::Picker: drawPicker(); break;
        case Screen::Details: drawDetails(); break;
        case Screen::AuditPick: drawAuditPick(); break;
        case Screen::Audit: drawAudit(); break;
        case Screen::PastAudits: drawPastAudits(); break;
        case Screen::CurrentPick: drawCurrentPick(); break;
        case Screen::Find: drawFind(); break;
        case Screen::SearchEntry: drawSearchEntry(); break;
        case Screen::Search: drawSearch(); break;
        case Screen::Menu: drawMenu(); break;
        case Screen::Web: drawWeb(); break;
        case Screen::WifiScan: drawWifiScan(); break;
        case Screen::WifiPass: drawWifiPass(); break;
        case Screen::WifiLoc: drawWifiLoc(); break;
    }
    drawToast();
    canvas.pushSprite(0, 0);
}

// Full-screen message for the few blocking steps (Wi-Fi scan and join).
void busy(const String& title, const String& text)
{
    canvas.fillScreen(BG);
    header(title);
    centered(text, 70, MUTED);
    canvas.pushSprite(0, 0);
}

// The start screen: the app's name, and what it's doing.
void splash(const String& text)
{
    canvas.fillScreen(BG);
    canvas.setTextDatum(middle_center);
    canvas.setFont(&fonts::Font2);
    canvas.setTextColor(MUTED);
    canvas.drawString("Cardputer ADV", 120, 30);
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    if (canvas.textWidth("RFID Tag 'n Track") > 232) canvas.setFont(&fonts::FreeSansBold9pt7b);
    canvas.setTextColor(ACCENT);
    canvas.drawString("RFID Tag 'n Track", 120, 56);
    canvas.fillRoundRect(60, 74, 120, 2, 1, PANEL);
    centered(text, 98, INK, &fonts::Font2);
    centered("v" APP_VERSION, 124, MUTED, &fonts::Font0);
    canvas.pushSprite(0, 0);
}

// --- actions ------------------------------------------------------------------

void startEdit(const String& epc, Screen back)
{
    editEpc = epc;
    const store::Item* it = store::byEpc(epc);
    editName = it ? it->name : String();
    editReturn = back;
    screen = Screen::Edit;
}

void commitEdit()
{
    String name = store::clean(editName, store::NAME_LEN);
    bool existing = store::byEpc(editEpc) != nullptr;
    if (!name.length() && !existing) { beep(300, 120); return; }
    if (!name.length()) {
        store::remove(editEpc);
        toast("Forgot that tag", MUTED);
    } else {
        const store::Item* before = store::byEpc(editEpc);
        if (before && before->name == name) { screen = editReturn; return; }   // unchanged: keep its date
        // The location stays as it was; a new tag gets the current one.
        String loc = before ? before->location : store::settings.hereLocation;
        store::Item& it = store::upsert(editEpc, name, loc);
        store::touch(it);
        if (store::notePlace(it.location, it.area)) store::savePlaces();
        beep(2600, 40);
        toast("Saved " + name, GOOD);
    }
    web::changed();
    if (!store::saveItems()) toast(store::ready ? "Flash write failed: not saved" : "No flash storage: lost at power-off", WARN);
    screen = editReturn;
}

// After joining a saved network: it becomes the most recent one, and its location (if it has one,
// and it still exists) the current location. Returns what to tell the user ("" = nothing new).
String afterJoin()
{
    if (!web::home()) return "";
    const store::WifiNet* n = store::networkBySsid(web::ssid());
    if (!n) return "";
    store::WifiNet net = *n;
    auto& st = store::settings;
    bool moved = st.networks[0].ssid != net.ssid;
    if (moved) store::rememberNetwork(net.ssid, net.pass, net.location);
    bool relocated = net.location.length() && !net.location.equalsIgnoreCase(st.hereLocation) &&
                     store::placeByName(net.location);
    if (relocated) {
        st.hereLocation = store::placeByName(net.location)->name;
        st.hereArea = "";
        web::changed();
    }
    if (moved || relocated) store::saveSettings();
    Serial.printf("[wifi] on %s (location %s): current location %s\n", net.ssid.c_str(),
                  net.location.length() ? net.location.c_str() : "none", relocated ? ("now " + st.hereLocation).c_str() : "unchanged");
    return relocated ? "Location: " + st.hereLocation + " (on " + net.ssid + ")" : String();
}

void openWeb(const String& only = "")
{
    const auto& nets = store::settings.networks;
    if (only.length()) busy("WEB PAGE", "Joining " + only + "...");
    else if (nets.size() == 1) busy("WEB PAGE", "Joining " + nets[0].ssid + "...");
    else if (nets.size() > 1) busy("WEB PAGE", "Looking for saved Wi-Fi...");
    else busy("WEB PAGE", "Starting Wi-Fi...");
    screen = Screen::Web;
    if (!web::start(only)) { toast("Wi-Fi failed to start", BAD); return; }
    String moved = afterJoin();
    if (moved.length()) toast(moved, GOOD);
}

void scanNetworks()
{
    busy("WI-FI NETWORKS", "Scanning...");
    // On a saved network, scan without leaving it (so it shows as connected, and backing out keeps
    // the page up). The hotspot has to stop for a scan.
    bool stay = web::running() && web::home() && web::homeConnected();
    String connected = stay ? web::ssid() : String();
    if (!stay) {
        web::stop();
        WiFi.mode(WIFI_STA);
    }
    int n = WiFi.scanNetworks();
    networks.clear();
    for (int i = 0; i < n; ++i) {
        String ssid = WiFi.SSID(i);
        if (!ssid.length()) continue;
        bool dup = false;
        for (auto& e : networks) if (e.ssid == ssid) { dup = true; e.rssi = std::max(e.rssi, (int)WiFi.RSSI(i)); }
        if (!dup)
            networks.push_back({ssid, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN,
                                store::networkBySsid(ssid) != nullptr, true, ssid == connected});
    }
    WiFi.scanDelete();
    if (!stay) WiFi.mode(WIFI_OFF);
    for (const auto& sv : store::settings.networks) {
        bool here = false;
        for (const auto& e : networks) here |= e.ssid == sv.ssid;
        if (!here) networks.push_back({sv.ssid, -999, !sv.pass.length(), true, false, sv.ssid == connected});
    }
    // Saved networks first (the connected one at the very top), then the rest by signal.
    std::stable_sort(networks.begin(), networks.end(), [](const Network& a, const Network& b) {
        if (a.connected != b.connected) return a.connected;
        if (a.saved != b.saved) return a.saved;
        return a.rssi > b.rssi;
    });
    netSel = 0;
    netForgetArmedAt = 0;
    screen = Screen::WifiScan;
}

// Next step after choosing a network (and typing its password): where it is.
void pickNetworkLocation()
{
    const store::WifiNet* sv = store::networkBySsid(netSsid);
    auto v = spots();
    netLocSel = spotIndex(v, sv ? sv->location : store::settings.hereLocation, "");
    netLocFirst = 0;
    screen = Screen::WifiLoc;
}

void changePower(int delta)
{
    int want = constrain(reader::power() + delta, reader::MIN_POWER, reader::MAX_POWER);
    if (want == reader::power()) { beep(300, 60); return; }
    if (reader::setPower(want)) {
        store::settings.power = want;
        store::saveSettings();
    } else {
        toast("Reader didn't accept the power change", BAD);
    }
    dirty = true;
}

void startFind(const String& epc)
{
    session::startFind(epc);
    nextFindBeep = 0;
    screen = Screen::Find;
    setScanning(true);
}

void startSearch(const String& query, const String& onlyEpc = "")
{
    if (!session::startSearch(query, onlyEpc)) { toast("Nothing's contents match \"" + query + "\"", WARN); return; }
    lastRightBeep = lastWrongBeep = 0;
    wrongBeeped.clear();
    M5Cardputer.Speaker.setVolume(SEARCH_VOLUME);
    M5Cardputer.Speaker.setChannelVolume(CH_RIGHT, RIGHT_CH_VOLUME);
    M5Cardputer.Speaker.setChannelVolume(CH_WRONG, WRONG_CH_VOLUME);
    screen = Screen::Search;
    setScanning(true);
    web::changed();
}

void stopSearch()
{
    session::stopSearch();
    setScanning(false);
    pattern.clear();
    M5Cardputer.Speaker.setVolume(NORMAL_VOLUME);
    M5Cardputer.Speaker.setChannelVolume(CH_RIGHT, 255);   // other beeps may land on these channels
    M5Cardputer.Speaker.setChannelVolume(CH_WRONG, 255);
    if (screen == Screen::Search) screen = Screen::Scan;
    dirty = true;
}

void startAudit(const String& location, const String& area, const String& name = "")
{
    session::startAudit(location, area, name);
    lastAuditSave = millis();
    auditTab = 0;
    auditFirst = 0;
    auditCompleteBeeped = false;
    screen = Screen::Audit;
    setScanning(true);
    web::changed();
}

void finishAudit()
{
    bool empty = session::audit.got.empty();
    if (!session::finishAudit() && store::ready) toast("Couldn't save the audit", WARN);
    else if (empty) toast("Nothing was scanned: audit not saved", MUTED);
    else toast("Audit saved", GOOD);
    setScanning(false);
    if (screen == Screen::Audit) { screen = Screen::Menu; menuSel = M_PAST; pastSel = 0; }
    web::changed();
}

// --- keys ---------------------------------------------------------------------

void handleKeys()
{
    if (!M5Cardputer.Keyboard.isChange() || !M5Cardputer.Keyboard.isPressed()) return;
    auto k = M5Cardputer.Keyboard.keysState();
    bool back = false, up = false, down = false, left = false, right = false;
    // M5Cardputer 1.1.1 has no fn layer: arrows come as HID codes on some
    // builds, otherwise as the ; . , / keys printed with arrows.
    for (auto h : k.hid_keys) { back |= h == 0x29; up |= h == 0x52; down |= h == 0x51; left |= h == 0x50; right |= h == 0x4f; }
    for (char c : k.word) back |= c == '`';
    dirty = true;

    // Text entry screens take every printable key.
    if (screen == Screen::Edit) {
        if (back) { screen = editReturn; return; }
        if (k.del && editName.length()) editName.remove(editName.length() - 1);
        for (char c : k.word)
            if (c >= 32 && c <= 126 && c != '`' && editName.length() < store::NAME_LEN) editName += c;
        if (k.enter) commitEdit();
        return;
    }

    if (screen == Screen::WifiPass) {
        if (back) { screen = Screen::WifiScan; return; }
        if (k.del && netPass.length()) netPass.remove(netPass.length() - 1);
        for (char c : k.word) if (c >= 32 && c <= 126 && netPass.length() < 63) netPass += c;
        if (k.enter) pickNetworkLocation();
        return;
    }

    if (screen == Screen::WifiLoc) {
        auto choices = spots();
        if (back) { screen = netOpen ? Screen::WifiScan : Screen::WifiPass; return; }
        if (up && netLocSel > 0) netLocSel--;
        if (down && netLocSel + 1 < (int)choices.size()) netLocSel++;
        if (k.enter) {
            const Spot& sp = choices[std::min(netLocSel, (int)choices.size() - 1)];
            store::rememberNetwork(netSsid, netPass, sp.location);
            if (!store::saveSettings()) toast("Not saved: no flash storage", WARN);
            web::stop();
            openWeb(netSsid);
        }
        return;
    }

    if (screen == Screen::Picker) {
        auto list = pickList();
        if (back) { screen = pickFor == PickFor::Find ? Screen::Menu : Screen::Menu; return; }
        // Typing filters; the arrow keys (fn + ; .) or HID arrows move.
        if (up && pickSel > 0) { pickSel--; return; }
        if (down && pickSel + 1 < (int)list.size()) { pickSel++; return; }
        if (k.del && pickFilter.length()) { pickFilter.remove(pickFilter.length() - 1); pickSel = 0; return; }
        if (k.tab && !list.empty()) {
            openDetails(list[std::min(pickSel, (int)list.size() - 1)]->epc, Screen::Picker);
            return;
        }
        if (k.enter && !list.empty()) {
            const String epc = list[std::min(pickSel, (int)list.size() - 1)]->epc;
            if (pickFor == PickFor::Find) startFind(epc);
            else openDetails(epc, Screen::Picker);
            return;
        }
        for (char c : k.word) {
            if (c == ';' || c == '<' || c == ',') { if (pickSel > 0) pickSel--; }   // , (the < key) goes up too
            else if (c == '.' || c == '>') { if (pickSel + 1 < (int)list.size()) pickSel++; }
            else if (c >= 32 && c <= 126 && c != '/' && pickFilter.length() < 16) { pickFilter += c; pickSel = 0; }
        }
        return;
    }

    // ; . , / carry the arrows; < and > (shift , .) also move up and down in lists.
    for (char c : k.word) { up |= c == ';' || c == '<'; down |= c == '.' || c == '>'; left |= c == ','; right |= c == '/'; }
    bool space = k.space;

    if (screen == Screen::Details) {
        bool find = false;
        for (char c : k.word) find |= c == 'f' || c == 'F';
        if (back || k.tab) { screen = detailReturn; return; }
        for (char c : k.word) up |= c == '<';
        up |= left;                       // , and < also go up
        if (up && detailFirst > 0) detailFirst--;
        if (down) detailFirst++;   // clamped when drawn
        if (k.enter) { startEdit(detailEpc, Screen::Details); return; }
        if (find) { startFind(detailEpc); return; }
        return;
    }

    if (screen == Screen::Scan) {
        up |= left;                       // , (the < key) also goes up
        const int n = session::seen.size();
        int sel = 0;
        if (selEpc.length())
            for (int i = 0; i < n; ++i) if (session::seen[n - 1 - i].epc == selEpc) sel = i;
        if ((up || down) && n) {
            sel = up ? std::max(0, sel - 1) : std::min(n - 1, sel + 1);
            selEpc = sel == 0 ? String() : session::seen[n - 1 - sel].epc;
            return;
        }
        if (space) { setScanning(!reader::scanning()); return; }
        if (k.enter && n) {
            const String& epc = session::seen[n - 1 - sel].epc;
            if (store::byEpc(epc)) openDetails(epc, Screen::Scan);   // known: view; new: name it
            else startEdit(epc, Screen::Scan);
            return;
        }
        if (k.del && n) {
            if (clearArmedAt && millis() - clearArmedAt < 2000) {
                session::clear();
                selEpc = "";
                scanFirst = 0;
                clearArmedAt = 0;
                web::changed();
            } else {
                clearArmedAt = millis();
            }
            return;
        }
        if (k.tab || back) { screen = Screen::Menu; menuSel = M_SCAN; }
        return;
    }

    // Lists without left/right: , (the left-arrow key) also goes up.
    if (screen == Screen::AuditPick || screen == Screen::CurrentPick || screen == Screen::PastAudits ||
        screen == Screen::WifiLoc || screen == Screen::WifiScan) up |= left;

    if (screen == Screen::AuditPick) {
        auto choices = spots();
        if (back) { screen = Screen::Menu; return; }
        if (store::items.empty()) return;
        if (up && auditPickSel > 0) auditPickSel--;
        if (down && auditPickSel + 1 < (int)choices.size()) auditPickSel++;
        if (k.enter) {
            const Spot& sp = choices[std::min(auditPickSel, (int)choices.size() - 1)];
            startAudit(sp.location, sp.area);
        }
        return;
    }

    if (screen == Screen::CurrentPick) {
        auto choices = spots();
        if (back) { screen = Screen::Menu; return; }
        if (up && currentSel > 0) currentSel--;
        if (down && currentSel + 1 < (int)choices.size()) currentSel++;
        if (k.enter) {
            const Spot& sp = choices[std::min(currentSel, (int)choices.size() - 1)];
            store::settings.hereLocation = sp.location;
            store::settings.hereArea = "";
            store::saveSettings();
            web::changed();
            toast(sp.location.length() ? "Location: " + sp.location : "Location cleared", GOOD);
            screen = Screen::Menu;
        }
        return;
    }

    if (screen == Screen::PastAudits) {
        if (back) { screen = Screen::Menu; return; }
        int n = audits::list.size();
        if (up && pastSel > 0) { pastSel--; pastDeleteArmedAt = 0; }
        if (down && pastSel + 1 < n) { pastSel++; pastDeleteArmedAt = 0; }
        if (k.del && n) {
            if (pastDeleteArmedAt && millis() - pastDeleteArmedAt < 2000) {
                String id = audits::list[std::min(pastSel, n - 1)].id;
                if (session::audit.active && session::audit.id == id) { session::audit = session::Audit{}; setScanning(false); }
                audits::remove(id);
                pastDeleteArmedAt = 0;
                toast("Audit deleted", MUTED);
                web::changed();
            } else {
                pastDeleteArmedAt = millis();
            }
        }
        return;
    }

    if (screen == Screen::Audit) {
        if (back || k.tab) { screen = Screen::Menu; menuSel = M_AUDIT; return; }
        if (space) { setScanning(!reader::scanning()); return; }
        if (k.del) { finishAudit(); return; }
        if (left) { auditTab = (auditTab + 2) % 3; auditFirst = 0; }
        if (right) { auditTab = (auditTab + 1) % 3; auditFirst = 0; }
        if (up && auditFirst > 0) auditFirst--;
        if (down) auditFirst++;   // clamped when drawn
        return;
    }

    if (screen == Screen::SearchEntry) {
        if (back) { screen = Screen::Menu; return; }
        String q = searchText;
        q.trim();
        std::vector<String> hits;
        for (const auto& it : store::items) if (q.length() && store::contentsMatch(it, q)) hits.push_back(it.epc);
        if (k.tab) {
            // Through the matches one at a time, then back to "all of them".
            if (!hits.empty()) searchPick = searchPick + 1 >= (int)hits.size() ? -1 : searchPick + 1;
            return;
        }
        if (k.enter) {
            if (hits.empty()) { beep(300, 120); return; }
            startSearch(q, searchPick >= 0 && searchPick < (int)hits.size() ? hits[searchPick] : String());
            return;
        }
        bool typed = false;
        if (k.del && searchText.length()) { searchText.remove(searchText.length() - 1); typed = true; }
        for (char c : k.word)
            if (c >= 32 && c <= 126 && c != '`' && searchText.length() < 40) { searchText += c; typed = true; }
        if (typed) { searchPick = -1; searchFirst = 0; }
        return;
    }

    if (screen == Screen::Search) {
        if (back || k.tab) { stopSearch(); screen = Screen::Menu; menuSel = M_SEARCH; return; }
        if (space) { setScanning(!reader::scanning()); return; }
        for (char c : k.word) {
            if (c == '-' || c == '_') changePower(-1);
            if (c == '=' || c == '+') changePower(+1);
        }
        return;
    }

    if (screen == Screen::Find) {
        if (back || k.tab) {
            menuSel = session::finder.hunting ? M_HUNT : M_FIND;
            session::stopFind();
            screen = Screen::Menu;
            return;
        }
        if (space) { setScanning(!reader::scanning()); return; }
        if (k.enter && session::finder.hunting && session::finder.epc.length()) {
            startEdit(session::finder.epc, Screen::Find);
            return;
        }
        for (char c : k.word) {
            if (c == '-' || c == '_') changePower(-1);
            if (c == '=' || c == '+') changePower(+1);
        }
        return;
    }

    if (screen == Screen::WifiScan) {
        unsigned count = networks.size() + 1;
        if (back) { screen = Screen::Menu; return; }
        if (up) { netSel = (netSel + count - 1) % count; netForgetArmedAt = 0; }
        if (down) { netSel = (netSel + 1) % count; netForgetArmedAt = 0; }
        if (k.del && netSel < networks.size() && networks[netSel].saved) {
            if (netForgetArmedAt && millis() - netForgetArmedAt < 2000) {
                store::forgetNetwork(networks[netSel].ssid);
                store::saveSettings();
                toast("Forgot " + networks[netSel].ssid, MUTED);
                if (networks[netSel].inRange) networks[netSel].saved = false;
                else { networks.erase(networks.begin() + netSel); if (netSel > networks.size()) netSel = networks.size(); }
                netForgetArmedAt = 0;
            } else {
                netForgetArmedAt = millis();
            }
            return;
        }
        if (k.enter) {
            netForgetArmedAt = 0;
            if (netSel == networks.size()) {
                web::stop();
                busy("WEB PAGE", "Starting hotspot...");
                if (!web::start("", true)) toast("Wi-Fi failed to start", BAD);
                screen = Screen::Web;
                return;
            }
            const auto& n = networks[netSel];
            const store::WifiNet* sv = store::networkBySsid(n.ssid);
            netSsid = n.ssid;
            netPass = sv ? sv->pass : "";
            netOpen = n.open;
            if (n.open) pickNetworkLocation();
            else screen = Screen::WifiPass;
        }
        return;
    }

    if (screen == Screen::Menu) {
        auto items = menuItems();
        auto step = [&](int d) {
            do menuSel = (menuSel + items.size() + d) % items.size();
            while (!items[menuSel].length());
        };
        if (back || k.tab) { screen = Screen::Scan; return; }
        for (char c : k.word) up |= c == '<';
        up |= left;                       // , and < also go up
        if (up) step(-1);
        if (down) step(1);
        if (k.enter) {
            switch (menuSel) {
                case M_SCAN: screen = Screen::Scan; break;
                case M_AUDIT:
                    if (session::audit.active) screen = Screen::Audit;
                    else if (store::settings.hereLocation.length() && !store::items.empty())
                        startAudit(store::settings.hereLocation, "");   // you're at the current location
                    else {
                        auto v = spots();
                        auditPickSel = spotIndex(v, store::settings.hereLocation, store::settings.hereArea);
                        auditPickFirst = 0;
                        screen = Screen::AuditPick;
                    }
                    break;
                case M_CURRENT: {
                    auto v = spots();
                    currentSel = spotIndex(v, store::settings.hereLocation, store::settings.hereArea);
                    currentFirst = 0;
                    screen = Screen::CurrentPick;
                    break;
                }
                case M_PAST: pastSel = 0; pastFirst = 0; pastDeleteArmedAt = 0; screen = Screen::PastAudits; break;
                case M_HUNT:
                    session::startHunt();
                    nextFindBeep = 0;
                    screen = Screen::Find;
                    setScanning(true);
                    break;
                case M_FIND: pickFor = PickFor::Find; pickFilter = ""; pickSel = 0; screen = Screen::Picker; break;
                case M_SEARCH:
                    if (session::search.active) screen = Screen::Search;
                    else screen = Screen::SearchEntry;
                    break;
                case M_ITEMS: pickFor = PickFor::Edit; pickFilter = ""; pickSel = 0; screen = Screen::Picker; break;
                case M_WEB: openWeb(); break;
                case M_HOME: scanNetworks(); break;
                case M_WIFI_OFF: web::stop(); menuSel = M_WEB; toast("Wi-Fi off", MUTED); break;
                case M_POWER: {
                    // 20 -> 15 -> 10 -> 5 -> 20. Lower power shortens the range,
                    // which helps when tags are packed close together.
                    int p = reader::power();
                    int next = p > 15 ? 15 : p > 10 ? 10 : p > 5 ? 5 : 20;
                    changePower(next - p);
                    break;
                }
                case M_SOUND:
                    store::settings.sound = !store::settings.sound;
                    store::saveSettings();
                    break;
            }
        }
        // DEL on a running audit finishes (and saves) it.
        if (k.del && menuSel == M_AUDIT && session::audit.active) finishAudit();
        return;
    }

    if (screen == Screen::Web) {
        if (back || k.enter || k.tab) { screen = Screen::Menu; return; }
    }
}

// Geiger-style clicks on the Find screen: faster and higher as it gets closer.
void serviceFindBeep()
{
    if (screen != Screen::Find || !reader::scanning()) return;
    const auto& f = session::finder;
    uint32_t now = millis();
    if (!f.lastRead || now - f.lastRead > 1500 || f.level < 1) return;
    if (now < nextFindBeep) return;
    beep(900 + (int)(f.level * 25), 25);
    nextFindBeep = now + 900 - (uint32_t)(f.level * 8.4f);
}

void serviceAuditComplete()
{
    if (screen != Screen::Audit || auditCompleteBeeped) return;
    size_t found, total, extra;
    session::auditCounts(found, total, extra);
    if (!total || found < total) return;
    auditCompleteBeeped = true;
    auditTab = 1;
    toast("Everything on the list is here", GOOD);
    if (store::settings.sound) {
        for (int f : {1800, 2400, 3000}) { M5Cardputer.Speaker.tone(f, 70); delay(90); }
    }
}


// --- USB serial console (diagnostics) -------------------------------------------
//
// 115200 baud on the Cardputer's USB port. "sweep" tries every antenna port and
// link profile with a tag held still, and keeps the one that reads best. Hold
// the tag well inside range (about 10 cm, in front of the patch): at the edge
// of range the counts are noise and it can pick the worst profile.

void consoleInfo()
{
    Serial.printf("reader %s alive=%d power=%d antenna=%d profile=%02X scanning=%d\n", reader::version().c_str(),
                  reader::alive(), reader::power(), reader::antenna(), reader::profile() & 0xFF, reader::scanning());
    Serial.printf("saved: power=%d antenna=%d profile=%d  storage=%d items=%u seen=%u\n", store::settings.power,
                  store::settings.antenna, store::settings.profile, store::ready, (unsigned)store::items.size(),
                  (unsigned)session::seen.size());
}

uint32_t countReads(uint32_t ms)
{
    uint32_t start = tagReads, until = millis() + ms;
    reader::start();
    while (millis() < until) { reader::poll(); delay(1); }
    reader::stop();
    uint32_t settle = millis() + 200;
    while (millis() < settle) { reader::poll(); delay(1); }
    return tagReads - start;
}

void consoleSweep(uint32_t secs)
{
    bool wasScanning = reader::scanning();
    reader::stop();
    busy("TUNING", "Hold a tag still near the cap...");
    Serial.printf("sweep: %lus per setting, keep the tag still\n", (unsigned long)secs);
    int bestAnt = -1, bestProf = -1;
    uint32_t best = 0;
    for (int ant = 0; ant < 2; ++ant) {
        if (!reader::setAntenna(ant)) { Serial.printf("  antenna %d rejected\n", ant); continue; }
        for (int prof = 0xD0; prof <= 0xD3; ++prof) {
            if (!reader::setProfile(prof)) { Serial.printf("  ant %d profile %02X rejected\n", ant, prof); continue; }
            busy("TUNING", "Antenna " + String(ant + 1) + ", profile " + String(prof, HEX) + "...");
            uint32_t n = countReads(secs * 1000);
            Serial.printf("  ant %d profile %02X: %lu reads (%.1f/s)\n", ant, prof, (unsigned long)n, n / (float)secs);
            if (n > best) { best = n; bestAnt = ant; bestProf = prof; }
        }
    }
    if (bestAnt >= 0) {
        reader::setAntenna(bestAnt);
        reader::setProfile(bestProf);
        store::settings.antenna = bestAnt;
        store::settings.profile = bestProf;
        store::saveSettings();
        Serial.printf("best: antenna %d profile %02X (%lu reads), saved\n", bestAnt, bestProf, (unsigned long)best);
        toast("Tuned: antenna " + String(bestAnt + 1) + ", profile " + String(bestProf, HEX), GOOD);
    } else {
        Serial.println("no reads at all: settings unchanged");
        if (store::settings.antenna >= 0) reader::setAntenna(store::settings.antenna);
        if (store::settings.profile >= 0) reader::setProfile(store::settings.profile);
        toast("Tuning saw no tags", WARN);
    }
    if (wasScanning) reader::start();
    dirty = true;
}

void serviceConsole()
{
    static String line;
    while (Serial.available()) {
        char c = Serial.read();
        if (c != '\n' && c != '\r') { if (line.length() < 120) line += c; continue; }
        line.trim();
        if (!line.length()) continue;
        String cmd = line, arg;
        int sp = line.indexOf(' ');
        if (sp > 0) { cmd = line.substring(0, sp); arg = line.substring(sp + 1); arg.trim(); }
        line = "";
        if (cmd == "info") consoleInfo();
        // Saved Wi-Fi networks. Fields are tab-separated (SSIDs may hold spaces):
        //   nets                            list (passwords not shown)
        //   netadd SSID<TAB>PASS<TAB>LOC    add or replace; LOC must be a location, or empty
        //   netloc SSID<TAB>LOC             link (or, with no LOC, unlink) a saved network
        //   netdel SSID                     forget it
        else if (cmd == "nets") {
            Serial.printf("current location: %s\n", store::settings.hereLocation.c_str());
            for (const auto& n : store::settings.networks)
                Serial.printf("net: %s | location %s | pw %u chars\n", n.ssid.c_str(),
                              n.location.length() ? n.location.c_str() : "(none)", n.pass.length());
        } else if (cmd == "netadd" || cmd == "netloc") {
            std::vector<String> f;
            int from = 0;
            for (;;) {
                int t = arg.indexOf('\t', from);
                f.push_back(arg.substring(from, t < 0 ? arg.length() : t));
                if (t < 0) break;
                from = t + 1;
            }
            bool add = cmd == "netadd";
            String ssid = f[0], pass = add && f.size() > 1 ? f[1] : String();
            String loc = f.size() > (add ? 2u : 1u) ? f[add ? 2 : 1] : String();
            loc.trim();
            const store::Place* pl = loc.length() ? store::placeByName(loc) : nullptr;
            const store::WifiNet* old = store::networkBySsid(ssid);
            if (!ssid.length()) Serial.println("netadd: no SSID");
            else if (loc.length() && !pl) Serial.printf("%s: no location named %s\n", cmd.c_str(), loc.c_str());
            else if (!add && !old) Serial.printf("netloc: %s isn't saved\n", ssid.c_str());
            else {
                if (add) store::rememberNetwork(ssid, pass, pl ? pl->name : String());
                else const_cast<store::WifiNet*>(old)->location = pl ? pl->name : String();
                Serial.printf("%s %s: %s\n", cmd.c_str(), ssid.c_str(), store::saveSettings() ? "saved" : "save failed");
            }
        } else if (cmd == "netdel") {
            bool ok = store::forgetNetwork(arg);
            Serial.printf("netdel %s: %s\n", arg.c_str(), ok ? (store::saveSettings() ? "forgotten" : "save failed") : "not saved");
        }
        else if (cmd == "ant") Serial.printf("antenna %ld: %s\n", arg.toInt(), reader::setAntenna(arg.toInt()) ? "ok" : "rejected");
        else if (cmd == "prof") {
            int p = strtol(arg.c_str(), nullptr, 16);
            Serial.printf("profile %02X: %s\n", p, reader::setProfile(p) ? "ok" : "rejected");
        } else if (cmd == "pow") Serial.printf("power %ld: %s\n", arg.toInt(), reader::setPower(arg.toInt()) ? "ok" : "rejected");
        else if (cmd == "save") {
            store::settings.power = reader::power();
            store::settings.antenna = reader::antenna();
            store::settings.profile = reader::profile();
            Serial.println(store::saveSettings() ? "saved" : "save failed");
        } else if (cmd == "count") {
            uint32_t secs = arg.length() ? arg.toInt() : 3;
            Serial.printf("%lu reads in %lus\n", (unsigned long)countReads(secs * 1000), (unsigned long)secs);
        } else if (cmd == "sweep") consoleSweep(arg.length() ? arg.toInt() : 3);
        else if (cmd == "demo") {
            demoNames = arg != "off";
            Serial.printf("demo names %s\n", demoNames ? "on (MyHomeWiFi, 192.168.1.50)" : "off");
        } else if (cmd == "splash") {   // shows the start screen for 15 s, for /screen.bmp
            splash(arg.length() ? arg : String("Starting..."));
            frozenUntil = millis() + 15000;
            Serial.println("start screen held for 15 s");
        }
        else if (cmd == "i2c") {
            // Grove port (Port A): G2 SDA, G1 SCL. An M5Stack RFID2 answers at 0x28.
            if (arg == "swap") { M5.Ex_I2C.release(); M5.Ex_I2C.begin(I2C_NUM_0, 1, 2); }
            else if (arg == "std" || !M5.Ex_I2C.isEnabled()) { M5.Ex_I2C.release(); M5.Ex_I2C.begin(I2C_NUM_0, 2, 1); }
            Serial.printf("Ex_I2C port %d sda %d scl %d:", M5.Ex_I2C.getPort(), M5.Ex_I2C.getSDA(), M5.Ex_I2C.getSCL());
            bool found[120] = {};
            M5.Ex_I2C.scanID(found);
            for (int a = 8; a < 120; ++a) if (found[a]) Serial.printf(" 0x%02X", a);
            Serial.println();
        }
        else if (cmd == "echo") { reader::echo = arg != "off"; Serial.printf("echo %s\n", reader::echo ? "on" : "off"); }
        else if (cmd == "raw") {
            // raw <cmd> [data bytes], all hex
            uint8_t b[16];
            size_t n = 0;
            char* p = (char*)arg.c_str();
            while (*p && n < sizeof b) {
                char* end;
                long v = strtol(p, &end, 16);
                if (end == p) break;
                b[n++] = v;
                p = end;
            }
            if (!n) { Serial.println("raw <cmd> [data...] in hex"); continue; }
            bool was = reader::echo;
            reader::echo = true;
            int st = reader::command(b[0], b + 1, n - 1, 1500);
            reader::echo = was;
            Serial.printf("status %d\n", st);
        } else Serial.println("commands: info, i2c, ant N, prof D0..D3, pow 5..20, save, count [s], sweep [s], raw CMD [data], echo on|off");
    }
}

}  // namespace

void setup()
{
    auto cfg = M5.config();
    cfg.fallback_board = m5::board_t::board_M5CardputerADV;
    M5Cardputer.begin(cfg, true);
    M5Cardputer.Display.setRotation(1);
    M5Cardputer.Speaker.setVolume(NORMAL_VOLUME);
    canvas.setColorDepth(16);
    canvas.createSprite(240, 135);
    web::screenRow = [](int y, uint8_t* rgb) { canvas.readRectRGB(0, y, web::SCREEN_W, 1, rgb); };
    splash("Starting...");

    if (!store::begin()) toast("Flash storage unavailable: names won't be saved", WARN);
    audits::begin();
    Serial.begin(115200);
    // Don't load or save the Wi-Fi driver's settings in NVS: the partition is shared with M5Launcher,
    // whose newer IDF stores them in a format this IDF 4.4 build may misread.
    WiFi.persistent(false);
    if (!reader::begin(onTag, store::settings.antenna, store::settings.profile)) toast("UHF reader not responding: check the cap", BAD);
    else if (reader::power() != store::settings.power) reader::setPower(store::settings.power);
    battery = M5Cardputer.Power.getBatteryLevel();
    batteryAt = millis();
    // With networks saved, be on one from boot so the page is always reachable. The current
    // location's network is tried first; finding another saved one moves the current location there.
    const auto& nets = store::settings.networks;
    if (!nets.empty()) {
        splash(nets.size() == 1 ? "Joining " + nets[0].ssid + "..." : String("Looking for saved Wi-Fi..."));
        if (!web::start()) toast("Wi-Fi failed to start", BAD);
        else if (!web::home()) toast("Couldn't join: " + web::homeFailReason(), WARN);
        else {
            String moved = afterJoin();
            toast(moved.length() ? moved : "Web: tags.local  (" + shownIp() + ")", GOOD);
        }
    }
}

void loop()
{
    M5Cardputer.update();
    handleKeys();
    reader::poll();
    serviceConsole();
    web::handle();
    if (web::requestScan >= 0) { setScanning(web::requestScan == 1); web::requestScan = -1; }
    if (web::requestSearch >= 0) {
        if (web::requestSearch == 1) startSearch(web::requestSearchQuery, web::requestSearchEpc);
        else stopSearch();
        web::requestSearch = -1;
    }
    if (web::requestAudit >= 0) {
        if (web::requestAudit == 1) startAudit(web::requestAuditLocation, web::requestAuditArea, web::requestAuditName);
        else finishAudit();
        web::requestAudit = -1;
    }
    // Items an audit moved to its location: save them and say so.
    if (!session::audit.justMoved.empty()) {
        auto& jm = session::audit.justMoved;
        toast(jm.size() == 1 ? "Moved " + jm[0] + " to " + session::audit.location
                             : "Moved " + String(jm.size()) + " items to " + session::audit.location, WARN);
        jm.clear();
        store::saveItems();
        web::changed();
    }
    // A running audit is saved every few seconds, so a power cut loses little.
    if (session::audit.active && session::audit.dirty && millis() - lastAuditSave > 3000) {
        lastAuditSave = millis();
        session::saveAudit();
    }
    session::updateFind();
    serviceFindBeep();
    servicePattern();
    // Edits made before the clock was set get their time once it is.
    static uint32_t lastStampCheck = 0;
    if (millis() - lastStampCheck > 1000) {
        lastStampCheck = millis();
        if (store::stampPending()) { store::saveItems(); web::changed(); }
        if (audits::dateUndated()) web::changed();
    }
    serviceAuditComplete();
    if (millis() - batteryAt > 10000) {
        batteryAt = millis();
        battery = M5Cardputer.Power.getBatteryLevel();
        dirty = true;
    }
    // Tag reads arrive up to ~40/s; cap redraws at ~12/s. Screens with a
    // blinking cursor, a live meter or scanning status redraw on a timer.
    static uint32_t lastDraw = 0;
    uint32_t now = millis();
    bool live = reader::scanning() || screen == Screen::Edit || screen == Screen::WifiPass ||
                screen == Screen::Picker || screen == Screen::Web || screen == Screen::SearchEntry ||
                now < toastUntil + 100;
    uint32_t gap = dirty ? 80 : live ? 250 : 1000000;
    if ((screen == Screen::Find || screen == Screen::Search) && reader::scanning()) gap = 60;
    if (now < frozenUntil) gap = 1000000;
    if (now - lastDraw >= gap) {
        draw();
        dirty = false;
        lastDraw = now;
    }
    delay(1);
}
