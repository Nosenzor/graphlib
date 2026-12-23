// What stb_image_write can encode: it computes sizes in int. When they overflow,
// versions before 1.17 write out of bounds (CVE-2026-102805), and later ones can
// still crash on purpose. A system stb may be either.
#pragma once

#include <string>

#include "graphlib/errors.hpp"

namespace graphlib::detail {

/// The output buffer cannot grow beyond 3 * 2^29 - 1 bytes, and deflate's fixed codes take up
/// to 9 bits per byte: 8/9 of that, rounded down.
inline constexpr double kMaxDeflateInput = 1.43e9;

/// Throws unless a PNG of this many RGBA pixels can be encoded (about 18,900 x 18,900).
inline void check_png_size(double width, double height) {
    if (!((width * 4.0 + 1.0) * height <= kMaxDeflateInput)) {
        throw ValueError("the image is too large for a PNG: it must be smaller than about 357 "
                         "million pixels");
    }
}

} // namespace graphlib::detail
