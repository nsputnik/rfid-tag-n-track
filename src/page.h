#pragma once
// The web page, served at / while Wi-Fi is on. One self-contained file: no
// external fonts or scripts, since a phone on the device's own hotspot has no
// internet.
#include <Arduino.h>

static const char PAGE_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang=en><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>Cardputer ADV RFID Tag 'n Track</title>
<style>
:root{--bg:#f6f5f2;--card:#fff;--ink:#1d1d1b;--muted:#6d6a63;--line:#e3e0d8;--accent:#0f766e;--accent-ink:#fff;--warn:#b45309;--danger:#b91c1c;--good:#15803d;--hi:#ecfdf5}
/* Dark: set by the script below from the time of day (or the theme button). */
:root[data-theme=dark]{--bg:#151514;--card:#1f1f1d;--ink:#eeece6;--muted:#a19d93;--line:#34332f;--accent:#2dd4bf;--accent-ink:#06201d;--warn:#fbbf24;--danger:#f87171;--good:#4ade80;--hi:#12302b}
a{color:var(--accent)}
#themeBtn{padding:4px 10px;font-size:13px}
#layoutSel{padding:4px 8px;font-size:13px;width:auto}
/* Tabbed layout: one section at a time, chosen from the tab bar. */
#tabs{display:none}
body.tabbed #tabs{display:flex;flex-wrap:wrap;gap:4px;position:sticky;top:0;z-index:5;background:var(--bg);padding:6px 0 8px;margin-bottom:4px;border-bottom:1px solid var(--line)}
#tabs button{padding:6px 12px;font-size:14px;background:var(--card);color:var(--ink);border:1px solid var(--line)}
#tabs button.on{background:var(--accent);color:var(--accent-ink);border-color:var(--accent)}
body.tabbed .sec{display:none}
body.tabbed .sec.on{display:block}
body.tabbed .sec>h2:first-child{margin-top:6px}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 -apple-system,BlinkMacSystemFont,"Segoe UI",system-ui,sans-serif}
main{max-width:760px;margin:0 auto;padding:16px 16px 48px}
header{display:flex;align-items:center;justify-content:space-between;gap:12px;flex-wrap:wrap;margin:4px 0 12px}
h1{font-size:22px;margin:0}
h2{font-size:13px;letter-spacing:.06em;text-transform:uppercase;color:var(--muted);margin:28px 0 8px;font-weight:600;display:flex;justify-content:space-between;align-items:baseline;gap:8px}
h2 a,h2 span{font-size:13px;letter-spacing:0;text-transform:none;font-weight:500;color:var(--muted)}
.status{font-size:13px;color:var(--muted)}
.status.bad{color:var(--danger)}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center}
.row+.row{margin-top:10px}
input{font:inherit;color:inherit;background:var(--bg);border:1px solid var(--line);border-radius:8px;padding:8px 10px;min-width:0}
input:focus{outline:2px solid var(--accent);outline-offset:-1px}
input.name{flex:2 1 150px}
input.loc{flex:1 1 110px}
input.area{flex:1 1 110px}
input.epc{flex:1 1 100%;font-family:ui-monospace,Menlo,monospace;font-size:14px}
input.filter{width:100%}
button{font:inherit;font-weight:600;border:0;border-radius:8px;padding:8px 14px;background:var(--accent);color:var(--accent-ink);cursor:pointer;white-space:nowrap}
button.quiet{background:transparent;color:var(--muted);border:1px solid var(--line);font-weight:500}
button.danger{background:transparent;color:var(--danger);border:1px solid var(--line);font-weight:500}
button:disabled{opacity:.4;cursor:default}
.list{display:flex;flex-direction:column;gap:8px}
.tag{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:10px 12px}
.tag.new{border-color:var(--warn)}
.tag .top{display:flex;justify-content:space-between;gap:8px;align-items:baseline}
.tag .what{font-weight:600;overflow-wrap:anywhere}
.tag .what small{font-weight:400;color:var(--muted)}
.tag .meta{font-size:13px;color:var(--muted);white-space:nowrap;font-variant-numeric:tabular-nums}
.tag .id{font:12px/1.4 ui-monospace,Menlo,monospace;color:var(--muted);overflow-wrap:anywhere;margin:2px 0 6px}
.fresh{color:var(--good)}
.group{font-size:13px;font-weight:600;color:var(--muted);margin:14px 2px 2px}
.empty{color:var(--muted);text-align:center;padding:18px}
.audit .big{font-size:28px;font-weight:700;font-variant-numeric:tabular-nums}
.bar{height:8px;border-radius:4px;background:var(--line);overflow:hidden;margin:8px 0 12px}
.bar i{display:block;height:100%;background:var(--good)}
.miss{color:var(--danger)}
.pills{display:flex;flex-wrap:wrap;gap:6px;margin-top:6px}
.pill{font-size:13px;border:1px solid var(--line);border-radius:999px;padding:3px 10px;background:var(--bg)}
.msg{position:fixed;left:50%;bottom:16px;transform:translateX(-50%);background:var(--ink);color:var(--bg);padding:10px 16px;border-radius:10px;font-size:14px;opacity:0;transition:opacity .2s;pointer-events:none;max-width:calc(100% - 32px)}
.msg.show{opacity:1}
.links a{color:var(--accent);margin-right:16px}
.note{font-size:13px;color:var(--muted);margin-top:8px}
textarea,select{font:inherit;color:inherit;background:var(--bg);border:1px solid var(--line);border-radius:8px;padding:8px 10px;min-width:0}
textarea{width:100%;min-height:90px;resize:vertical}
textarea:focus,select:focus{outline:2px solid var(--accent);outline-offset:-1px}
.badge{display:inline-block;font-size:12px;font-weight:600;border-radius:999px;padding:1px 8px;margin-left:6px;background:var(--hi);color:var(--accent);vertical-align:2px}
.sub{font-size:13px;color:var(--muted);overflow-wrap:anywhere}
.contents{font-size:13px;color:var(--muted);margin-top:4px;white-space:pre-line;max-height:3.9em;overflow:hidden}
.tag .acts{display:flex;gap:6px;flex-shrink:0}
.tag .acts button{padding:5px 10px;font-size:14px}
dialog{border:1px solid var(--line);border-radius:14px;background:var(--card);color:var(--ink);padding:0;width:min(640px,calc(100% - 24px));max-height:calc(100% - 24px)}
dialog::backdrop{background:rgba(0,0,0,.45)}
dialog form{padding:16px}
dialog h3{margin:0 0 2px;font-size:18px}
dialog label{display:block;font-size:13px;font-weight:600;color:var(--muted);margin:12px 0 4px}
dialog .full{width:100%}
dialog .two{display:flex;gap:8px;flex-wrap:wrap}
dialog .two>*{flex:1 1 180px}
.frow{display:flex;gap:6px;margin-bottom:6px}
.frow input:first-child{flex:0 1 150px}
.frow input:nth-child(2){flex:1 1 auto}
.frow button{padding:5px 10px}
.foot{display:flex;justify-content:space-between;gap:8px;margin-top:16px;flex-wrap:wrap}
.types .trow{display:flex;gap:8px;align-items:center;flex-wrap:wrap;padding:8px 0;border-top:1px solid var(--line)}
.types .trow:first-child{border-top:0}
.types .trow input.tname{flex:1 1 140px}
.types .trow input.tfields{flex:2 1 200px}
.types .thead{display:flex;gap:8px;font-size:13px;font-weight:600;color:var(--muted);padding:0 0 4px}
.types .thead span:first-child{flex:1 1 140px}
.types .thead span:nth-child(2){flex:2 1 200px}
.types .thead span:last-child{width:154px}
.types .thead+.trow{border-top:0}
.places .prow{padding:10px 0;border-top:1px solid var(--line)}
.places .prow:first-child{border-top:0;padding-top:0}
.places .prow input.pname{flex:1 1 160px;font-weight:600}
.places .pills{margin:8px 0 0}
.places .pill{display:inline-flex;gap:6px;align-items:center;cursor:pointer}
.places .pill b{font-weight:400;color:var(--muted);cursor:pointer}
.places .addarea{flex:1 1 140px}
.places .wifi{margin-top:8px;font-size:14px}
.places .on{color:var(--good);font-weight:600}
.places .wform input{flex:1 1 140px}
.places .others{margin-top:12px;font-size:14px}
mark{background:var(--hi);color:var(--accent);font-weight:600;border-radius:3px;padding:0 2px}
.findres{margin-top:10px;display:flex;flex-direction:column;gap:6px}
.findres .hit{border:1px solid var(--line);border-radius:10px;padding:8px 10px}
.findres .hit .lines{font-size:14px;margin-top:2px}
.findres .hit .top{display:flex;justify-content:space-between;gap:8px;align-items:center}
.live{margin-top:12px;border-top:1px solid var(--line);padding-top:12px}
.banner{border-radius:10px;padding:12px;font-size:20px;font-weight:700;text-align:center;margin:8px 0}
.banner.right{background:var(--good);color:#fff}
.banner.wrong{background:var(--bg);color:var(--danger);border:1px solid var(--line)}
.banner.idle{background:var(--bg);color:var(--muted);font-size:15px;font-weight:500;border:1px solid var(--line)}
.targets{display:flex;flex-direction:column;gap:4px;font-size:14px}
.targets .got{color:var(--good);font-weight:600}
[hidden]{display:none!important}
.curloc{display:flex;gap:8px;align-items:center;margin-top:8px;font-weight:600}
.curloc select{font-size:16px;padding:6px 8px;border-radius:8px;border:1px solid var(--line);background:var(--card);color:var(--ink)}
.past{display:flex;justify-content:space-between;gap:10px;align-items:center}
.past .counts{font-size:14px;white-space:nowrap}
.aulist{font-size:14px;margin-top:6px}
.manual .credits{margin:14px 0 0;padding-top:12px;border-top:1px solid var(--line);font-size:14px;color:var(--muted)}
.manual details{border-top:1px solid var(--line);padding:10px 0}
.manual details:first-of-type{border-top:0}
.manual summary{cursor:pointer;font-weight:600}
.manual p,.manual ol,.manual ul{margin:8px 0;font-size:15px}
.manual li{margin:3px 0}
.manual kbd{font:13px ui-monospace,Menlo,monospace;border:1px solid var(--line);border-bottom-width:2px;border-radius:4px;padding:0 5px;background:var(--bg)}
.manual table{border-collapse:collapse;font-size:14px;margin:8px 0;width:100%}
.manual td{border-top:1px solid var(--line);padding:4px 8px 4px 0;vertical-align:top}
.manual td:first-child{white-space:nowrap;font-weight:600}
.danger-zone{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-top:18px;padding-top:14px;border-top:1px solid var(--line)}
.files{display:flex;flex-direction:column;gap:10px;margin-top:6px}
.files a{font-size:15px}
.aulist div{padding:3px 0;border-bottom:1px solid var(--line)}
</style>
<script>
// Light by day, dark from 7 pm to 7 am (this computer's clock), unless the
// theme button has fixed one. Runs before the page draws, so it doesn't flash.
const THEMES=['auto','light','dark'];
function applyTheme(){
  const pick=localStorage.theme||'auto',h=new Date().getHours();
  const dark=pick==='dark'||(pick==='auto'&&(h>=19||h<7));
  document.documentElement.dataset.theme=dark?'dark':'light';
  const b=document.getElementById('themeBtn');
  if(b)b.textContent=pick==='auto'?'Theme: by time of day':pick==='dark'?'Theme: dark':'Theme: light';
}
applyTheme();setInterval(applyTheme,60000);
</script>
<main>
<header><h1>Cardputer ADV RFID Tag 'n Track <small id=devName class=status style="font-weight:400"></small></h1>
<div class=row><span id=status class=status>Connecting…</span>
<button id=scanBtn disabled>Start scan</button><button id=clearBtn class=quiet>Clear</button></div>
<span class=row style="gap:6px"><button id=themeBtn class=quiet></button>
<select id=layoutSel aria-label="Page layout"><option value=list>Layout: vertical list</option><option value=tabs>Layout: tabbed</option></select></span>
<div class=curloc><label for=curLoc style="white-space:nowrap">Current Location:</label><select id=curLoc></select><span class=status style="font-weight:400">Set this to your current location so that new tags and audits will be marked as being at this location.</span></div></header>
<nav id=tabs></nav>

<h2>Find <span>searches every line of every Contents list</span></h2>
<div class=card>
<div class=row><input id=findQ class=filter style="flex:1 1 200px;width:auto" placeholder="What are you looking for? e.g. batteries, passport" maxlength=60><button id=searchBtn disabled>Search</button></div>
<div id=findRes class=findres></div>
<div id=live class=live hidden><div class=row style="justify-content:space-between"><b id=liveTitle></b><button id=stopBtn class=danger>Stop</button></div>
<div id=banner class="banner idle"></div><div id=targets class=targets></div>
<div class=note>The Cardputer beeps <b>high</b> for a matching tag and <b>low</b> for any other. Sweep it slowly along the shelves.</div></div>
</div>

<h2>Audits <span>which items are where they belong</span></h2>
<div class=card>
<div id=auditStart class=row><select id=auLoc class=curloc style="margin:0"></select><input id=auName placeholder="Name (optional)" maxlength=40 style="flex:1 1 160px"><button id=auStartBtn>Start audit</button></div>
<div id=auditBox></div>
<div class=note>Audits are saved on the Cardputer as they run, with the date, time and which Cardputer did it.</div>
</div>
<div id=pastAudits class=list style="margin-top:8px"></div>

<h2>Seen this session <span id=seenCount></span></h2>
<div id=seen class=list></div>

<h2>Items <span id=itemCount></span></h2>
<input id=filter class=filter placeholder="Search names, types, locations, contents, notes or tag IDs">
<div id=items class=list style="margin-top:8px"></div>

<h2>Add by tag ID</h2>
<div class=card><div class=row><input id=addEpc class=epc placeholder="Tag ID (EPC), e.g. E2801160600002..."></div>
<div class=row><input id=addName class=name placeholder="Name" maxlength=32><input id=addLoc class=loc placeholder="Location" maxlength=24 list=locs><input id=addArea class=area placeholder="Area" maxlength=32><button id=addBtn>Add</button></div></div>

<h2>Locations <span>places, and areas within them</span></h2>
<div class="card places"><div id=places></div>
<div class=row style="margin-top:10px"><input id=newPlace placeholder="New location, e.g. Home, Garage, Storage unit" maxlength=24><button id=addPlace class=quiet>Add location</button></div>
<div class=note>An area is somewhere within a location: a room, a shelf, a cabinet, a bin number. Click an area to rename it. Renaming moves the items along; a location or area with items can't be deleted.</div></div>

<h2>Types <span>what kinds of things you tag</span></h2>
<div class="card types"><div id=types></div>
<div class=row style="margin-top:10px"><button id=addType class=quiet>Add a type</button></div>
<div class=note><b>Detail names</b> are the details an item of that type usually has, separated by commas. When you give an item that type, they appear under <b>Details</b> in its editor, ready for you to fill in the values. They're only suggestions: any item can have other details too.</div></div>

<h2>Import and export</h2>
<div class=card>
<div class=row><input type=file id=file multiple accept=".json,.jsonl,.csv,application/json,text/csv,text/plain"><button id=importBtn disabled>Import</button></div>
<div class=note><b>JSON</b> (items.json) brings back everything: locations and areas, types, items and audits. <b>CSV</b>: choose <code>items.csv</code> and <code>audits.csv</code> together to bring both. For anything on both sides, the newer change wins; nothing is deleted.</div>
<div class=row style="margin-top:14px"><input id=peer placeholder="Other Cardputer's address, e.g. 192.168.1.50" style="flex:1 1 220px"><button id=mergeBtn class=quiet>Merge from it</button></div>
<div class=note>Brings in the other Cardputer's items, locations, types and audits. For anything on both, the newer change wins. Audits deleted on either one stay deleted.</div>
<label style="margin-top:16px;display:block;font-weight:600">Download</label>
<div class=files>
<div><a href="/items.json"><b>items.json</b></a> <span class=badge>main backup</span><div class=sub>Everything in one file: items with all their details, locations and areas, types and audits. Use it to back up, to move to another Cardputer, or to keep a copy on your computer. Import it to restore everything.</div></div>
<div><a href="/items.csv">items.csv</a><div class=sub>The items as a spreadsheet: one row per tag, with name, location, area, type, contents, notes and fields.</div></div>
<div><a href="/audits.csv">audits.csv</a><div class=sub>The saved audits as a spreadsheet: one row per item per audit, with the date and whether it was found, missing or moved.</div></div>
<div><a href="/scan.csv">scan.csv</a><div class=sub>The tags read since the scan list was last cleared, with how often and how strongly. Not saved; gone at power-off.</div></div>
</div>
<div class=danger-zone><div><b>Clear all data</b><div class=sub>Deletes every item, location, area and audit on this Cardputer. Types go back to the starter set. Wi-Fi and reader settings stay.</div></div><button id=clearAllBtn class=danger>Clear all data…</button></div>
</div>
<h2>Manual <span>how it all fits together</span></h2>
<div class="card manual">
<p>Tag 'n Track keeps track of your things with UHF RFID tags. Stick a tag on a box, a case or a piece of gear, give it a name and say what's in it. Then the Cardputer can tell you what's here, what's missing, and where something is.</p>

<details open><summary>The usual workflow</summary>
<ol>
<li><b>Set up places.</b> Under <b>Locations</b>, add the places you keep things (Home, Garage, Storage unit) and the areas inside each one (Top shelf, Hall closet, Bin 12).</li>
<li><b>Set your Current Location</b> at the top of this page, or on the Cardputer's menu. Everything you tag or audit from now on is marked as being there.</li>
<li><b>Tag things.</b> Scan a new tag and name it, on the Cardputer (<kbd>ENTER</kbd> on the scan list) or here under <b>Seen this session</b>. A new tag gets the Current Location.</li>
<li><b>Add details here.</b> Press <b>Edit</b> on an item to set its type, area, contents (one thing per line), details and notes. On the Cardputer, <kbd>ENTER</kbd> on a known tag (in the scan list or Menu → Items) shows them, and <kbd>ENTER</kbd> again renames it. Location, area and the rest are changed here; audits move items between locations.</li>
<li><b>Look things up.</b> Use <b>Find</b> to see which box holds something, then <b>Search</b> to walk the shelves until the Cardputer beeps at the right one.</li>
<li><b>Audit now and then.</b> Start an audit, sweep the room, and see what's here, what's missing and what moved.</li>
<li><b>Back up.</b> Download <b>items.json</b> from time to time, and merge between Cardputers if you use two.</li>
</ol></details>

<details><summary>The hardware</summary>
<p>Tag 'n Track runs on an <b>M5Stack Cardputer ADV</b> fitted with the <b>MToolsTec UHF Expansion</b> cap: <a href="https://shop.mtoolstec.com/product/uhf-expansion-for-cardputer-zero-adv" target=_blank rel=noopener>shop.mtoolstec.com/product/uhf-expansion-for-cardputer-zero-adv</a>. It was written for that cap and talks to its reader directly.</p>
<ul><li><b>UHF RFID</b> (about 900 MHz, EPC Gen2): the stickers and labels sold as "UHF RFID tags". It reads many tags at once and many times a second, from well beyond arm's reach, which is what makes sweeping a shelf, Search and audits work.</li>
<li><b>Not NFC.</b> 13.56 MHz cards and stickers (NFC, MIFARE, NTAG) don't answer a UHF reader, and NFC readers such as M5Stack's RFID2 or NFC units can't read these tags.</li>
<li><b>Reader power</b> runs from 5 to 20 dBm (<kbd>-</kbd> and <kbd>=</kbd> on the Cardputer). Lower power shortens the range, which helps pick out one tag among many. The reader's version shows at the top of this page.</li>
<li><b>No microSD while the cap is on.</b> The cap shares the card's pins: it holds one of them high and loads the shared data lines, so with the cap fitted the card doesn't answer at all. Nothing can use it then, neither this app nor the Launcher, so to install firmware from the card, take the cap off first. That's why Tag 'n Track keeps everything in the Cardputer's own flash and moves lists in and out through this page.</li>
<li><b>Tags</b>: metal and liquids detune most UHF tags. On metal cases, use tags made for metal, or mount them on a spacer.</li></ul>
<p class=sub>On the Cardputer's own hotspot there's no internet, so the link opens only when you're on your home Wi-Fi.</p></details>

<details><summary>Which tags to use</summary>
<table>
<tr><td>Kind</td><td>Passive UHF RFID: stickers, labels or inlays, no battery</td></tr>
<tr><td>Standard</td><td>EPC Class 1 Gen 2, also called ISO/IEC 18000-6C. Nearly every UHF tag sold is this.</td></tr>
<tr><td>Frequency</td><td>Tags marked <b>global</b> or <b>840&ndash;960 MHz</b> (or 860&ndash;960) work everywhere. The cap's reader is set to the North American band, 902&ndash;928 MHz.</td></tr>
<tr><td>Tag ID</td><td>The app identifies each tag by its <b>EPC</b>, usually 96 bits (24 hex characters), and never writes to the tag. Any chip works: Alien Higgs, Impinj Monza, NXP UCODE and so on.</td></tr>
<tr><td>Size</td><td>Bigger antennas read from further away. Small tags work, but closer in.</td></tr>
<tr><td>Not these</td><td>NFC and 13.56 MHz tags (MIFARE, NTAG), and 125 kHz key fobs: different radio, no reply.</td></tr>
</table>
<p><b>Tested with:</b> printable coated-paper UHF labels, 73 &times; 20 mm, with an Alien &ldquo;Short&rdquo; inlay (sold as AZ9662 with a Higgs-9 chip; Alien's own Short inlays are the ALN-9662 with Higgs-3 and the ALN-9962 with Higgs-9). EPC Class 1 Gen 2, 840&ndash;960 MHz, 96-bit EPC. Labels like these come cheaply in packs of 100.</p>
<p><b>Metal and liquids</b> detune ordinary paper labels. Stuck straight onto a metal case or a bottle, they may not read at all. Use tags made for metal (&ldquo;on-metal&rdquo; or &ldquo;anti-metal&rdquo;), or put a few millimetres of foam or cardboard under a paper label.</p></details>

<details><summary>Items and tags</summary>
<p>Every tag has a unique ID (its EPC). A tag the Cardputer doesn't know shows as <b>New tag</b> plus the end of its ID. Once named, it's an item with:</p>
<ul><li><b>Name</b>: what you'll see in lists.</li>
<li><b>Location</b> and <b>Area</b>: where it lives.</li>
<li><b>Type</b>: what kind of thing it is (see Types).</li>
<li><b>Contents</b>: the untagged things inside, one per line. Find searches these.</li>
<li><b>Details</b>: name and value pairs, such as Color: Blue or Serial: 1234.</li>
<li><b>Notes</b>: anything else.</li></ul>
<p>Every change is stamped with the time and the Cardputer that made it, which is how merges decide which copy is newer.</p></details>

<details><summary>Locations and areas</summary>
<p>A <b>location</b> is a place: a building, an address or a room. An <b>area</b> is somewhere inside one: a shelf, a cabinet, a bin. You define both, and each location has its own areas. Renaming one moves its items along. One that still has items can't be deleted.</p>
<p>The <b>Current Location</b> is where you are now. New tags get it, and audits check it. Set it whenever you move to another place, or give each location its Wi-Fi network and the Cardputer sets it for you when it joins that network. Areas aren't preset, since you move between them freely; set an item's area in its editor.</p></details>

<details><summary>Types and details</summary>
<p>A type says what kind of thing an item is: Box, Bin, Case, Equipment, or whatever you add. Each type has <b>detail names</b>, the details that kind of thing usually has. When you give an item a type, those appear in its editor ready to fill in. They're suggestions: any item can have other details too. A type that items still use can't be deleted.</p></details>

<details><summary>Find, Search, Hunt</summary>
<ul><li><b>Find</b> (this page): type what you're after, and it lists every item whose contents mention it, with the matching lines.</li>
<li><b>Search</b>: puts the Cardputer in a beeping mode for those items. Three rising pips mean a matching tag; a falling short and long tone means any other tag. Sweep slowly along the shelves. <b>Just this one</b> looks for a single item. On the Cardputer: Menu → Search contents, type, <kbd>TAB</kbd> to pick one match, <kbd>ENTER</kbd>.</li>
<li><b>Find a tag</b> (Cardputer menu): pick an item, and a meter and clicks get faster as you get closer.</li>
<li><b>Hunt for tags</b> (Cardputer menu): the same meter, following whichever tag is closest. Handy for finding an unknown tag and naming it.</li></ul>
<p>Range depends on the tag, what it&rsquo;s stuck to and the reader power. Lower power (<kbd>-</kbd>) narrows it when tags are packed close together.</p></details>

<details><summary>Audits</summary>
<ol><li>Set the Current Location, then start an audit: Menu → Audit on the Cardputer, or <b>Start audit</b> here, optionally with a name.</li>
<li>Sweep the whole place. Each tag counts once; the list shows <b>found</b>, <b>missing</b> and tags <b>not on the list</b>.</li>
<li>An item listed at another location (or none) that turns up here is <b>moved here</b>: its location changes to this one, and the audit notes where it was.</li>
<li>Finish with <b>Finish</b> here or <kbd>DEL</kbd> on the Cardputer.</li></ol>
<p>Audits save themselves as they run, with the date, time and Cardputer. Past audits are listed above, and on the Cardputer under Past audits. View one to see every item and rename it; delete ones you don't need. With no Current Location set, you pick a location, or All items (which moves nothing).</p></details>

<details><summary>Two Cardputers</summary>
<p>Each Cardputer keeps its own copy. To combine them, open one's page, type the other's address under <b>Merge from it</b>, and click. It brings in items, locations, types and audits. For anything on both, the newer change wins; nothing is deleted, except audits deleted on either one. Do it from each side to make both the same.</p></details>

<details><summary>Import, export and backups</summary>
<p><b>items.json</b> is the complete backup: import it to restore everything, here or on another Cardputer. The CSV files are for spreadsheets: items.csv for items and audits.csv for audits. Import both together to bring both back. Importing merges and never deletes.</p>
<p>Everything is kept in the Cardputer's own flash, since the microSD can't be used while the UHF cap is fitted (see The hardware). It survives power-off.</p></details>

<details><summary>Wi-Fi, this page and the clock</summary>
<p>Each location can have its own Wi-Fi network: set it under <b>Locations</b> on this page (its Wi-Fi line), even for a place you haven't been to yet, or on the Cardputer with Menu → Wi-Fi networks while you're there. The Cardputer remembers up to eight. At power-on it tries the current location's network first; if that one isn't in range it joins another saved one, and the current location changes to that network's location. Passwords are saved on the Cardputer and never shown on this page. In the Cardputer's list, saved networks come first: a green dot is the one it's connected to, a red dot a saved one it isn't. The page is then at <b>tags.local</b> or the address on its screen. With no saved network in range, it makes its own hotspot: join that, then open the address shown. The Cardputer has no battery clock. It sets the time from the internet on your Wi-Fi, or from this page when you open it. Changes made before that are dated as soon as it knows. The page turns dark from 7 pm to 7 am; the Theme button can fix it to light or dark. <b>Layout</b>, next to it, shows the sections one under another or as tabs along the top; this browser remembers the choice.</p></details>

<details><summary>Cardputer keys</summary>
<table>
<tr><td>Scan list</td><td><kbd>SPACE</kbd> scan or stop · <kbd>ENTER</kbd> name the selected tag · <kbd>DEL</kbd> twice clears the list · <kbd>TAB</kbd> menu</td></tr>
<tr><td>Menu</td><td><kbd>;</kbd> or <kbd>,</kbd> up · <kbd>.</kbd> down · <kbd>ENTER</kbd> choose · <kbd>`</kbd> back</td></tr>
<tr><td>Naming a tag</td><td>type the name, <kbd>ENTER</kbd> · type the location (<kbd>TAB</kbd> cycles through yours), <kbd>ENTER</kbd> saves · erasing a named tag&rsquo;s name forgets it</td></tr>
<tr><td>Items</td><td>type to filter · <kbd>;</kbd> <kbd>.</kbd> move · <kbd>ENTER</kbd> edit · <kbd>TAB</kbd> details</td></tr>
<tr><td>Details</td><td><kbd>;</kbd> <kbd>,</kbd> <kbd>.</kbd> scroll · <kbd>ENTER</kbd> edit · <kbd>F</kbd> find it · <kbd>`</kbd> back</td></tr>
<tr><td>Audit</td><td><kbd>SPACE</kbd> scan or stop · <kbd>,</kbd> <kbd>/</kbd> switch between missing / found / not on list · <kbd>DEL</kbd> finish</td></tr>
<tr><td>Past audits</td><td><kbd>DEL</kbd> twice deletes the selected audit</td></tr>
<tr><td>Find, Hunt, Search</td><td><kbd>SPACE</kbd> pause · <kbd>-</kbd> <kbd>=</kbd> reader power · <kbd>`</kbd> stop</td></tr>
</table></details>
<p class=credits>Cardputer ADV RFID Tag 'n Track <span id=appVer></span> by <b>N.Sputnik</b> · <a href="https://nsputnik.com/blog/" target=_blank rel=noopener>nsputnik.com/blog</a></p>
</div>
<datalist id=locs></datalist>
<datalist id=fieldKeys></datalist>
<div id=areaLists></div>
</main>
<dialog id=ed><form method=dialog id=edForm>
<h3 id=edTitle>Item</h3><div class=sub id=edEpc></div>
<div class=two><div><label for=edName>Name</label><input id=edName class=full maxlength=32></div>
<div><label for=edType>Type</label><select id=edType class=full></select></div></div>
<div class=two><div><label for=edLoc>Location</label><input id=edLoc class=full maxlength=24 list=locs placeholder="Home, Garage…"></div>
<div><label for=edArea>Area</label><input id=edArea class=full maxlength=32 placeholder="Top shelf, hall closet…"></div></div>
<label for=edContents>Contents <span style="font-weight:400">(one per line)</span></label><textarea id=edContents maxlength=2000 placeholder="Extension cords&#10;Holiday lights&#10;Spare batteries"></textarea>
<label>Details</label><div id=edFields></div>
<button type=button id=edAddField class=quiet>Add a field</button>
<label for=edNotes>Notes</label><textarea id=edNotes maxlength=1000></textarea>
<div id=edStamp class=note></div>
<div class=foot><button type=button id=edDelete class=danger>Delete</button>
<div class=row><button type=button id=edCancel class=quiet>Cancel</button><button type=button id=edSave>Save</button></div></div>
</form></dialog>
<dialog id=au><form method=dialog>
<h3 id=auTitle>Audit</h3><div class=sub id=auSub></div>
<label for=auNameEd>Name</label><div class=row><input id=auNameEd class=full maxlength=40 placeholder="e.g. Before the move" style="flex:1"><button type=button id=auNameSave class=quiet>Save name</button></div>
<div id=auBody></div>
<div class=foot><button type=button id=auDelete class=danger>Delete audit</button><button type=button id=auClose>Close</button></div>
</form></dialog>
<dialog id=wipe><form method=dialog>
<h3>Are you sure?</h3>
<p>This deletes <b>everything</b> on this Cardputer: <span id=wipeCount></span>. It can't be undone.</p>
<p class=sub>To keep a copy, download items.json first. Importing it later brings everything back.</p>
<div class=foot><a href="/items.json" class=quiet style="padding:8px 0">Download items.json</a>
<div class=row><button type=button id=wipeCancel class=quiet>Cancel</button><button type=button id=wipeGo class=danger>Delete everything</button></div></div>
</form></dialog>
<div id=msg class=msg></div>
<script>
let version=0,items=[],types=[],places=[],seen=[],state=null,auditList=[],wifi=[];
const drafts={};   // unsaved name/location/area typed for new tags, by EPC
const $=id=>document.getElementById(id);
$('themeBtn').onclick=()=>{const p=localStorage.theme||'auto';localStorage.theme=THEMES[(THEMES.indexOf(p)+1)%3];applyTheme()};
applyTheme();
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
// Layout: the sections one under another (as written), or one at a time behind tabs. Each <h2> and
// what follows it, up to the next <h2>, becomes a section; the choice and the open tab are kept
// in this browser.
(function(){
  const main=document.querySelector('main'),secs=[];
  [...main.querySelectorAll(':scope>h2')].forEach(h=>{
    const sec=document.createElement('section');sec.className='sec';
    const label=(h.firstChild&&h.firstChild.nodeType===3?h.firstChild.textContent:h.textContent).trim();
    sec.dataset.tab=label;h.before(sec);
    let n=h;while(n&&!(n!==h&&n.tagName==='H2')&&!(n.tagName==='DATALIST')&&n.id!=='areaLists'){const nx=n.nextSibling;sec.appendChild(n);n=nx}
    secs.push(sec);
  });
  const nav=$('tabs');
  nav.innerHTML=secs.map(s=>`<button type=button>${esc(s.dataset.tab)}</button>`).join('');
  const btns=[...nav.children];
  window.showTab=name=>{const i=Math.max(0,secs.findIndex(s=>s.dataset.tab===name));
    secs.forEach((s,k)=>s.classList.toggle('on',k===i));btns.forEach((b,k)=>b.classList.toggle('on',k===i));
    localStorage.tab=secs[i].dataset.tab};
  btns.forEach((b,k)=>b.onclick=()=>{showTab(secs[k].dataset.tab);window.scrollTo(0,0)});
  const apply=()=>{const t=localStorage.layout==='tabs';document.body.classList.toggle('tabbed',t);$('layoutSel').value=t?'tabs':'list'};
  $('layoutSel').onchange=e=>{localStorage.layout=e.target.value;apply()};
  showTab(localStorage.tab||'Find');apply();
})();
function toast(t){const m=$('msg');m.textContent=t;m.classList.add('show');clearTimeout(m._t);m._t=setTimeout(()=>m.classList.remove('show'),2400)}
async function post(path,data){
  let j;
  try{const r=await fetch(path,{method:'POST',body:new URLSearchParams(data)});j=await r.json()}catch(e){j={ok:false,error:'No response from the device'}}
  if(!j.ok){toast(j.error||'Something went wrong');return null}
  version=0;await poll();return j;
}
const byEpc=e=>items.find(i=>i.epc===e);
const same=(a,b)=>(a||'').toLowerCase()===(b||'').toLowerCase();
const newTag=e=>'New tag '+e.slice(-6);
const ago=s=>s<2?'<span class=fresh>now</span>':s<60?s+'s ago':Math.floor(s/60)+'m ago';
const place=i=>[i.location,i.area].filter(Boolean).join(' · ');
// A browser lists only the suggestions that match what's already in a field, so on
// entry the current value steps aside into the placeholder: every choice shows, and
// leaving the field without choosing puts it back.
document.addEventListener('focusin',e=>{const el=e.target;
  if(!(el instanceof HTMLInputElement)||!el.getAttribute('list')||!el.value)return;
  el.dataset.was=el.value;el.dataset.ph=el.placeholder;el.placeholder=el.value;el.value=''});
document.addEventListener('focusout',e=>{const el=e.target;
  if(!(el instanceof HTMLInputElement)||el.dataset.was===undefined)return;
  if(!el.value)el.value=el.dataset.was;el.placeholder=el.dataset.ph;delete el.dataset.was;delete el.dataset.ph},true);
function stamp(i){
  if(!i||!i.updated)return '';
  if(i.updated===1)return 'Changed on '+esc(i.by||'this Cardputer')+'; the time is filled in once the clock is set';
  const d=new Date(i.updated);return isNaN(d)?'':'Last changed '+d.toLocaleString([], {dateStyle:'medium',timeStyle:'short'})+(i.by?' on '+esc(i.by):'');
}
// Focus anywhere in a list (even an empty box or a button) pauses its redraw.
const busy=el=>el.contains(document.activeElement)&&document.activeElement!==document.body;
const blur=()=>{if(document.activeElement)document.activeElement.blur()};
// Each area box suggests the areas of whatever location is typed next to it.
function areaListId(loc){const n=places.findIndex(p=>same(p.name,loc));return n<0?'':'areas'+n}
function linkArea(locInput,areaInput){const f=()=>areaInput.setAttribute('list',areaListId(locInput.value));locInput.addEventListener('input',f);f()}

const scopeOf=a=>a.location?(a.area?a.location+' · '+a.area:a.location):'All items';
const when=t=>t?new Date(t).toLocaleString([], {dateStyle:'medium',timeStyle:'short'}):'time not known yet';
function locOptions(sel,none,value){
  if(busy(sel))return;
  sel.innerHTML=`<option value="">${none}</option>`+places.map(p=>`<option>${esc(p.name)}</option>`).join('');
  sel.value=places.some(p=>p.name===value)?value:'';
}
function renderCurrent(){
  const cur=state.current.location||'';
  locOptions($('curLoc'),'Not set',cur);
  // With a location set, audits are of it; the choice only appears when none is set.
  $('auLoc').hidden=!!cur;
  $('auStartBtn').textContent=cur?'Start audit of '+cur:'Start audit';
  if(!cur)locOptions($('auLoc'),'All items','');
  if(!$('addLoc').value&&!busy($('addLoc')))$('addLoc').value=cur;
}
function renderAudit(){
  const a=state.audit,el=$('auditBox');
  $('auditStart').hidden=!!a;
  if(!a){el.innerHTML='';return}
  const got=new Set(a.got);
  const inScope=i=>!a.location||(same(i.location,a.location)&&(!a.area||same(i.area,a.area)));
  const exp=items.filter(inScope);
  const found=exp.filter(i=>got.has(i.epc)),missing=exp.filter(i=>!got.has(i.epc));
  const extra=a.got.filter(e=>{const i=byEpc(e);return !i||!inScope(i)});
  const pct=exp.length?Math.round(found.length*100/exp.length):0;
  el.innerHTML=`<div class="row" style="justify-content:space-between"><b>Running: ${esc(a.name||scopeOf(a))}${a.name?` <small class=sub>· ${esc(scopeOf(a))}</small>`:''}</b>
  <div class=row><button class="quiet" id=auView>Name…</button><button id=auFinish>Finish</button></div></div>
  <div class=audit><div class=big>${found.length} <span class=status>of ${exp.length} found</span></div>
  <div class=bar><i style="width:${pct}%"></i></div>
  ${missing.length?`<div class=miss><b>Missing (${missing.length})</b></div><div class=pills>${missing.map(i=>`<span class=pill>${esc(i.name)}${i.area?' · '+esc(i.area):''}</span>`).join('')}</div>`:'<b class=fresh>Everything is here.</b>'}
  ${(a.moved||[]).length?`<div style="margin-top:10px"><b>Moved here (${a.moved.length})</b></div><div class=pills>${a.moved.map(m=>{const i=byEpc(m.epc);return `<span class=pill>${i?esc(i.name):newTag(m.epc)} · was ${esc(m.from||'no location')}</span>`}).join('')}</div>`:''}
  ${extra.length?`<div style="margin-top:10px"><b>Not on this list (${extra.length})</b></div><div class=pills>${extra.map(e=>{const i=byEpc(e);return `<span class=pill>${i?esc(i.name)+' · '+esc(place(i)||'no location'):newTag(e)}</span>`}).join('')}</div>`:''}
  </div>`;
  $('auFinish').onclick=()=>post('/api/auditfinish',{}).then(j=>j&&toast(j.empty?'Nothing was scanned: audit not saved':'Audit saved'));
  $('auView').onclick=()=>openAudit(a.id);
}
function renderPastAudits(){
  const el=$('pastAudits');
  if(!auditList.length){el.innerHTML='';return}
  const live=state.audit&&state.audit.id;
  el.innerHTML=auditList.map(a=>`<div class="card past" data-id="${esc(a.id)}"><div>
    <b>${esc(a.name||scopeOf(a))}</b>${a.id===live?' <span class=badge>running</span>':''}
    <div class=sub>${when(a.started)} · ${esc(a.by||'')}${a.name?' · '+esc(scopeOf(a)):''}</div></div>
    <div class=row><span class="counts ${a.missing?'miss':'fresh'}">${a.found} of ${a.found+a.missing} found${a.moved?` · ${a.moved} moved here`:''}${a.elsewhere+a.unknown?` · ${a.elsewhere+a.unknown} other`:''}</span>
    <button class="quiet view">View</button></div></div>`).join('');
  el.querySelectorAll('.view').forEach(b=>b.onclick=()=>openAudit(b.closest('.past').dataset.id));
}
let auId=null;
async function openAudit(id){
  const r=await fetch('/api/audit?id='+encodeURIComponent(id),{cache:'no-store'});const a=await r.json();
  if(!a.items)return toast(a.error||'Couldn\'t open that audit');
  auId=id;
  $('auTitle').textContent='Audit: '+scopeOf(a);
  $('auSub').textContent=when(a.started)+' · '+(a.by||'')+(a.finished?'':' · still running');
  $('auNameEd').value=a.name||'';
  const groups=[['missing','Missing'],['found','Found'],['moved','Moved here'],['elsewhere','Here, but listed somewhere else'],['unknown','Unknown tags']];
  $('auBody').innerHTML=groups.map(([k,t])=>{const g=a.items.filter(x=>x.status===k);if(!g.length)return '';
    return `<label>${t} (${g.length})</label><div class=aulist>${g.map(x=>`<div>${x.name?esc(x.name):newTag(x.epc)}${x.place?` <small class=sub>· ${k==='moved'?'was ':''}${esc(x.place)}</small>`:k==='moved'?' <small class=sub>· had no location</small>':''}</div>`).join('')}</div>`}).join('')||'<div class=note>No items in this audit.</div>';
  $('au').showModal();
}
$('auClose').onclick=()=>$('au').close();
$('clearAllBtn').onclick=()=>{
  const n=(k,w)=>k+' '+w+(k==1?'':'s');
  $('wipeCount').textContent=[n(items.length,'item'),n(places.length,'location'),n(auditList.length,'audit')].join(', ');
  $('wipe').showModal();
};
$('wipeCancel').onclick=()=>$('wipe').close();
$('wipeGo').onclick=()=>post('/api/clearall',{confirm:'yes'}).then(j=>{$('wipe').close();if(j)toast('All data cleared')});
$('auNameSave').onclick=()=>post('/api/auditname',{id:auId,name:$('auNameEd').value}).then(j=>j&&toast('Name saved'));
$('auDelete').onclick=()=>{if(!confirm('Delete this audit? This can\'t be undone.'))return;
  post('/api/auditdelete',{id:auId}).then(j=>{if(j){$('au').close();toast('Audit deleted')}})};
$('curLoc').onchange=()=>post('/api/current',{location:$('curLoc').value}).then(j=>j&&toast($('curLoc').value?'Location: '+$('curLoc').value:'Location cleared'));
$('auStartBtn').onclick=()=>post('/api/auditstart',{location:state.current.location||$('auLoc').value,name:$('auName').value})
  .then(j=>{if(j){$('auName').value='';toast('Audit started: scan the shelves')}});

function renderSeen(){
  const el=$('seen');
  $('seenCount').textContent=seen.length?seen.length+' tag'+(seen.length==1?'':'s'):'';
  if(busy(el))return;
  if(!seen.length){el.innerHTML=`<div class="card empty">${state&&state.reader.scanning?'Scanning… bring a tag within about half a metre.':'Press Start scan (or Space on the device).'}</div>`;return}
  const rows=[...seen].sort((a,b)=>a.age-b.age||b.count-a.count);
  el.innerHTML=rows.map(s=>{const i=byEpc(s.epc),d=drafts[s.epc]||{};
    return `<div class="tag${i?'':' new'}" data-epc="${s.epc}"><div class=top>
    <div class=what>${i?esc(i.name)+(i.type?`<span class=badge>${esc(i.type)}</span>`:'')+(place(i)?` <small>· ${esc(place(i))}</small>`:''):newTag(s.epc)}</div>
    <div class=acts><span class=meta>${s.count}× · ${ago(s.age)}</span>${i?'<button class="quiet edit">Edit</button>':''}</div></div><div class=id>${s.epc}</div>
    ${i?'':`<div class=row><input class=name placeholder="Name" maxlength=32 value="${esc(d.n||'')}"><input class=loc placeholder="Location" maxlength=24 list=locs value="${esc(d.l??(state.current.location||''))}"><input class=area placeholder="Area" maxlength=32 value="${esc(d.a||'')}"><button class=save>Save</button><button class="quiet more">More…</button></div>`}</div>`}).join('');
  el.querySelectorAll('.tag').forEach(row=>{
    const epc=row.dataset.epc,ed=row.querySelector('.edit');
    if(ed){ed.onclick=()=>openEditor(epc);return}
    const [n,l,a]=row.querySelectorAll('input');linkArea(l,a);
    const keep=()=>{drafts[epc]={n:n.value,l:l.value,a:a.value}};[n,l,a].forEach(x=>x.addEventListener('input',keep));
    const save=()=>{blur();post('/api/item',{epc,name:n.value,location:l.value,details:JSON.stringify({area:a.value})})
      .then(j=>{if(j){delete drafts[epc];toast('Saved')}})};
    row.querySelector('.save').onclick=save;[n,l,a].forEach(x=>x.onkeydown=e=>{if(e.key==='Enter')save()});
    row.querySelector('.more').onclick=()=>{blur();openEditor(epc,{name:n.value,location:l.value,area:a.value})};
  });
}

function searchText(i){return [i.name,i.type,i.location,i.area,i.contents,i.notes,(i.fields||[]).map(f=>f.join(' ')).join(' '),i.epc].join(' ').toLowerCase()}
function renderLists(){
  $('locs').innerHTML=places.map(p=>`<option value="${esc(p.name)}">`).join('');
  $('areaLists').innerHTML=places.map((p,n)=>`<datalist id=areas${n}>${p.areas.map(a=>`<option value="${esc(a)}">`).join('')}</datalist>`).join('');
  const keys=new Set();types.forEach(t=>t.fields.forEach(k=>keys.add(k)));items.forEach(i=>(i.fields||[]).forEach(f=>keys.add(f[0])));
  $('fieldKeys').innerHTML=[...keys].sort().map(k=>`<option value="${esc(k)}">`).join('');
}
function renderItems(){
  const el=$('items'),q=$('filter').value.trim().toLowerCase();
  $('itemCount').textContent=items.length?items.length+' named':'';
  if(busy(el))return;
  if(!items.length){el.innerHTML='<div class="card empty">Nothing named yet. Scan a tag and give it a name above, or import a file.</div>';return}
  const words=q.split(/\s+/).filter(Boolean);
  const list=items.filter(i=>{const t=searchText(i);return words.every(w=>t.includes(w))})
    .sort((a,b)=>(a.location||'~').localeCompare(b.location||'~')||(a.area||'~').localeCompare(b.area||'~')||a.name.localeCompare(b.name));
  if(!list.length){el.innerHTML='<div class="card empty">No matches.</div>';return}
  const seenSet=new Set(seen.map(s=>s.epc));let group=null,h='';
  for(const i of list){
    const g=i.location||'No location';
    if(g!==group){group=g;h+=`<div class=group>${esc(g)}</div>`}
    const c=(i.contents||'').trim();
    const extra=[i.area?'<b>'+esc(i.area)+'</b>':'',...(i.fields||[]).filter(f=>f[1]).slice(0,3).map(f=>esc(f[0])+': '+esc(f[1]))].filter(Boolean).join(' · ');
    h+=`<div class=tag data-epc="${i.epc}"><div class=top><div class=what>${esc(i.name)}${i.type?`<span class=badge>${esc(i.type)}</span>`:''}</div>
    <div class=acts><button class="quiet edit">Edit</button></div></div>
    ${extra?`<div class=sub>${extra}</div>`:''}
    ${c?`<div class=contents>${esc(c)}</div>`:''}
    <div class=id style="margin:6px 0 0">${i.epc}${seenSet.has(i.epc)?' · <span class=fresh>seen</span>':''}</div></div>`;
  }
  el.innerHTML=h;
  el.querySelectorAll('.tag').forEach(row=>{row.querySelector('.edit').onclick=()=>openEditor(row.dataset.epc)});
}

// Each location's Wi-Fi: the Cardputer joins it at power-on and then makes this the current
// location. Passwords are never sent back to the page.
function wifiRow(loc){
  const n=wifi.find(w=>same(w.location,loc));
  const info=n?`<b>${esc(n.ssid)}</b> · ${n.secured?'password saved':'open network'}${n.connected?' · <span class=on>connected now</span>':''}`:'<span class=status>none</span>';
  return `<div class=wifi><div class=row>Wi-Fi: ${info}
    <button class="quiet wedit">${n?'Change':'Add Wi-Fi'}</button>${n?'<button class="quiet wdel">Remove</button>':''}</div>
    <div class="row wform" hidden><input class=wssid placeholder="Wi-Fi name" maxlength=32 value="${n?esc(n.ssid):''}" autocomplete=off>
    <input class=wpass type=password placeholder="${n&&n.secured?'Password (empty keeps the saved one)':'Password'}" maxlength=63 autocomplete=new-password>
    <button class=wsave>Save</button><button class="quiet wcancel">Cancel</button></div></div>`;
}
function wireWifi(row,loc){
  const f=row.querySelector('.wform'),ed=row.querySelector('.wedit'),del=row.querySelector('.wdel');
  ed.onclick=()=>{f.hidden=false;row.querySelector('.wssid').focus()};
  row.querySelector('.wcancel').onclick=()=>{f.hidden=true;blur();renderPlaces()};
  const save=()=>{const ssid=row.querySelector('.wssid').value.trim(),pass=row.querySelector('.wpass').value;
    if(!ssid){toast('Type the Wi-Fi name');return}
    blur();post('/api/placewifi',{location:loc,ssid,pass}).then(j=>j&&toast('Wi-Fi saved for '+loc))};
  row.querySelector('.wsave').onclick=save;
  f.querySelectorAll('input').forEach(i=>i.onkeydown=e=>{if(e.key==='Enter')save()});
  if(del)del.onclick=()=>{if(confirm(`Forget the Wi-Fi for ${loc}?`))post('/api/placewifi',{location:loc,ssid:''}).then(j=>j&&toast('Wi-Fi removed'))};
}
// Saved networks not linked to any location (e.g. saved from the Cardputer with "No location").
function otherNets(){
  const o=wifi.filter(w=>!places.some(p=>same(p.name,w.location)));
  if(!o.length)return'';
  return `<div class=others>Also saved, not linked to a location: ${o.map(w=>`<span class=pill>${esc(w.ssid)}${w.connected?' <span class=on>connected</span>':''} <b class=wforget data-ssid="${esc(w.ssid)}" title="Forget">✕</b></span>`).join(' ')}
    <div class=note>Give a location this network under its Wi-Fi line to link it.</div></div>`;
}
function renderPlaces(){
  const el=$('places');
  if(busy(el))return;
  if(!places.length){el.innerHTML='<div class=empty>No locations yet. Add one below, or type one when you name a tag.</div>';return}
  el.innerHTML=[...places].sort((a,b)=>a.name.localeCompare(b.name)).map(p=>{
    const used=items.filter(i=>same(i.location,p.name)).length;
    return `<div class=prow data-name="${esc(p.name)}"><div class=row><input class=pname value="${esc(p.name)}" maxlength=24 aria-label="Location name">
    <span class=status>${used} item${used==1?'':'s'}</span><button class=psave disabled>Rename</button><button class="danger pdel" ${used?'disabled title="Move its items first"':''}>Delete</button></div>
    <div class=pills>${p.areas.map(a=>{const n=items.filter(i=>same(i.location,p.name)&&same(i.area,a)).length;
      return `<span class=pill data-area="${esc(a)}"><span class=aname title="Click to rename">${esc(a)}</span>${n?` <small class=status>${n}</small>`:` <b class=adel title="Delete">✕</b>`}</span>`}).join('')}</div>
    <div class=row style="margin-top:8px"><input class=addarea placeholder="Add an area to ${esc(p.name)}" maxlength=32><button class="quiet aadd">Add area</button></div>
    ${wifiRow(p.name)}</div>`}).join('')+otherNets();
  el.querySelectorAll('.prow').forEach(row=>{
    const name=row.dataset.name,inp=row.querySelector('.pname'),sv=row.querySelector('.psave');
    inp.oninput=()=>sv.disabled=same(inp.value,name)&&inp.value===name;
    const rename=()=>{blur();post('/api/place',{old:name,name:inp.value}).then(j=>j&&toast('Renamed'))};
    sv.onclick=rename;inp.onkeydown=e=>{if(e.key==='Enter')rename()};
    row.querySelector('.pdel').onclick=()=>{if(confirm(`Delete the location ${name}?`))post('/api/placedelete',{name}).then(j=>j&&toast('Deleted'))};
    const add=row.querySelector('.addarea'),addIt=()=>{blur();if(add.value.trim())post('/api/area',{location:name,name:add.value}).then(j=>j&&toast('Area added'))};
    row.querySelector('.aadd').onclick=addIt;add.onkeydown=e=>{if(e.key==='Enter')addIt()};
    wireWifi(row,name);
    row.querySelectorAll('.pill').forEach(pill=>{const a=pill.dataset.area;
      pill.querySelector('.aname').onclick=()=>{const n=prompt(`Rename the area "${a}" in ${name} to:`,a);if(n&&n!==a)post('/api/area',{location:name,old:a,name:n}).then(j=>j&&toast('Renamed'))};
      const d=pill.querySelector('.adel');if(d)d.onclick=()=>post('/api/areadelete',{location:name,name:a}).then(j=>j&&toast('Area deleted'));
    });
  });
  el.querySelectorAll('.wforget').forEach(b=>b.onclick=()=>{const ssid=b.dataset.ssid;
    if(confirm(`Forget the Wi-Fi network ${ssid}?`))post('/api/wifidelete',{ssid}).then(j=>j&&toast('Forgot '+ssid))});
}
$('addPlace').onclick=()=>{const v=$('newPlace').value.trim();if(v)post('/api/place',{name:v}).then(j=>{if(j){$('newPlace').value='';toast('Location added')}})};
$('newPlace').onkeydown=e=>{if(e.key==='Enter')$('addPlace').click()};

function renderTypes(){
  const el=$('types');
  if(busy(el))return;
  el.innerHTML=types.map(t=>{const used=items.filter(i=>same(i.type,t.name)).length;
    return `<div class=trow data-name="${esc(t.name)}"><input class=tname value="${esc(t.name)}" maxlength=24 aria-label="Type name">
    <input class=tfields value="${esc(t.fields.join(', '))}" placeholder="e.g. Make, Model, Serial" aria-label="Detail names">
    <button class=tsave disabled>Save</button><button class="danger tdel" ${used?`disabled title="${used} item(s) use it"`:''}>Delete</button></div>`}).join('')||'<div class=empty>No types yet.</div>';
  if(types.length)el.insertAdjacentHTML('afterbegin','<div class=thead><span>Type</span><span>Detail names</span><span></span></div>');
  el.querySelectorAll('.trow').forEach(row=>{
    const old=row.dataset.name,[n,f]=row.querySelectorAll('input'),sv=row.querySelector('.tsave');
    const mark=()=>sv.disabled=false;n.oninput=mark;f.oninput=mark;
    const save=()=>{blur();post('/api/type',{old,name:n.value,fields:f.value}).then(j=>j&&toast('Type saved'))};
    sv.onclick=save;[n,f].forEach(i=>i.onkeydown=e=>{if(e.key==='Enter')save()});
    row.querySelector('.tdel').onclick=()=>{if(confirm(`Delete the type ${old}?`))post('/api/typedelete',{name:old}).then(j=>j&&toast('Type deleted'))};
  });
}
$('addType').onclick=()=>{const n=prompt('Name for the new type (e.g. Bag, Toolbox, Furniture)');if(n)post('/api/type',{name:n,fields:''}).then(j=>j&&toast('Type added'))};

// ---- the editor ----
let edEpc=null;
function fieldRow(k='',v=''){
  const d=document.createElement('div');d.className='frow';
  d.innerHTML=`<input placeholder="Field" maxlength=24 list=fieldKeys value="${esc(k)}"><input placeholder="Value" maxlength=120 value="${esc(v)}"><button type=button class=quiet title="Remove">✕</button>`;
  d.querySelector('button').onclick=()=>d.remove();
  $('edFields').appendChild(d);return d;
}
function applyTemplate(){
  const t=types.find(t=>t.name===$('edType').value);if(!t)return;
  const have=[...$('edFields').querySelectorAll('.frow')].map(r=>r.querySelector('input').value.trim().toLowerCase());
  t.fields.forEach(k=>{if(!have.includes(k.toLowerCase()))fieldRow(k,'')});
}
function openEditor(epc,pre={}){
  const i=byEpc(epc)||{epc,name:'',location:'',area:'',fields:[]};
  edEpc=epc;
  $('edTitle').textContent=byEpc(epc)?'Edit '+i.name:newTag(epc);
  $('edEpc').textContent=epc;
  $('edName').value=pre.name||i.name||'';
  $('edLoc').value=pre.location||i.location||'';
  $('edArea').value=pre.area||i.area||'';
  $('edArea').setAttribute('list',areaListId($('edLoc').value));
  $('edType').innerHTML='<option value="">(none)</option>'+types.map(t=>`<option ${same(i.type,t.name)?'selected':''}>${esc(t.name)}</option>`).join('');
  $('edContents').value=i.contents||'';$('edNotes').value=i.notes||'';
  $('edFields').innerHTML='';(i.fields||[]).forEach(f=>fieldRow(f[0],f[1]));
  $('edDelete').style.display=byEpc(epc)?'':'none';
  $('edStamp').innerHTML=stamp(byEpc(epc));
  $('ed').showModal();if(!$('edName').value)$('edName').focus();
}
$('edLoc').oninput=()=>$('edArea').setAttribute('list',areaListId($('edLoc').value));
$('edType').onchange=applyTemplate;
$('edAddField').onclick=()=>fieldRow().querySelector('input').focus();
$('edCancel').onclick=()=>$('ed').close();
$('edDelete').onclick=()=>{const i=byEpc(edEpc);
  if(confirm(`Delete ${i.name}? The tag itself is untouched.`))post('/api/delete',{epc:edEpc}).then(j=>{if(j){$('ed').close();toast('Deleted')}})};
$('edSave').onclick=()=>{
  const fields=[...$('edFields').querySelectorAll('.frow')].map(r=>{const [k,v]=r.querySelectorAll('input');return [k.value.trim(),v.value.trim()]}).filter(f=>f[0]&&f[1]);
  const details={area:$('edArea').value,type:$('edType').value,contents:$('edContents').value,notes:$('edNotes').value,fields};
  post('/api/item',{epc:edEpc,name:$('edName').value,location:$('edLoc').value,details:JSON.stringify(details)})
    .then(j=>{if(j){delete drafts[edEpc];$('ed').close();toast('Saved')}});
};


// ---- Find & Search ----
function hl(line,q){const i=line.toLowerCase().indexOf(q);return i<0?esc(line):esc(line.slice(0,i))+'<mark>'+esc(line.slice(i,i+q.length))+'</mark>'+esc(line.slice(i+q.length))}
function findMatches(q){q=q.trim().toLowerCase();if(!q)return [];
  return items.map(i=>({i,lines:(i.contents||'').split('\n').filter(l=>l.toLowerCase().includes(q))})).filter(m=>m.lines.length)}
function renderFind(){
  const q=$('findQ').value,m=findMatches(q),el=$('findRes');
  $('searchBtn').disabled=!m.length;
  if(!q.trim()){el.innerHTML='';return}
  if(!m.length){el.innerHTML='<div class=sub>No contents line matches that.</div>';return}
  const ql=q.trim().toLowerCase();
  el.innerHTML=`<div class=sub>${m.length} item${m.length==1?'':'s'} hold${m.length==1?'s':''} it${m.length>1?' (Search looks for all of them)':''}:</div>`+m.map(({i,lines})=>`<div class=hit data-epc="${i.epc}"><div class=top><div><b>${esc(i.name)}</b>${i.type?`<span class=badge>${esc(i.type)}</span>`:''}
    ${place(i)?` <small class=sub>· ${esc(place(i))}</small>`:''}</div>${m.length>1?'<button class="quiet one" style="padding:4px 10px;font-size:14px">Just this one</button>':''}</div><div class=lines>${lines.map(l=>hl(l,ql)).join('<br>')}</div></div>`).join('');
  el.querySelectorAll('.one').forEach(b=>b.onclick=()=>{const epc=b.closest('.hit').dataset.epc;
    post('/api/search',{q:$('findQ').value.trim(),epc}).then(j=>j&&toast('Searching for '+byEpc(epc).name))});
}
let wasLive=false;
function renderLive(){
  const s=state&&state.search;
  if(s&&!wasLive&&document.body.classList.contains('tabbed'))showTab('Find');
  wasLive=!!s;
  $('live').hidden=!s;if(!s)return;
  const found=s.targets.filter(t=>t.age>=0).length;
  $('liveTitle').textContent=`Searching for “${s.q}”: ${found} of ${s.targets.length} found`;
  const b=$('banner');
  if(s.last&&s.last.ms<1500){const i=byEpc(s.last.epc),who=i?i.name:newTag(s.last.epc);
    b.className='banner '+(s.last.right?'right':'wrong');b.textContent=(s.last.right?'This one: ':'Not this: ')+who}
  else{b.className='banner idle';b.textContent=state.reader.scanning?'Sweep slowly past the shelves…':'Paused on the device (Space to scan)'}
  $('targets').innerHTML=s.targets.map(t=>{const i=byEpc(t.epc)||{name:newTag(t.epc)};
    return `<div class="${t.age>=0?'got':''}">${t.age>=0?'✓':'○'} ${esc(i.name)}${place(i)?` <small class=sub>· ${esc(place(i))}</small>`:''}${t.age>=0?` <small class=sub>· ${t.age<2?'now':t.age+'s ago'}</small>`:''}</div>`}).join('');
}
$('findQ').oninput=renderFind;
$('findQ').onkeydown=e=>{if(e.key==='Enter'&&!$('searchBtn').disabled)$('searchBtn').click()};
$('searchBtn').onclick=()=>post('/api/search',{q:$('findQ').value.trim()}).then(j=>j&&toast(`Searching: ${j.targets} to find`));
$('stopBtn').onclick=()=>post('/api/searchstop',{}).then(j=>j&&toast('Search stopped'));

async function poll(){
  try{
    const r=await fetch('/api/state?v='+version+(state&&state.clock?'':'&t='+Date.now())+'&tz='+(-new Date().getTimezoneOffset()),{cache:'no-store'});
    state=await r.json();
    $('appVer').textContent=state.app?'v'+state.app:'';
    $('devName').textContent=state.device+(state.clock?'':' · clock not set');
    const rd=state.reader;
    let st=rd.alive?'Reader '+rd.version+' · '+rd.power+' dBm':'Reader not responding: check the cap';
    if(rd.scanning)st+=' · scanning, '+rd.rate+' reads/s';
    if(!state.storage)st+=' · flash unavailable, changes are lost at power-off';
    $('status').textContent=st;$('status').className='status'+(rd.alive&&state.storage?'':' bad');
    $('scanBtn').disabled=!rd.alive;$('scanBtn').textContent=rd.scanning?'Stop scan':'Start scan';
    seen=state.seen;
    if(state.items){items=state.items;types=state.types||[];places=state.locations||[];wifi=state.wifi||[];auditList=state.audits||[];version=state.version;
      renderLists();renderItems();renderPlaces();renderTypes();renderFind();renderCurrent()}
    renderSeen();renderAudit();renderLive();renderPastAudits();
  }catch(e){$('status').textContent='Not connected: join the Tags Wi-Fi';$('status').className='status bad'}
}
$('scanBtn').onclick=()=>post('/api/scan',{on:state&&state.reader.scanning?0:1});
$('clearBtn').onclick=()=>post('/api/clear',{});
$('filter').oninput=renderItems;
linkArea($('addLoc'),$('addArea'));
$('addBtn').onclick=()=>post('/api/item',{epc:$('addEpc').value,name:$('addName').value,location:$('addLoc').value,details:JSON.stringify({area:$('addArea').value})})
  .then(j=>{if(j){['addEpc','addName','addLoc','addArea'].forEach(i=>$(i).value='');toast('Added')}});
$('file').onchange=()=>{$('importBtn').disabled=!$('file').files.length};
$('importBtn').onclick=async()=>{
  // Items before audits, so an audit's items are known when it arrives.
  const files=[...$('file').files].sort((a,b)=>/audit/i.test(a.name)-/audit/i.test(b.name));
  const out=[];
  for(const f of files){const j=await post('/api/import',{text:await f.text()});if(j)out.push(f.name+': '+importSummary(j))}
  if(out.length){toast(out.join(' · '));$('file').value='';$('importBtn').disabled=true}
};
function importSummary(j){
  const p=[];
  if(j.taken||j.older||j.same||!(j.audits||j.auditsSame||j.auditsDeletedHere))p.push(`took ${j.taken} item${j.taken==1?'':'s'}`);
  if(j.older)p.push(`kept ${j.older} newer here`);
  if(j.same)p.push(`${j.same} already up to date`);
  if(j.types)p.push(`${j.types} type${j.types==1?'':'s'}`);
  if(j.audits)p.push(`${j.audits} audit${j.audits==1?'':'s'}`);
  if(j.auditsOlder)p.push(`kept ${j.auditsOlder} newer audit${j.auditsOlder==1?'':'s'} here`);
  if(j.auditsSame)p.push(`${j.auditsSame} audit${j.auditsSame==1?'':'s'} already here`);
  if(j.auditsDeletedHere)p.push(`left out ${j.auditsDeletedHere} audit${j.auditsDeletedHere==1?'':'s'} deleted here`);
  if(j.auditsRemoved)p.push(`removed ${j.auditsRemoved} deleted audit${j.auditsRemoved==1?'':'s'}`);
  if(j.skipped)p.push(`skipped ${j.skipped}`);
  const t=p.join(', ');return t.charAt(0).toUpperCase()+t.slice(1);
}
$('mergeBtn').onclick=async()=>{
  let a=$('peer').value.trim().replace(/^https?:\/\//,'').replace(/\/.*$/,'');
  if(!a)return toast('Type the other Cardputer\'s address');
  if(a===location.host)return toast('That\'s this Cardputer');
  let text;
  try{const r=await fetch('http://'+a+'/items.json',{cache:'no-store'});if(!r.ok)throw 0;text=await r.text()}
  catch(e){return toast('Couldn\'t reach '+a+': is it on and showing its web page?')}
  const j=await post('/api/import',{text,peer:1});
  if(j){toast('Merged from '+a+': '+importSummary(j).toLowerCase());localStorage.peer=a}
};
if(localStorage.peer)$('peer').value=localStorage.peer;
poll();setInterval(poll,1000);
</script>
)HTML";
