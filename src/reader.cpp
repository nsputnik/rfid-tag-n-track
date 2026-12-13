#include "reader.h"

namespace reader {
namespace {

constexpr int RX_PIN = 15, TX_PIN = 13;   // Cardputer side: RX <- module TX
constexpr uint8_t ADDR = 0x00;            // the module ignores frames sent to other addresses
constexpr uint32_t KEEPALIVE_MS = 1000;

HardwareSerial uart(1);
TagFn tagFn = nullptr;
bool isScanning = false, isAlive = false;
String fwVersion;
int txPower = 0;
int antPort = -1, linkProfile = -1;
uint32_t lastStart = 0;

uint8_t frame[96];
size_t have = 0;

// Last status byte per command, for the few calls that wait on an answer.
int lastStatus[256];

// Reads in the current and previous one-second windows.
uint32_t windowStart = 0, windowReads = 0, lastRate = 0;

void send(uint8_t cmd, const uint8_t* data = nullptr, size_t n = 0)
{
    uint8_t f[16];
    size_t k = 0;
    f[k++] = 0xA0;
    f[k++] = n + 3;
    f[k++] = ADDR;
    f[k++] = cmd;
    for (size_t i = 0; i < n; ++i) f[k++] = data[i];
    uint8_t sum = 0;
    for (size_t i = 0; i < k; ++i) sum += f[i];
    f[k++] = (uint8_t)(0 - sum);
    uart.write(f, k);
}

String hex(const uint8_t* p, size_t n)
{
    static const char digits[] = "0123456789ABCDEF";
    String s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) { s += digits[p[i] >> 4]; s += digits[p[i] & 15]; }
    return s;
}

void handleFrame(const uint8_t* f, size_t len)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < len; ++i) sum += f[i];
    if (sum) return;
    isAlive = true;
    const uint8_t cmd = f[3];
    const uint8_t* d = f + 4;
    const size_t n = len - 5;

    if (cmd == 0x89 && n > 4) {
        const uint16_t pc = (d[1] << 8) | d[2];
        const size_t epcLen = ((pc >> 11) & 0x1F) * 2;
        if (!epcLen || 3 + epcLen > n) return;
        int rssi = 3 + epcLen < n ? (int8_t)d[3 + epcLen] : 0;
        windowReads++;
        if (tagFn) tagFn(hex(d + 3, epcLen), rssi);
        return;
    }
    if (cmd == 0x72 && n >= 3) {
        fwVersion = String(d[0]) + "." + String(d[1]) + "." + String(d[2]);
        return;
    }
    if (cmd == 0x77 && n >= 1) txPower = d[0];
    if (echo) {
        Serial.printf("  < %02X:", cmd);
        for (size_t i = 0; i < n; ++i) Serial.printf(" %02X", d[i]);
        Serial.println();
    }
    if (n >= 1) lastStatus[cmd] = d[0];
}

int waitAny(uint8_t cmd, uint32_t ms)
{
    uint32_t until = millis() + ms;
    while (millis() < until) {
        poll();
        if (lastStatus[cmd] >= 0) return lastStatus[cmd];
        delay(1);
    }
    return -1;
}

bool waitStatus(uint8_t cmd, uint32_t ms) { return waitAny(cmd, ms) == 0x10; }

}  // namespace

bool echo = false;

bool begin(TagFn onTag, int antenna, int profile)
{
    tagFn = onTag;
    for (int& s : lastStatus) s = -1;
    uart.setRxBufferSize(4096);
    uart.begin(115200, SERIAL_8N1, RX_PIN, TX_PIN);
    // The module can take a moment after power-up before it answers.
    for (int tries = 0; tries < 10 && !fwVersion.length(); ++tries) {
        send(0x72);
        uint32_t until = millis() + 150;
        while (millis() < until && !fwVersion.length()) { poll(); delay(1); }
    }
    send(0x8C);   // in case a round from before a reset is still running
    if (antenna >= 0) setAntenna(antenna);
    if (profile >= 0) setProfile(profile);
    // The module is slow to answer right after a profile change, so retry.
    for (int tries = 0; tries < 3 && !txPower; ++tries) {
        send(0x77);
        uint32_t until = millis() + 400;
        while (millis() < until && !txPower) { poll(); delay(1); }
    }
    return isAlive;
}

void poll()
{
    while (uart.available()) {
        uint8_t c = uart.read();
        if (!have && c != 0xA0) continue;
        frame[have++] = c;
        if (have >= 2) {
            size_t need = frame[1] + 2;
            if (need < 5 || need > sizeof frame) { have = 0; continue; }
            if (have == need) { handleFrame(frame, have); have = 0; }
        }
    }
    uint32_t now = millis();
    if (isScanning && now - lastStart >= KEEPALIVE_MS) {
        static const uint8_t repeat = 0xFF;
        send(0x89, &repeat, 1);
        lastStart = now;
    }
    if (now - windowStart >= 1000) {
        lastRate = windowReads * 1000 / (now - windowStart);
        windowReads = 0;
        windowStart = now;
    }
}

void start()
{
    isScanning = true;
    lastStart = 0;   // poll() sends the first request straight away
}

void stop()
{
    isScanning = false;
    send(0x8C);
}

bool scanning() { return isScanning; }

bool setPower(int dbm)
{
    dbm = constrain(dbm, MIN_POWER, MAX_POWER);
    uint8_t v = dbm;
    for (int tries = 0; tries < 2; ++tries) {
        lastStatus[0x76] = -1;
        send(0x76, &v, 1);
        if (waitStatus(0x76, 400)) { txPower = dbm; return true; }
    }
    return false;
}

bool setAntenna(int port)
{
    uint8_t v = port;
    lastStatus[0x74] = -1;
    send(0x74, &v, 1);
    if (!waitStatus(0x74, 300)) return false;
    antPort = port;
    return true;
}

bool setProfile(uint8_t profile)
{
    lastStatus[0x69] = -1;
    send(0x69, &profile, 1);
    // Changing the link profile makes the module re-initialise its radio,
    // which takes noticeably longer than other settings.
    if (!waitStatus(0x69, 1500)) return false;
    linkProfile = profile;
    return true;
}

int command(uint8_t cmd, const uint8_t* data, size_t n, uint32_t waitMs)
{
    lastStatus[cmd] = -1;
    send(cmd, data, n);
    return waitAny(cmd, waitMs);
}

int antenna() { return antPort; }
int profile() { return linkProfile; }
int power() { return txPower; }
bool alive() { return isAlive; }
String version() { return fwVersion; }
uint32_t readsPerSecond() { return lastRate; }

}  // namespace reader
