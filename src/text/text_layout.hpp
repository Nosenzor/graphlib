#pragma once
// Internal: text block layout — port of matplotlib.text.Text._get_layout
// (3.10.8). The single source of truth for where text lands and how much room
// it takes: draw_text (every backend), annotations, tick/axis labels, legend
// rows and tight_layout all measure through here.
#include <string>
#include <string_view>
#include <vector>

#include "graphlib/backend/renderer.hpp"
#include "graphlib/transforms.hpp"

namespace graphlib::detail {

struct TextLayout {
    struct Line {
        std::string_view text;
        double x = 0.0; // baseline-left pen position in the UNROTATED frame, px;
        double y = 0.0; // rotate by the text angle, then translate to the anchor
    };
    std::vector<Line> lines;
    Bbox bbox = Bbox::null(); // window extent relative to the anchor (after rotation), px, y-up
    double descent = 0.0;     // of the last line, px below its baseline (positive)

    /// Window extent for text anchored at `pos`.
    [[nodiscard]] Bbox bbox_at(Point pos) const {
        return Bbox::from_extents(pos.x + bbox.x0(), pos.y + bbox.y0(), pos.x + bbox.x1(),
                                  pos.y + bbox.y1());
    }
};

/// Lay out (possibly multi-line, possibly mathtext) `text` around its anchor.
/// The views in the result point into `text`.
TextLayout layout_text(std::string_view text, double em_px, bool bold, HAlign ha, VAlign va,
                       double angle_deg = 0.0, RotationMode mode = RotationMode::anchor);

/// Shift to add to the anchor so that the renderer's anchor-mode draw_text
/// reproduces mpl's rotation_mode='default' placement (zero when unrotated).
Point standard_rotation_shift(std::string_view text, double em_px, bool bold, HAlign ha, VAlign va,
                              double angle_deg);

} // namespace graphlib::detail
