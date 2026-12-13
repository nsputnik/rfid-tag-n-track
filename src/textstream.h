#pragma once
#include <Arduino.h>

// A Stream over a block of text, so ArduinoJson can read one value at a time
// and leave the position just after it.
class TextStream : public Stream {
public:
    TextStream(const char* p, size_t n) : p_(p), n_(n) {}
    int available() override { return n_ - i_; }
    int read() override { return i_ < n_ ? (uint8_t)p_[i_++] : -1; }
    int peek() override { return i_ < n_ ? (uint8_t)p_[i_] : -1; }
    size_t write(uint8_t) override { return 0; }
    void flush() override {}
    size_t pos() const { return i_; }
    void seek(size_t i) { i_ = i < n_ ? i : n_; }
    void skipSpace(const char* also = "")
    {
        while (i_ < n_ && (isspace((unsigned char)p_[i_]) || strchr(also, p_[i_]) && p_[i_])) ++i_;
    }
private:
    const char* p_;
    size_t n_, i_ = 0;
};

