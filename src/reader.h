#pragma once
// MToolsTec UHF Expansion: an R2000-style reader speaking the "A0" serial
// protocol (A0 len addr cmd data.. checksum) on UART at 115200 8N1.
//
// Behaviour measured on this module (firmware 2.4.1, 2026-10-16):
// - 0x89 (real-time inventory) is acknowledged with A0 04 00 89 <status>, then
//   tag frames stream for a few seconds and stop on their own. Status 0x10 =
//   started, 0x11 = a round is already running. Re-sending once a second keeps
//   it going; 0x8C stops it.
// - Tag frame data: FreqAnt, PC(2), EPC(PC words), RSSI(int8 dBm, coarse: it
//   barely moves), 3 unknown bytes, carrier frequency in kHz (3 bytes BE).
// - Output power 0x76 accepts 5..20 dBm; above 20 it answers 0x25.
// - Read range with the built-in antenna is under a metre; the read rate, not
//   the RSSI, is what tracks distance. The antenna is the ceramic patch: tags
//   read in front of its face, flat and parallel to it, and barely elsewhere.
// - Antenna ports 0 and 1 both work and read the same. Link profile matters:
//   with a tag held still at 10 cm, D1 ~45 reads/s, D2 ~42, D3 ~39, D0 ~15.
//   Profile changes persist in the module across power cycles.
#include <Arduino.h>

namespace reader {

using TagFn = void (*)(const String& epc, int rssi);

bool begin(TagFn onTag, int antenna, int profile);   // opens the UART, applies settings
void poll();               // call often: parses frames, keeps a running scan alive

void start();
void stop();
bool scanning();

bool setPower(int dbm);    // 5..20; blocks up to ~800 ms for the answer
int power();               // last value the reader accepted

// Antenna port (0/1) and RF link profile (0xD0..0xD3) are applied at begin()
// (-1 = leave the module's own choice) and whenever changed.
bool setAntenna(int port);
bool setProfile(uint8_t profile);
int antenna();
int profile();

// Diagnostics: send any command and return the first status byte (-1 = no
// answer). With echo on, every non-tag frame is printed to USB serial.
int command(uint8_t cmd, const uint8_t* data, size_t n, uint32_t waitMs = 300);
extern bool echo;

bool alive();              // has answered anything since boot
String version();          // "2.4.1", empty until known
uint32_t readsPerSecond();

constexpr int MIN_POWER = 5, MAX_POWER = 20;

}  // namespace reader
