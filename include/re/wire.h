// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Bytes of network datagrams: numbers are always little-endian, a string has one length byte. The reader never throws:
// after the first read past the end ok() is false and reads give zeros, so one check at the end is enough. Only
// standard headers, so a lobby server builds it too. For file data with exceptions see re/bytes.h.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace re::net {

class WireWriter {
public:
    void u8(uint8_t v) { bytes_.push_back(v); }
    void u16(uint16_t v) { put(v, 2); }
    void u32(uint32_t v) { put(v, 4); }
    void u64(uint64_t v) { put(v, 8); }
    // One length byte (at most 255), then the bytes.
    void text(const std::string& s) {
        const size_t n = s.size() < 255 ? s.size() : 255;
        u8(uint8_t(n));
        append(reinterpret_cast<const uint8_t*>(s.data()), n);
    }
    void bytes(const std::vector<uint8_t>& data) { append(data.data(), data.size()); }
    // Fill with zeros to at least n bytes.
    void pad_to(size_t n) {
        if (bytes_.size() < n) bytes_.resize(n, 0);
    }
    std::vector<uint8_t> take() { return std::move(bytes_); }
    size_t size() const { return bytes_.size(); }

private:
    void append(const uint8_t* data, size_t count) {
        if (count == 0) return;
        const size_t offset = bytes_.size();
        bytes_.resize(offset + count);
        std::memcpy(bytes_.data() + offset, data, count);
    }
    void put(uint64_t v, int count) {
        for (int i = 0; i < count; ++i) bytes_.push_back(uint8_t(v >> (8 * i)));
    }
    std::vector<uint8_t> bytes_;
};

class WireReader {
public:
    WireReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}
    uint8_t u8() { return uint8_t(get(1)); }
    uint16_t u16() { return uint16_t(get(2)); }
    uint32_t u32() { return uint32_t(get(4)); }
    uint64_t u64() { return get(8); }
    std::string text() {
        const size_t n = u8();
        if (!ok_ || size_ - pos_ < n) {
            ok_ = false;
            return {};
        }
        std::string s(reinterpret_cast<const char*>(data_ + pos_), n);
        pos_ += n;
        return s;
    }
    // Everything that is left.
    std::vector<uint8_t> rest() {
        if (!ok_) return {};
        std::vector<uint8_t> out(data_ + pos_, data_ + size_);
        pos_ = size_;
        return out;
    }
    bool ok() const { return ok_; }
    size_t remaining() const { return size_ - pos_; }

private:
    uint64_t get(int count) {
        if (!ok_ || size_ - pos_ < size_t(count)) {
            ok_ = false;
            return 0;
        }
        uint64_t v = 0;
        for (int i = 0; i < count; ++i) v |= uint64_t(data_[pos_ + size_t(i)]) << (8 * i);
        pos_ += size_t(count);
        return v;
    }
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
    bool ok_ = true;
};

// A name from the network: printable ASCII only, cut to max_bytes.
inline std::string clean_name(const std::string& raw, size_t max_bytes) {
    std::string out;
    for (const char c : raw) {
        const auto b = static_cast<unsigned char>(c);
        if (b >= 0x20 && b < 0x7f) out.push_back(c);
        if (out.size() >= max_bytes) break;
    }
    return out;
}

}  // namespace re::net
