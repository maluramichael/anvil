// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
#include "re/gl/stream_buffer.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace re::gl {

StreamBuffer::StreamBuffer(const Api& api, size_t capacity) : api_(api), capacity_((std::max)(capacity, size_t{1})) {
    api_.glGenBuffers(1, &id_);
    used_ = capacity_;  // the first piece asks for the memory
}

StreamBuffer::~StreamBuffer() {
    api_.glDeleteBuffers(1, &id_);
}

// New memory for the bound buffer; the driver keeps the old one until the card has drawn from it.
void StreamBuffer::allocate(size_t capacity) {
    api_.glBufferData(GL_COPY_WRITE_BUFFER, GLsizeiptr(capacity), nullptr, GL_STREAM_DRAW);
    api_.check("stream buffer of " + std::to_string(capacity) + " bytes");
    capacity_ = capacity;
    used_ = 0;
}

size_t StreamBuffer::append(const void* data, size_t size, size_t alignment) {
    if (alignment == 0) throw std::invalid_argument("StreamBuffer: alignment 0");
    api_.glBindBuffer(GL_COPY_WRITE_BUFFER, id_);
    size_t start = (used_ + alignment - 1) / alignment * alignment;
    if (start > capacity_ || size > capacity_ - start) {
        allocate((std::max)(size, size > capacity_ ? capacity_ * 2 : capacity_));
        start = 0;
    }
    used_ = start + size;
    if (size == 0) return start;
    // Unsynchronized: nobody has drawn from this part yet.
    void* memory = api_.glMapBufferRange(GL_COPY_WRITE_BUFFER, GLintptr(start), GLsizeiptr(size),
                                         GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (memory) std::memcpy(memory, data, size);
    // The driver may refuse the mapping or lose what was written (a change of the display mode): then the slow way.
    if (!memory || !api_.glUnmapBuffer(GL_COPY_WRITE_BUFFER))
        api_.glBufferSubData(GL_COPY_WRITE_BUFFER, GLintptr(start), GLsizeiptr(size), data);
    return start;
}

}  // namespace re::gl
