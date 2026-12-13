#pragma once
// Saved audits. Every audit is written to flash as it runs and kept after it
// finishes: when, where, by which Cardputer, and every item with what happened
// to it (found, moved here from another location, missing, unknown tag).
//
//   /uhfinv/audits/<id>.json   {"id","name","location","area","started","updated",
//                               "finished","by","items":[{"epc","name","place","status"}]}
//   /uhfinv/audits-deleted.txt one deleted id per line, so a merge doesn't bring it back
//
// Only the summaries live in RAM; an audit's item list is read from its file.
#include <Arduino.h>
#include <vector>

namespace audits {

struct Entry {
    String epc, name, place;   // name/place as they were at the time
    String status;             // found, moved (found; `place` is where it was listed), missing,
                               // elsewhere (only in audits of all items... or old ones), unknown
};

struct Summary {
    String id, name, location, area, by;   // location "" = all items
    uint32_t started = 0, updated = 0;     // Unix seconds UTC; 0 = not known (yet)
    uint32_t startMs = 0, updMs = 0;       // this boot's millis(), to date them once the clock is set
    bool finished = false;
    uint16_t found = 0, missing = 0, elsewhere = 0, unknown = 0;
    uint16_t moved = 0;                    // also counted in found
};

constexpr size_t MAX_AUDITS = 100;   // the oldest is dropped past this
constexpr size_t NAME_LEN = 40;

extern std::vector<Summary> list;   // newest first
extern std::vector<String> deleted;

void begin();                       // after store::begin()
Summary* byId(const String& id);
String newId();                     // "1F4C-5f3a09c2"
bool save(Summary s, const std::vector<Entry>& entries);   // writes the file, updates the list
bool load(const String& id, Summary& s, std::vector<Entry>& entries);
bool remove(const String& id);      // file + remembered as deleted
bool discard(const String& id);
void clearAll();                    // every audit and the deleted list     // file only, not remembered (an empty audit)
bool rename(const String& id, const String& name);
size_t dateUndated();               // once the clock is set; returns how many were dated
String scopeText(const Summary& s); // "Studio / Shelf 3", "All items"
String localTime(uint32_t t);       // "Dec 12 15:04" in the browser's time zone, "time unknown" for 0

// Export: the summaries + item lists as a JSON array (streamed to `send`), and CSV
// (one row per item: audit_id,audit_name,location,area,started,updated,finished,by,epc,item,place,status).
void eachFile(void (*send)(const String&));   // calls send with chunks of the JSON array body
String deletedJson();                          // ["id",...]
String csv();

// Import: an export document's "audits" (and "deleted_audits"), or audits CSV.
// Same id on both sides: the later `updated` wins. Ids deleted here stay deleted.
struct Merge { size_t taken = 0, older = 0, same = 0, removed = 0, deletedHere = 0; };
Merge importJson(const String& text);
Merge importCsv(const String& text);
bool isAuditCsv(const String& text);

}  // namespace audits
