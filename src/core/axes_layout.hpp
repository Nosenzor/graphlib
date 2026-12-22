#pragma once
// Internal: where an Axes' decorations (tick labels, axis labels, offset
// texts, title) land for a given canvas. Axes::draw and Figure::tight_layout
// both consume this, so what is measured is exactly what is drawn.
#include "graphlib/axes.hpp"

namespace graphlib {

struct Axes::AxisLayout {
    Axis::TickData ticks;
    bool far_side = false;     // ticks/labels on the top (x) or right (y)
    bool offset_shown = false; // axis-end offset text ("1e6")
    Point label_pos;           // axis label anchor, px
    VAlign label_va = VAlign::top;
    Point offset_pos; // offset text anchor, px
    Bbox offset_bbox = Bbox::null();
    /// Union of tick labels, offset text and axis label (Axis.get_tightbbox).
    Bbox tight = Bbox::null();
    /// Same, with the axis label collapsed to 1 px along the axis
    /// (get_tightbbox(for_layout_only=True)): long labels never drive layout.
    Bbox layout = Bbox::null();
};

struct Axes::Decorations {
    AxisLayout x;
    AxisLayout y;
    Point title_pos;
};

} // namespace graphlib
