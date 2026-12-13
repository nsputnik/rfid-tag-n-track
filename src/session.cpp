#include "session.h"

#include <algorithm>

#include "audits.h"
#include "store.h"

namespace session {
void noteAudit(const String& epc);

std::vector<Seen> seen;
Audit audit;
Finder finder;
Search search;

size_t startSearch(const String& query, const String& onlyEpc)
{
    search = Search{};
    search.query = query;
    search.query.trim();
    for (const auto& it : store::items)
        if (store::contentsMatch(it, search.query) && (!onlyEpc.length() || it.epc == onlyEpc)) search.targets.push_back(it.epc);
    search.foundAt.assign(search.targets.size(), 0);
    search.active = !search.targets.empty();
    return search.targets.size();
}

void stopSearch() { search.active = false; }

int searchRead(const String& epc)
{
    if (!search.active) return -1;
    uint32_t now = millis();
    search.lastEpc = epc;
    search.lastAt = now;
    search.lastRight = false;
    for (size_t i = 0; i < search.targets.size(); ++i)
        if (search.targets[i] == epc) { search.foundAt[i] = now; search.lastRight = true; }
    return search.lastRight ? 1 : 0;
}

namespace {
struct HuntTag { String epc; Ring ring; uint32_t last; int rssi; };
std::vector<HuntTag> huntTags;      // tags read in the last few seconds
}

void Ring::add(uint32_t t)
{
    reads[head] = t;
    head = (head + 1) % 48;
    n = std::min<size_t>(n + 1, 48);
}

uint32_t Ring::rate(uint32_t now) const
{
    uint32_t c = 0;
    for (size_t i = 0; i < n; ++i) c += now - reads[i] <= 1000;
    return c;
}

bool note(const String& epc, int rssi)
{
    noteAudit(epc);
    uint32_t now = millis();
    if (finder.hunting) {
        HuntTag* h = nullptr;
        for (auto& t : huntTags) if (t.epc == epc) h = &t;
        if (!h && huntTags.size() < 24) { huntTags.push_back({epc, Ring(), now, rssi}); h = &huntTags.back(); }
        if (h) { h->ring.add(now); h->last = now; h->rssi = rssi; }
    } else if (epc == finder.epc) {
        finder.ring.add(now);
        finder.lastRead = now;
        finder.rssi = rssi;
    }
    for (auto& s : seen) {
        if (s.epc != epc) continue;
        s.count++;
        s.last = now;
        s.rssi = rssi;
        return false;
    }
    if (seen.size() >= SEEN_MAX) {
        // Drop the stalest unknown tag; named ones matter more for audits.
        auto victim = seen.end();
        for (auto it = seen.begin(); it != seen.end(); ++it)
            if (!store::byEpc(it->epc) && (victim == seen.end() || it->last < victim->last)) victim = it;
        if (victim == seen.end()) victim = seen.begin();
        seen.erase(victim);
    }
    Seen s;
    s.epc = epc;
    s.rssi = rssi;
    s.count = 1;
    s.first = s.last = now;
    seen.push_back(s);
    return true;
}

const Seen* find(const String& epc)
{
    for (const auto& s : seen) if (s.epc == epc) return &s;
    return nullptr;
}

void clear() { seen.clear(); }

namespace {
bool inScopeItem(const store::Item& it)
{
    if (!audit.location.length()) return true;
    if (!it.location.equalsIgnoreCase(audit.location)) return false;
    return !audit.area.length() || it.area.equalsIgnoreCase(audit.area);
}
}  // namespace

void startAudit(const String& location, const String& area, const String& name)
{
    if (audit.active) finishAudit();
    audit = Audit{};
    audit.active = true;
    audit.id = audits::newId();
    audit.name = name;
    audit.location = location;
    audit.area = location.length() ? area : String();
    clear();
    saveAudit();
}

bool auditGot(const String& epc) { return std::find(audit.got.begin(), audit.got.end(), epc) != audit.got.end(); }

void noteAudit(const String& epc)
{
    if (!audit.active || auditGot(epc) || audit.got.size() >= AUDIT_GOT_MAX) return;
    audit.got.push_back(epc);
    audit.dirty = true;
    if (!audit.location.length()) return;   // "all items": nowhere to move it to
    store::Item* it = store::byEpc(epc);
    if (!it || it->location.equalsIgnoreCase(audit.location)) return;
    audit.moved.push_back({epc, store::placeText(*it)});
    it->location = audit.location;
    it->area = "";                          // the old area belonged to the old location
    store::touch(*it);
    audit.justMoved.push_back(it->name);
}

bool saveAudit(bool finished)
{
    if (!audit.id.length()) return false;
    audits::Summary s;
    if (const audits::Summary* old = audits::byId(audit.id)) s = *old;
    else {
        s.started = store::now();
        if (!s.started) s.startMs = millis();
    }
    s.id = audit.id;
    s.name = audit.name;
    s.location = audit.location;
    s.area = audit.area;
    s.by = store::deviceId;
    s.finished = finished;
    s.updated = store::now();
    s.updMs = s.updated ? 0 : millis();
    std::vector<audits::Entry> entries;
    std::vector<const store::Item*> exp;
    for (const auto& it : store::items) if (inScopeItem(it)) exp.push_back(&it);
    std::sort(exp.begin(), exp.end(), [](auto a, auto b) { return a->name.compareTo(b->name) < 0; });
    for (auto p : exp) {
        auto mv = std::find_if(audit.moved.begin(), audit.moved.end(), [&](const Audit::Move& m) { return m.epc == p->epc; });
        if (mv != audit.moved.end()) entries.push_back({p->epc, p->name, mv->from, "moved"});
        else entries.push_back({p->epc, p->name, store::placeText(*p), auditGot(p->epc) ? "found" : "missing"});
    }
    for (const auto& epc : audit.got) {
        if (expected(epc)) continue;
        const store::Item* it = store::byEpc(epc);
        entries.push_back({epc, it ? it->name : String(), it ? store::placeText(*it) : String(), it ? "elsewhere" : "unknown"});
    }
    audit.dirty = false;
    return audits::save(s, entries);
}

bool finishAudit()
{
    if (!audit.active) return false;
    audit.active = false;
    if (audit.got.empty()) {   // nothing was scanned: don't keep it
        audits::discard(audit.id);
        return true;
    }
    return saveAudit(true);
}

bool expected(const String& epc)
{
    const store::Item* it = store::byEpc(epc);
    return it && inScopeItem(*it);
}

void auditCounts(size_t& found, size_t& total, size_t& extra)
{
    found = total = extra = 0;
    for (const auto& it : store::items) {
        if (!inScopeItem(it)) continue;
        total++;
        if (auditGot(it.epc)) found++;
    }
    for (const auto& e : audit.got) if (!expected(e)) extra++;
}

String auditCsv()
{
    String s = "epc,name,location,status\n";
    for (const auto& it : store::items) {
        if (!inScopeItem(it)) continue;
        s += it.epc + "," + store::csvField(it.name) + "," + store::csvField(store::placeText(it)) + "," +
             (auditGot(it.epc) ? "found" : "missing") + "\n";
    }
    for (const auto& e : audit.got) {
        if (expected(e)) continue;
        const store::Item* it = store::byEpc(e);
        s += e + "," + (it ? store::csvField(it->name) : String()) + "," +
             (it ? store::csvField(store::placeText(*it)) : String()) + "," + (it ? "elsewhere" : "unknown") + "\n";
    }
    return s;
}

String seenCsv()
{
    String s = "epc,name,location,count,rssi,first_s,last_s\n";
    for (const auto& x : seen) {
        const store::Item* it = store::byEpc(x.epc);
        s += x.epc + "," + (it ? store::csvField(it->name) : String()) + "," +
             (it ? store::csvField(store::placeText(*it)) : String()) + "," + String(x.count) + "," + String(x.rssi) +
             "," + String(x.first / 1000) + "," + String(x.last / 1000) + "\n";
    }
    return s;
}

void startFind(const String& epc)
{
    finder = Finder();
    finder.epc = epc;
}

void startHunt()
{
    finder = Finder();
    finder.hunting = true;
    huntTags.clear();
}

void stopFind()
{
    finder = Finder();
    huntTags.clear();
}

uint32_t findRate()
{
    uint32_t now = millis();
    if (!finder.hunting) return finder.ring.rate(now);
    uint32_t best = 0;
    for (const auto& t : huntTags) best = std::max(best, t.ring.rate(now));
    return best;
}

void updateFind()
{
    static uint32_t last = 0;
    uint32_t now = millis();
    if (now - last < 50) return;
    last = now;
    if (finder.hunting) {
        // Follow the fastest-reading tag; forget tags not heard for 3 s.
        huntTags.erase(std::remove_if(huntTags.begin(), huntTags.end(),
                                      [&](const HuntTag& t) { return now - t.last > 3000; }),
                       huntTags.end());
        const HuntTag* best = nullptr;
        uint32_t bestRate = 0;
        finder.nearby = 0;
        for (const auto& t : huntTags) {
            uint32_t r = t.ring.rate(now);
            if (r) finder.nearby++;
            // Stick with the current tag on a tie so the name doesn't flicker.
            if (r > bestRate || (r == bestRate && r && t.epc == finder.epc)) { best = &t; bestRate = r; }
        }
        if (best) {
            finder.epc = best->epc;
            finder.lastRead = best->last;
            finder.rssi = best->rssi;
        }
    }
    // Close in, this reader manages ~40 reads/s on one tag; at about a foot
    // it gets a few. A square root spreads the useful low end of that range.
    float target = std::min(100.0f, sqrtf(findRate() / 40.0f) * 100.0f);
    finder.level += (target - finder.level) * (target > finder.level ? 0.5f : 0.15f);
    if (finder.level < 0.5f) finder.level = 0;
}

}  // namespace session
