# Cardputer ADV RFID Tag 'n Track

![The Cardputer ADV with the MToolsTec UHF cap, homing in on a tagged box](docs/photo.jpg)

Keep track of your things with UHF RFID tags and an M5Stack Cardputer ADV. Stick a tag on a box,
a case or a piece of gear, give it a name and list what's in it. Then the Cardputer can tell you
what's here, what's missing, and which box holds the thing you're looking for.

Everything runs on the Cardputer itself. A web page served by the Cardputer (on your Wi-Fi or its
own hotspot) is where you edit details, look things up and import or export your lists. No cloud,
no app to install.

**Install it from your browser:** [RFID Tag 'n Track on M5Stack WebBurner](https://burner.m5stack.com/share/firmware/7YLFW5)
(Chrome or Edge). Other ways are under [Install](#install).

## What it does

- **Tag things**: scan an unknown tag and name it on the keyboard or on the web page.
- **Describe them**: type, location and area, contents (one per line), details such as
  Make / Model / Serial, and notes.
- **Find**: search every item's contents for a word and see which box holds it.
- **Search mode**: walk the shelves while the Cardputer beeps high at a matching tag and low at
  any other.
- **Find a tag / Hunt**: a proximity meter and Geiger-style clicks that home in on one tag.
- **Audits**: sweep a location and see what's found, missing or somewhere it shouldn't be.
  Audits save themselves with the date and time. Items found at the audited location are moved
  there.
- **Current Location**: set where you are, and new tags and audits get it.
- **Two Cardputers**: merge one into the other. Every change carries a timestamp, so the newer
  copy wins.
- **Import and export**: `items.json` is a complete backup, and `items.csv` / `audits.csv` open
  in a spreadsheet.

The web page includes a full manual (at the bottom of the page).

## Screenshots

Taken from the Cardputer itself (shown 4× size).

| | |
|---|---|
| ![Start screen](docs/screens/start.png) | ![Menu](docs/screens/menu.png) |
| Start screen | Menu |
| ![Hunt: closing in on a tag](docs/screens/hunt.png) | ![Search contents](docs/screens/search-contents.png) |
| Hunt: the meter fills as you get closer | Search contents: which boxes hold "cables" |
| ![Items](docs/screens/items.png) | ![Web page address and QR code](docs/screens/web-page.png) |
| Items | Web page: open it on your computer or scan the QR code |

The web page served by the Cardputer:

![The web page](docs/screens/web-interface.png)

## Hardware

- **M5Stack Cardputer ADV**
- **MToolsTec UHF Expansion** cap:
  <https://shop.mtoolstec.com/product/uhf-expansion-for-cardputer-zero-adv>. MToolsTec's own
  firmware for the cap is at
  <https://github.com/mtoolstec/cardputer-adv-uhf-expansion>.

The app was written for this cap and talks to its reader directly. Without it, the app starts but
reports "UHF reader not responding".

**The microSD can't be used while the cap is fitted.** The cap shares the card's pins, so the
card doesn't answer at all. Everything is kept in the Cardputer's internal flash instead. To
install firmware from a card with M5Launcher, take the cap off first.

### Tags

| | |
|---|---|
| Kind | Passive UHF RFID stickers, labels or inlays |
| Standard | EPC Class 1 Gen 2 (ISO/IEC 18000-6C) |
| Frequency | "Global" 840–960 MHz (or 860–960) tags work everywhere; the cap's reader is set to 902–928 MHz (North America) |
| ID used | The EPC, usually 96 bits; tags are never written |
| Not compatible | NFC / 13.56 MHz (MIFARE, NTAG) and 125 kHz tags |

Tested with 73 × 20 mm printable coated-paper UHF labels with an Alien "Short" inlay (Higgs
chip). Ordinary paper labels don't read well stuck directly onto metal or liquid containers. Use
on-metal tags there, or a spacer.

## Install

- **WebBurner** (M5Stack's browser flasher, Chrome or Edge):
  [RFID Tag 'n Track](https://burner.m5stack.com/share/firmware/7YLFW5). Connect the Cardputer
  by USB and flash it from that page. This replaces everything on the Cardputer, including
  M5Launcher.
- **M5Launcher**: install *RFID Tag 'n Track* from the Launcher's online (OTA) list once it
  shows up there (the list is fed from M5Burner). Or copy `firmware/TagnTrack.bin` to a microSD card, then (with the cap **off**) install
  it from the card in the Launcher.
- **esptool** (replaces everything on the Cardputer, including M5Launcher):

  ```
  esptool.py --chip esp32s3 write_flash 0x0 firmware/tag-n-track-merged.bin
  ```

Items are stored with LittleFS in the partition labelled `spiffs`. Under M5Launcher that
partition is shared with other apps. The app formats it only if it is completely blank; if it
holds another app's data in a different format, the app says that flash storage is unavailable
rather than erasing it.

## First steps

1. Fit the cap, start the app, and open **Menu → Wi-Fi networks** to join your network. Then
   **Menu → Web page** shows the address (or use `tags.local`). Without Wi-Fi, the Cardputer
   makes its own hotspot; its name and password are on the screen.

   It remembers up to eight networks, each linked to one of your locations. At power-on it tries
   the current location's network first. If that isn't in range it joins another saved one, and
   the current location switches to that network's location, so taking the Cardputer from home to
   the studio moves it to Studio by itself. Give a location its network on the web page
   (**Locations**, its Wi-Fi line), even before you've been there; passwords are never shown
   there. On the Cardputer, saved networks are at the top of the list: a green dot is the one it's
   connected to, a red dot one it isn't. **DEL** twice forgets one.
2. On the web page, add your locations (Home, Garage…) and their areas (Top shelf, Bin 12…),
   and set the **Current Location**.
3. Press **SPACE** on the Cardputer to scan, select a new tag and press **ENTER** to name it.
   **ENTER** on a tag it already knows shows its location, area, type, contents and notes.
4. Add contents and details from the web page.

## Building

[PlatformIO](https://platformio.org/):

```
pio run
```

Board `esp32-s3-devkitc-1` with 8 MB flash, Arduino framework (`espressif32@6.12.0`),
M5Cardputer 1.1.1, M5Unified 0.2.21, M5GFX 0.2.28, ArduinoJson 7.4.2. The build writes both
images to `firmware/`.

| File | What it is |
|---|---|
| `src/main.cpp` | Screens, keys, beeps |
| `src/reader.*` | The cap's UHF reader (R2000-style "A0" protocol) |
| `src/store.*` | Items, types, locations, settings; JSON/CSV import and export |
| `src/audits.*` | Saved audits |
| `src/session.*` | Scan list, audit, find and search state |
| `src/web.*`, `src/page.h` | The web server and the page (one self-contained file, works offline) |

## Data format

`items.json` (download it from the web page) holds everything:

```json
{"schema":"tag-n-track","version":1,
 "locations":[{"name":"Home","areas":["Top shelf"]}],
 "types":[{"name":"Box","fields":["Size","Label"]}],
 "items":[{"epc":"E2003411B802011234567890","name":"Box 1","location":"Home","area":"Top shelf",
           "type":"Box","contents":"Extension cords\nHoliday lights","fields":[["Size","L"]],
           "updated":"2026-12-12T15:04:05Z","by":"Tags-1A2B"}],
 "deleted_audits":[],
 "audits":[{"id":"1A2B-5f3a09c2","location":"Home","started":"…","updated":"…","finished":true,"by":"Tags-1A2B",
            "items":[{"epc":"…","name":"Box 1","place":"Home / Top shelf","status":"found"}]}]}
```

## License

MIT. See [LICENSE](LICENSE).

## Credits

Cardputer ADV RFID Tag 'n Track by **N.Sputnik**: <https://nsputnik.com/blog/>
