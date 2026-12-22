// What stb_image_write can encode: it computes sizes in int, and versions before
// 1.17 write out of bounds when they overflow (CVE-2026-102805).
#pragma once

#include <string>

#include "graphlib/errors.hpp"

namespace graphlib::detail {

/// Deflate's fixed codes take up to 9 bits per byte: the output stays below 2^31, too.
inline constexpr double kMaxDeflateInput = 1.9e9;

/// Throws unless a PNG of this many RGBA pixels can be encoded (about 21,700 x 21,700).
inline void check_png_size(double width, double height) {
    if (!((width * 4.0 + 1.0) * height <= kMaxDeflateInput)) {
        throw ValueError("the image is too large for a PNG: it must be smaller than about 475 "
                         "million pixels");
    }
}

} // namespace graphlib::detail
