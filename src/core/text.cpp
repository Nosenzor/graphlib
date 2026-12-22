#include "graphlib/text.hpp"

#include "core/annotate.hpp"
#include "graphlib/axes.hpp"
#include "text/text_layout.hpp"

namespace graphlib {

namespace {
Point display_position(const Text& t, Size canvas) {
    if (t.coords == CoordSys::data) {
        return t.axes->trans_data(canvas).apply(t.axes->scale_point(t.position));
    }
    return t.position;
}
} // namespace

namespace detail {
Bbox text_window_extent(const Text& t, Size canvas, double ppt) {
    if (!t.visible || t.text.empty()) {
        return Bbox::null();
    }
    return layout_text(t.text, t.fontsize * ppt, t.bold, t.ha, t.va, t.rotation, t.rotation_mode)
        .bbox_at(display_position(t, canvas));
}
} // namespace detail

void Text::draw(Renderer& renderer) {
    if (!visible || text.empty()) {
        return;
    }
    Point pos = display_position(*this, renderer.canvas_size());
    if (rotation_mode == RotationMode::standard) { // renderers rotate about the anchor
        const Point shift = detail::standard_rotation_shift(
            text, renderer.points_to_pixels(fontsize), bold, ha, va, rotation);
        pos = {pos.x + shift.x, pos.y + shift.y};
    }
    GraphicsContext gc;
    gc.color = color;
    if (alpha) {
        gc.color.a = *alpha;
    }
    renderer.open_group("text");
    renderer.draw_text(gc, pos, text, FontProperties{fontsize, bold, false}, rotation, ha, va);
    renderer.close_group();
}

} // namespace graphlib
