#include "text/text_layout.hpp"

#include <algorithm>

#include "text/font_manager.hpp"

namespace graphlib::detail {

namespace {

constexpr double kLineSpacing = 1.2; // mpl Text(linespacing=None) -> 1.2

struct Block {
    std::vector<TextLayout::Line> lines; // top-left of the block is the origin, y-up
    double width = 0.0;
    double ymin = 0.0;     // block spans [ymin, 0]
    double baseline = 0.0; // mpl's `baseline`: last (h - d) minus the preceding pen drop
    double descent = 0.0;
};

Block stack_lines(std::string_view text, double em_px, bool bold, HAlign ha) {
    const auto& fm = FontManager::instance();
    // Every line is at least as tall as "lp" (ascender + descender).
    const LineMetrics lp = fm.line_metrics("lp", em_px, bold);
    const double min_dy = (lp.height - lp.descent) * kLineSpacing;

    Block block;
    std::vector<double> widths;
    double y = 0.0;
    size_t start = 0;
    for (size_t pos = 0; pos <= text.size(); ++pos) {
        if (pos != text.size() && text[pos] != '\n') {
            continue;
        }
        const std::string_view line = text.substr(start, pos - start);
        const LineMetrics m = line.empty() ? LineMetrics{} : fm.line_metrics(line, em_px, bold);
        const double h = std::max(m.height, lp.height);
        const double d = std::max(m.descent, lp.descent);
        block.baseline = (h - d) - y;
        if (block.lines.empty()) {
            y = -(h - d);
        } else {
            y -= std::max(min_dy, (h - d) * kLineSpacing);
        }
        block.lines.push_back({line, 0.0, y});
        widths.push_back(m.width);
        block.width = std::max(block.width, m.width);
        y -= d;
        block.descent = d;
        block.ymin = y;
        start = pos + 1;
    }
    // Multi-line alignment follows ha (mpl multialignment=None).
    for (size_t i = 0; i < block.lines.size(); ++i) {
        const double slack = block.width - widths[i];
        if (ha == HAlign::center) {
            block.lines[i].x = slack / 2.0;
        } else if (ha == HAlign::right) {
            block.lines[i].x = slack;
        }
    }
    return block;
}

// The anchor point inside a box [xmin, xmax] x [ymin, ymax] (y-up).
double anchor_x(HAlign ha, double xmin, double xmax) {
    switch (ha) {
    case HAlign::center:
        return (xmin + xmax) / 2.0;
    case HAlign::right:
        return xmax;
    case HAlign::left:
        break;
    }
    return xmin;
}

} // namespace

TextLayout layout_text(std::string_view text, double em_px, bool bold, HAlign ha, VAlign va,
                       double angle_deg, RotationMode mode) {
    Block block = stack_lines(text, em_px, bold, ha);

    const Affine2D rot =
        angle_deg == 0.0 ? Affine2D::identity() : Affine2D::rotation_deg(angle_deg);
    Bbox rotated = Bbox::null();
    for (const Point corner : {Point{0.0, block.ymin}, Point{0.0, 0.0}, Point{block.width, 0.0},
                               Point{block.width, block.ymin}}) {
        rotated.update(rot.apply(corner));
    }

    Point offset; // anchor position in the rotated frame
    Point local;  // the same point in the unrotated frame
    if (mode == RotationMode::standard && angle_deg != 0.0) {
        offset.x = anchor_x(ha, rotated.x0(), rotated.x1());
        switch (va) {
        case VAlign::center:
            offset.y = (rotated.y0() + rotated.y1()) / 2.0;
            break;
        case VAlign::top:
            offset.y = rotated.y1();
            break;
        case VAlign::baseline:
            offset.y = rotated.y0() + block.descent;
            break;
        case VAlign::center_baseline:
            offset.y = rotated.y1() - block.baseline / 2.0;
            break;
        case VAlign::bottom:
            offset.y = rotated.y0();
            break;
        }
        local = rot.inverted().apply(offset);
    } else {
        local.x = anchor_x(ha, 0.0, block.width);
        switch (va) {
        case VAlign::center:
            local.y = block.ymin / 2.0;
            break;
        case VAlign::top:
            local.y = 0.0;
            break;
        case VAlign::baseline:
            // mpl's modes disagree for multi-line text: 'default' anchors the
            // last baseline, 'anchor' a pen-drop estimate of it. Unrotated text
            // is always 'default'.
            local.y = angle_deg == 0.0 ? block.ymin + block.descent : -block.baseline;
            break;
        case VAlign::center_baseline:
            local.y = -block.baseline / 2.0;
            break;
        case VAlign::bottom:
            local.y = block.ymin;
            break;
        }
        offset = rot.apply(local);
    }

    TextLayout out;
    out.descent = block.descent;
    out.bbox = Bbox::from_extents(rotated.x0() - offset.x, rotated.y0() - offset.y,
                                  rotated.x1() - offset.x, rotated.y1() - offset.y);
    out.lines = std::move(block.lines);
    for (auto& line : out.lines) {
        line.x -= local.x;
        line.y -= local.y;
    }
    return out;
}

Point standard_rotation_shift(std::string_view text, double em_px, bool bold, HAlign ha, VAlign va,
                              double angle_deg) {
    if (angle_deg == 0.0 || text.empty()) {
        return {0.0, 0.0};
    }
    const TextLayout want =
        layout_text(text, em_px, bold, ha, va, angle_deg, RotationMode::standard);
    const TextLayout have = layout_text(text, em_px, bold, ha, va, angle_deg, RotationMode::anchor);
    return {want.bbox.x0() - have.bbox.x0(), want.bbox.y0() - have.bbox.y0()};
}

} // namespace graphlib::detail
