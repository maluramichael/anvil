// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// Buffer for vertices and indices that are new in every frame, the counterpart of DrawPrimitiveUP.
#pragma once
#include <cstddef>

#include "re/gl/api.h"

namespace re::gl {

// Data goes in one piece behind the other; a full buffer gets new memory from the driver, so the card never waits for
// the game and earlier draws keep their data. Use one buffer for vertices and one for indices.
//   const size_t offset = buffer.append(vertices.data(), vertices.size() * sizeof(Vertex), sizeof(Vertex));
//   api.glDrawArrays(GL_TRIANGLES, GLint(offset / sizeof(Vertex)), GLsizei(vertices.size()));
class StreamBuffer {
public:
    // capacity in bytes, best a few frames long. It grows when one piece is larger.
    explicit StreamBuffer(const Api& api, size_t capacity = size_t{1} << 20);
    ~StreamBuffer();
    StreamBuffer(const StreamBuffer&) = delete;
    StreamBuffer& operator=(const StreamBuffer&) = delete;

    // Copies the data and returns where it starts in the buffer, always a multiple of alignment: with the size of a
    // vertex the attribute pointers stay the same for every piece. Binds only GL_COPY_WRITE_BUFFER, vertex array and
    // GL_ARRAY_BUFFER stay as they are. Throws std::invalid_argument for alignment 0 and std::runtime_error when the
    // driver has no memory.
    size_t append(const void* data, size_t size, size_t alignment);

    size_t capacity() const { return capacity_; }
    // Stays the same for the life of the object, also when the buffer grows.
    GLuint id() const { return id_; }

private:
    void allocate(size_t capacity);

    const Api& api_;
    GLuint id_ = 0;
    size_t capacity_ = 0;
    size_t used_ = 0;
};

}  // namespace re::gl
