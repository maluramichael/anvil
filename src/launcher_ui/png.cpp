// SPDX-License-Identifier: Apache-2.0
// anvil: shared engine code of the re-* game rebuilds (https://github.com/maluramichael/anvil).
// The launcher's own pictures as PNG: re/png.h for its Picture type.
#include <utility>

#include "re/launcher/canvas.h"
#include "re/launcher/system.h"
#include "re/png.h"

namespace re::launcher::ui {

bool decode_png(const void* data, size_t size, Picture* out) {
    Pixels pixels;
    if (!re::decode_png(ByteView(static_cast<const uint8_t*>(data), size), &pixels)) return false;
    *out = {pixels.width, pixels.height, std::move(pixels.argb)};
    return true;
}

bool load_png(const std::string& path, Picture* out) {
    std::string data;
    return read_file(path, &data) && decode_png(data.data(), data.size(), out);
}

std::string encode_png(const Picture& picture) {
    if (picture.empty()) return std::string();
    bool alpha = false;
    for (const uint32_t v : picture.argb) alpha = alpha || (v >> 24) != 255;
    const std::vector<uint8_t> file = re::encode_png(picture.argb.data(), picture.width, picture.height, 0, alpha);
    return std::string(file.begin(), file.end());
}

}  // namespace re::launcher::ui
