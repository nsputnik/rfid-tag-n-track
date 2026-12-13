#pragma once
// What the reader has seen since the list was last cleared, plus the audit
// and find-a-tag state built on top of it. Lives in RAM only; the web page
// downloads it as CSV.
#include <Arduino.h>
#include <vector>

namespace session {

struct Seen {
    String epc;
    int rssi = 0;
    uint32_t count = 0;
    uint32_t first = 0, last = 0;   // millis()
};

extern std::vector<Seen> seen;      // newest first-seen at the back
constexpr size_t SEEN_MAX = 400;

// Returns true the first time an EPC shows up.
bool note(const String& epc, int rssi);
const Seen* find(const String& epc);
void clear();

// Audit: the expected set is every item at `location` (and `area`, if set; "" = all
// items). Every tag read while it runs counts, even if the scan list is cleared.
// It is saved to flash as it goes (audits.h) and kept after it's finished.
struct Audit {
    bool active = false;
    String id, name, location, area;
    std::vector<String> got;        // EPCs read during the audit
    bool dirty = false;             // read something since the last save
    // Auditing one location: a listed item read here that was listed somewhere else
    // (or nowhere) is moved here. `from` is where it was ("" = no location).
    struct Move { String epc, from; };
    std::vector<Move> moved;
    std::vector<String> justMoved;  // names, for main to save items and say so
};
extern Audit audit;
constexpr size_t AUDIT_GOT_MAX = 600;
void startAudit(const String& location, const String& area, const String& name = "");
bool finishAudit();                 // saves it as finished (or drops it if nothing was read);
                                    // false if none was running or saving failed
bool saveAudit(bool finished = false);
bool expected(const String& epc);   // in the current audit's set
bool auditGot(const String& epc);
void auditCounts(size_t& found, size_t& total, size_t& extra);
String auditCsv();                  // epc,name,location,status
String seenCsv();                   // epc,name,location,count,rssi,first_s,last_s

// Find: one target EPC and a smoothed 0..100 closeness built from its read rate.
// Hunt: the same meter, following whichever tag is reading fastest.
struct Ring {
    uint32_t reads[48];             // recent read times
    size_t head = 0, n = 0;
    void add(uint32_t t);
    uint32_t rate(uint32_t now) const;   // reads in the last second
};
struct Finder {
    bool hunting = false;
    String epc;                     // target (Find) or current strongest (Hunt)
    Ring ring;
    float level = 0;                // smoothed closeness, 0..100
    uint32_t lastRead = 0;
    int rssi = 0;
    size_t nearby = 0;              // Hunt: tags read in the last second
};
extern Finder finder;
void startFind(const String& epc);
void startHunt();
void stopFind();
void updateFind();                  // call every loop
uint32_t findRate();                // target (or strongest) reads in the last second

// Search: the items whose contents match a query. A read of one of them is
// "right" (high beep), any other tag "wrong" (low beep).
struct Search {
    bool active = false;
    String query;
    std::vector<String> targets;    // EPCs
    std::vector<uint32_t> foundAt;  // per target: last read (millis), 0 = not yet
    String lastEpc;
    bool lastRight = false;
    uint32_t lastAt = 0;
};
extern Search search;
size_t startSearch(const String& query, const String& onlyEpc = "");   // returns the number of targets
void stopSearch();
// Records a read; returns 1 = right tag, 0 = wrong tag, -1 = no search running.
int searchRead(const String& epc);

}  // namespace session
