#include "graphlib/backend/renderer.hpp"

#include <cmath>

#include "text/font_manager.hpp"
#include "text/text_layout.hpp"

namespace graphlib {

void Renderer::draw_markers(const GraphicsContext& gc, const Path& marker,
                            const Affine2D& marker_transform, const Path& positions,
                            const Affine2D& transform, const std::optional<Color>& face) {
    const Size canvas = canvas_size();
    for (const Point& v : positions.vertices()) {
        const Point px = transform.apply(v);
        if (!(px.x >= 0.0 && px.x <= canvas.width && px.y >= 0.0 && px.y <= canvas.height)) {
            continue; // off the canvas (backend_pdf.draw_markers), or NaN
        }
        const Affine2D place = marker_transform.then(Affine2D::translation(px.x, px.y));
        draw_path(gc, marker, place, face);
    }
}

void Renderer::draw_text(const GraphicsContext& gc, Point pos, std::string_view text,
                         const FontProperties& font, double angle_deg, HAlign ha, VAlign va) {
    if (text.empty() || !std::isfinite(pos.x) || !std::isfinite(pos.y)) {
        return; // mpl Text.draw: "posx and posy should be finite values"
    }
    const auto& fm = detail::FontManager::instance();
    const double em = points_to_pixels(font.size_pt);
    const detail::TextLayout layout = detail::layout_text(text, em, font.bold, ha, va, angle_deg);
    Path glyphs;
    for (const auto& line : layout.lines) {
        glyphs.append(fm.text_path(line.text, em, font.bold), line.x, line.y);
    }
    const Affine2D place =
        Affine2D::rotation_deg(angle_deg).then(Affine2D::translation(pos.x, pos.y));
    GraphicsContext fill_gc = gc;
    fill_gc.color.a = 0.0; // glyphs are filled, never stroked
    fill_gc.snap = false;  // rectilinear letters ("L", "-") are not axis lines
    draw_path(fill_gc, glyphs, place, gc.color);
}

} // namespace graphlib
