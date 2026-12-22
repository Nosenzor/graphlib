// Port of the decoration-placement half of matplotlib 3.10.8:
// Axis._update_label_position / _update_offset_text_position / get_tightbbox
// (axis.py), _AxesBase._update_title_position / get_tightbbox (axes/_base.py)
// and Spine.get_window_extent (spines.py).
#include "core/axes_layout.hpp"

#include <algorithm>
#include <limits>
#include <vector>

#include "core/annotate.hpp"
#include "graphlib/figure.hpp"
#include "text/text_layout.hpp"

namespace graphlib {

namespace {

constexpr double kOffsetTextPad = 3.0; // Axis.OFFSETTEXTPAD, points

} // namespace

// How far a spine's window extent reaches beyond the axes box: the outward
// tick length, for the tick kinds that have at least one tick.
double Axes::spine_reach(const Axis& axis, const Axis::TickData& ticks, double ppt) const {
    double reach = 0.0;
    if (!ticks.locs.empty()) {
        reach = std::max(reach, axis.style_.major_size * ppt);
    }
    if (!axis.compute_minor_ticks(*this).empty()) {
        reach = std::max(reach, axis.style_.minor_size * ppt);
    }
    return reach;
}

Axes::AxisLayout Axes::layout_axis(Axis::Kind kind, Size canvas, double ppt) const {
    const bool is_x = kind == Axis::Kind::x;
    const Axis& axis = is_x ? xaxis_ : yaxis_;
    const Text& label = is_x ? xlabel_ : ylabel_;
    const bool show_labels = is_x ? show_x_ticklabels_ : show_y_ticklabels_;
    const Bbox box = bbox_pixels(canvas);

    AxisLayout out;
    out.ticks = axis.compute_ticks(*this);
    out.far_side = axis.ticks_far_side();
    const Bbox tick_labels = show_labels
                                 ? axis.ticklabel_bbox(*this, out.ticks, canvas, ppt, out.far_side)
                                 : Bbox::null();
    out.tight.update(tick_labels);
    out.layout.update(tick_labels);

    // Offset text: under/over the tick labels at the right end (x), or above
    // the axes box (y). Inner shared axes hide it with their labels.
    out.offset_shown = show_labels && !out.ticks.offset_text.empty();
    const double offset_em = axis.style_.labelsize * ppt;
    const double offset_pad = kOffsetTextPad * ppt;
    HAlign offset_ha = HAlign::right;
    VAlign offset_va = VAlign::top;
    if (is_x) {
        const double edge = out.far_side ? (tick_labels.is_null() ? box.y1() : tick_labels.y1())
                                         : (tick_labels.is_null() ? box.y0() : tick_labels.y0());
        out.offset_pos = {box.x1(), out.far_side ? edge + offset_pad : edge - offset_pad};
        offset_va = out.far_side ? VAlign::bottom : VAlign::top;
    } else {
        out.offset_pos = {out.far_side ? box.x1() : box.x0(), box.y1() + offset_pad};
        offset_ha = out.far_side ? HAlign::right : HAlign::left;
        offset_va = VAlign::baseline;
    }
    if (out.offset_shown) {
        out.offset_bbox =
            detail::layout_text(out.ticks.offset_text, offset_em, false, offset_ha, offset_va)
                .bbox_at(out.offset_pos);
        out.tight.update(out.offset_bbox);
        out.layout.update(out.offset_bbox);
    }

    // Axis label: labelpad beyond the union of tick labels and the spine
    // (whose extent includes the outward tick marks).
    // The marks only count when they are on the label's side.
    const bool label_far = axis.label_far_side();
    const double reach = label_far == out.far_side ? spine_reach(axis, out.ticks, ppt) : 0.0;
    const double pad = style_.labelpad * ppt;
    if (is_x) {
        const double x = (box.x0() + box.x1()) / 2.0;
        out.label_pos = label_far ? Point{x, std::max(box.y1() + reach, tick_labels.y1()) + pad}
                                  : Point{x, std::min(box.y0() - reach, tick_labels.y0()) - pad};
    } else {
        const double y = (box.y0() + box.y1()) / 2.0;
        out.label_pos = label_far ? Point{std::max(box.x1() + reach, tick_labels.x1()) + pad, y}
                                  : Point{std::min(box.x0() - reach, tick_labels.x0()) - pad, y};
    }
    // XAxis/YAxis.set_label_position: a top label stands on its baseline.
    out.label_va = is_x ? (label_far ? VAlign::baseline : VAlign::top)
                        : (label_far ? VAlign::top : VAlign::bottom);
    if (!label.text.empty()) {
        const Bbox bb = detail::layout_text(label.text, label.fontsize * ppt, label.bold, label.ha,
                                            out.label_va, label.rotation)
                            .bbox_at(out.label_pos);
        out.tight.update(bb);
        if (is_x) {
            const double mid = (bb.x0() + bb.x1()) / 2.0;
            out.layout.update(Bbox::from_extents(mid - 0.5, bb.y0(), mid + 0.5, bb.y1()));
        } else {
            const double mid = (bb.y0() + bb.y1()) / 2.0;
            out.layout.update(Bbox::from_extents(bb.x0(), mid - 0.5, bb.x1(), mid + 0.5));
        }
    }
    return out;
}

// _update_title_position: the title sits titlepad above the axes box, lifted
// over anything decorating the top edge (twiny ticks, y offset text).
Point Axes::place_title(Size canvas, double ppt) const {
    const Bbox box = bbox_pixels(canvas);
    const double cx = (box.x0() + box.x1()) / 2.0;
    const double pad = style_.titlepad * ppt;
    if (title_.text.empty()) {
        return {cx, box.y1() + pad};
    }
    const detail::TextLayout layout =
        detail::layout_text(title_.text, title_.fontsize * ppt, title_.bold, title_.ha, title_.va);

    std::vector<const Axes*> group{this};
    if (twin_group_) {
        group.assign(twin_group_->members.begin(), twin_group_->members.end());
    }
    double top = -std::numeric_limits<double>::infinity();
    std::vector<Bbox> offsets;
    for (const Axes* ax : group) {
        double ax_top = ax->bbox_pixels(canvas).y1();
        if (!ax->axis_off_ && ax->show_x_axis_ &&
            (ax->xaxis_.ticks_far_side() || ax->xaxis_.label_far_side())) {
            const Bbox tight = ax->layout_axis(Axis::Kind::x, canvas, ppt).tight;
            if (!tight.is_null()) {
                ax_top = tight.y1();
            }
        }
        top = std::max(top, ax_top);
        if (!ax->axis_off_ && ax->show_y_axis_) {
            const AxisLayout y = ax->layout_axis(Axis::Kind::y, canvas, ppt);
            if (y.offset_shown) {
                offsets.push_back(y.offset_bbox);
            }
        }
    }
    const Bbox at_box = layout.bbox_at({cx, box.y1() + pad});
    for (const Bbox& bb : offsets) {
        if (bb.x0() <= at_box.x1() && bb.x1() >= at_box.x0() && bb.y0() <= at_box.y1() &&
            bb.y1() >= at_box.y0()) {
            top = bb.y1();
        }
    }
    double y = box.y1();
    if (at_box.y0() < top) {
        y = top;
        const double ymin = layout.bbox_at({cx, y + pad}).y0();
        if (ymin < top) {
            y = 2.0 * top - ymin;
        }
    }
    return {cx, y + pad};
}

Axes::Decorations Axes::layout_decorations(Size canvas, double ppt) const {
    return {layout_axis(Axis::Kind::x, canvas, ppt), layout_axis(Axis::Kind::y, canvas, ppt),
            place_title(canvas, ppt)};
}

// _AxesBase.get_tightbbox(for_layout_only=True): the extent tight_layout
// reserves room for.
Bbox Axes::layout_bbox(Size canvas, double ppt) const {
    const Decorations deco = layout_decorations(canvas, ppt);
    const Bbox box = bbox_pixels(canvas);
    Bbox out = box;
    if (!axis_off_) {
        for (const auto kind : {Axis::Kind::x, Axis::Kind::y}) {
            const bool is_x = kind == Axis::Kind::x;
            if (!(is_x ? show_x_axis_ : show_y_axis_)) {
                continue;
            }
            const AxisLayout& al = is_x ? deco.x : deco.y;
            out.update(al.layout);
            const Axis& axis = is_x ? xaxis_ : yaxis_;
            const double reach = spine_reach(axis, al.ticks, ppt);
            if (is_x) {
                out.update(Point{box.x0(), al.far_side ? box.y1() + reach : box.y0() - reach});
            } else {
                out.update(Point{al.far_side ? box.x1() + reach : box.x0() - reach, box.y0()});
            }
        }
    }
    if (!title_.text.empty()) {
        const Bbox bb = detail::layout_text(title_.text, title_.fontsize * ppt, title_.bold,
                                            title_.ha, title_.va)
                            .bbox_at(deco.title_pos);
        const double mid = (bb.x0() + bb.x1()) / 2.0;
        out.update(Bbox::from_extents(mid - 0.5, bb.y0(), mid + 0.5, bb.y1()));
    }
    // Children that are not clipped to the axes box.
    for (const auto& child : children_) {
        if (!child->visible) {
            continue;
        }
        if (const auto* text = dynamic_cast<const Text*>(child.get())) {
            out.update(detail::text_window_extent(*text, canvas, ppt));
        } else if (const auto* ann = dynamic_cast<const Annotation*>(child.get())) {
            out.update(detail::annotation_window_extent(*ann, canvas, ppt));
        }
    }
    if (legend_ && legend_->visible) {
        out.update(legend_->frame_bbox(canvas, ppt));
    }
    return out;
}

} // namespace graphlib
