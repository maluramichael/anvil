// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Checked reading of little-endian data: a view of bytes that are owned elsewhere and a reader that walks through it.
// Every read past the end throws std::out_of_range, so a caller can report a cut file.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>

namespace re {

// Non-owning view of a byte range (C++17 has no std::span).
struct ByteView {
    const uint8_t* data = nullptr;
    size_t size = 0;

    ByteView() = default;
    ByteView(const uint8_t* d, size_t n) : data(d), size(n) {}

    const uint8_t* begin() const { return data; }
    const uint8_t* end() const { return data + size; }
    bool empty() const { return size == 0; }
    uint8_t operator[](size_t i) const { return read<uint8_t>(i); }

    ByteView sub(size_t offset, size_t count) const {
        if (offset > size || count > size - offset) throw std::out_of_range("ByteView::sub past the end");
        return {data + offset, count};
    }
    ByteView from(size_t offset) const { return sub(offset, offset <= size ? size - offset : 0); }

    // Reads a value without assuming alignment. The data is little endian, like every machine we build for.
    template <typename T>
    T read(size_t offset) const {
        if (offset > size || sizeof(T) > size - offset) throw std::out_of_range("ByteView::read past the end");
        T v;
        std::memcpy(&v, data + offset, sizeof(T));
        return v;
    }

    // Zero-terminated text in a field of fixed length.
    std::string read_string(size_t offset, size_t max_len) const {
        const ByteView f = sub(offset, max_len);
        size_t n = 0;
        while (n < f.size && f.data[n] != 0) ++n;
        return std::string(reinterpret_cast<const char*>(f.data), n);
    }
};

// Reads a ByteView from front to back, every access checked.
class ByteReader {
public:
    explicit ByteReader(ByteView v, size_t pos = 0) : v_(v), pos_(pos) {}

    template <typename T>
    T read() {
        const T value = v_.read<T>(pos_);
        pos_ += sizeof(T);
        return value;
    }
    int32_t i32() { return read<int32_t>(); }
    uint32_t u32() { return read<uint32_t>(); }
    uint16_t u16() { return read<uint16_t>(); }
    uint8_t u8() { return read<uint8_t>(); }

    // Text of a known length, without a zero byte.
    std::string chars(size_t n) {
        const ByteView f = v_.sub(pos_, n);
        pos_ += n;
        return std::string(reinterpret_cast<const char*>(f.data), n);
    }
    // Text up to the zero byte, which is consumed too.
    std::string cstring() {
        size_t n = 0;
        while (v_.read<uint8_t>(pos_ + n) != 0) ++n;
        std::string s = chars(n);
        ++pos_;
        return s;
    }
    void skip(size_t n) {
        if (n > remaining()) throw std::out_of_range("ByteReader::skip past the end");
        pos_ += n;
    }
    void seek(size_t pos) {
        if (pos > v_.size) throw std::out_of_range("ByteReader::seek past the end");
        pos_ = pos;
    }
    size_t pos() const { return pos_; }
    size_t remaining() const { return pos_ < v_.size ? v_.size - pos_ : 0; }

private:
    ByteView v_;
    size_t pos_;
};

// The next multiple of alignment, which is a power of two.
inline size_t align_up(size_t value, size_t alignment) {
    return (value + alignment - 1) & ~(alignment - 1);
}

}  // namespace re
