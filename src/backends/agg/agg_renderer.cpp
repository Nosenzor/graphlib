#include "graphlib/backend/agg.hpp"

#include "backends/stb_limits.hpp"
#include "core/path_converters.hpp"
#include "graphlib/rc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include <agg_conv_curve.h>
#include <agg_conv_dash.h>
#include <agg_conv_stroke.h>
#include <agg_path_storage.h>
#include <agg_pixfmt_rgba.h>
#include <agg_rasterizer_scanline_aa.h>
#include <agg_renderer_base.h>
#include <agg_renderer_scanline.h>
#include <agg_scanline_storage_aa.h>
#include <agg_scanline_u.h>
#include <agg_trans_affine.h>
#include <stb_image_write.h>

#include "graphlib/errors.hpp"

namespace graphlib {

namespace {

agg::rgba8 to_rgba8(const Color& c) {
    auto ch = [](double v) {
        return static_cast<agg::int8u>(std::lround(std::clamp(v, 0.0, 1.0) * 255.0));
    };
    return {ch(c.r), ch(c.g), ch(c.b), ch(c.a)};
}

/// AGG's stroke math squares distances: keep absurd (but finite) coordinates
/// of filled shapes small enough that it cannot produce inf or NaN — the
/// rasterizer would walk 2^31 cells for either.
double bounded(double v) {
    return std::clamp(v, -1e100, 1e100);
}

/// `path` must hold finite vertices only (detail::device_path).
agg::path_storage to_agg(const Path& path) {
    agg::path_storage ps;
    const auto verts = path.vertices();
    const auto x = [&](size_t k) { return bounded(verts[k].x); };
    const auto y = [&](size_t k) { return bounded(verts[k].y); };
    size_t i = 0;
    while (i < verts.size()) {
        switch (path.code_at(i)) {
        case PathCode::moveto:
            ps.move_to(x(i), y(i));
            i += 1;
            break;
        case PathCode::lineto:
            ps.line_to(x(i), y(i));
            i += 1;
            break;
        case PathCode::curve3:
            ps.curve3(x(i), y(i), x(i + 1), y(i + 1));
            i += 2;
            break;
        case PathCode::curve4:
            ps.curve4(x(i), y(i), x(i + 1), y(i + 1), x(i + 2), y(i + 2));
            i += 3;
            break;
        case PathCode::closepoly:
            ps.close_polygon();
            i += 1;
            break;
        case PathCode::stop:
            i = verts.size();
            break;
        }
    }
    return ps;
}

agg::line_cap_e to_agg(CapStyle cap) {
    switch (cap) {
    case CapStyle::round:
        return agg::round_cap;
    case CapStyle::projecting:
        return agg::square_cap;
    case CapStyle::butt:
        break;
    }
    return agg::butt_cap;
}

agg::line_join_e to_agg(JoinStyle join) {
    switch (join) {
    case JoinStyle::round:
        return agg::round_join;
    case JoinStyle::bevel:
        return agg::bevel_join;
    case JoinStyle::miter:
        break;
    }
    return agg::miter_join_revert; // bevel beyond the miter limit, like SVG and PDF
}

/// Pen shape shared by every stroke. mpl passes the line width in pixels as
/// the miter limit (RendererAgg::_draw_path), so thin right-angle corners —
/// the default axes frame at 100 dpi — come out beveled.
template <class Stroke> void set_pen(Stroke& stroke, const GraphicsContext& gc, double width_px) {
    stroke.width(width_px);
    stroke.line_cap(to_agg(gc.capstyle));
    stroke.line_join(to_agg(gc.joinstyle));
    stroke.miter_limit(width_px);
}

/// Only MOVETO/LINETO: safe to cut anywhere.
bool is_polyline(const Path& p) {
    return std::all_of(p.codes().begin(), p.codes().end(),
                       [](PathCode c) { return c == PathCode::moveto || c == PathCode::lineto; });
}

/// Port of fixed_blender_rgba_plain (mpl src/_backend_agg.h): straight-alpha
/// compositing without AGG 2.4's precision loss at low alpha.
template <class ColorT, class Order> struct PlainBlender : agg::conv_rgba_plain<ColorT, Order> {
    using color_type = ColorT;
    using order_type = Order;
    using value_type = typename color_type::value_type;
    using calc_type = typename color_type::calc_type;
    using long_type = typename color_type::long_type;
    static constexpr unsigned kShift = color_type::base_shift;

    static void blend_pix(value_type* p, value_type cr, value_type cg, value_type cb,
                          value_type alpha, agg::cover_type cover) {
        blend_pix(p, cr, cg, cb, color_type::mult_cover(alpha, cover));
    }

    static void blend_pix(value_type* p, value_type cr, value_type cg, value_type cb,
                          value_type alpha) {
        if (alpha == 0) {
            return;
        }
        const calc_type src_a = alpha;
        const calc_type dst_a = p[Order::A];
        const calc_type a = ((src_a + dst_a) << kShift) - src_a * dst_a;
        const auto channel = [&](value_type& dst, value_type src) { // mod 2^32, like mpl
            const calc_type d = dst * dst_a;
            dst = static_cast<value_type>(
                (((static_cast<calc_type>(src) << kShift) - d) * src_a + (d << kShift)) / a);
        };
        channel(p[Order::R], cr);
        channel(p[Order::G], cg);
        channel(p[Order::B], cb);
        p[Order::A] = static_cast<value_type>(a >> kShift);
    }
};

} // namespace

struct AggRenderer::Impl {
    using PixFmt = agg::pixfmt_alpha_blend_rgba<PlainBlender<agg::rgba8, agg::order_rgba>,
                                                agg::rendering_buffer>;
    using RendererBase = agg::renderer_base<PixFmt>;

    int width;
    int height;
    Size canvas; // what the layout sees; may exceed the buffer by a pixel fraction
    std::vector<unsigned char> buf; // top-down rows, straight alpha
    agg::rendering_buffer rbuf;
    PixFmt pixf;
    RendererBase rb;
    // mpl's rasterizer: clips in double precision (the default integer clipper
    // overflows beyond ~8.4e6 px) and allows 32768 cell blocks.
    agg::rasterizer_scanline_aa<agg::rasterizer_sl_clip_dbl> ras{32768};
    agg::scanline_u8 sl;

    Impl(int w, int h)
        : width(w), height(h), canvas{static_cast<double>(w), static_cast<double>(h)},
          buf(static_cast<size_t>(w) * static_cast<size_t>(h) * 4, 0),
          rbuf(buf.data(), static_cast<unsigned>(w), static_cast<unsigned>(h), w * 4), pixf(rbuf),
          rb(pixf) {
        rb.clear(agg::rgba8(255, 255, 255, 0)); // mpl's _fill_color: transparent white
    }

    /// Display coordinates (y-up) -> AGG pixels (y-down, like mpl): the single
    /// flip site of this backend. Snapping rounds in this frame.
    [[nodiscard]] Affine2D flip() const { return {1, 0, 0, -1, 0, static_cast<double>(height)}; }

    template <class VertexSource> void rasterize(VertexSource& vs) {
        ras.reset();
        ras.filling_rule(agg::fill_non_zero);
        ras.add_path(vs);
    }

    template <class VertexSource>
    void fill(VertexSource& vs, const Color& color, bool antialiased) {
        rasterize(vs);
        if (antialiased) {
            agg::render_scanlines_aa_solid(ras, sl, rb, to_rgba8(color));
        } else {
            agg::render_scanlines_bin_solid(ras, sl, rb, to_rgba8(color));
        }
    }

    /// Port of RendererAgg::set_clipbox: the clip edges fall on whole pixels.
    /// Used as is for the renderer too, whose box includes its far edge: like in
    /// mpl, markers may touch one more pixel there. False when nothing remains
    /// visible (AGG would normalize an inverted box into a non-empty one).
    template <class Target>
    [[nodiscard]] bool set_clip(const GraphicsContext& gc, Target& target) const {
        int x0 = 0;
        int y0 = 0;
        int x1 = width;
        int y1 = height;
        if (gc.clip_rect) {
            const auto edge = [](double v, int limit) {
                return static_cast<int>(
                    std::clamp(detail::round_to_pixel(v), 0.0, static_cast<double>(limit)));
            };
            x0 = edge(gc.clip_rect->x0(), width);
            y0 = edge(height - gc.clip_rect->y1(), height);
            x1 = edge(gc.clip_rect->x1(), width);
            y1 = edge(height - gc.clip_rect->y0(), height);
        }
        if (x1 <= x0 || y1 <= y0) {
            return false;
        }
        target.clip_box(x0, y0, x1, y1);
        return true;
    }

    template <class VertexSource>
    void stroke(VertexSource& vs, const GraphicsContext& gc, double dots_per_point);
};

template <class VertexSource>
void AggRenderer::Impl::stroke(VertexSource& vs, const GraphicsContext& gc, double dots_per_point) {
    const double width_px = gc.linewidth * dots_per_point;
    if (gc.dashes.is_solid()) {
        agg::conv_stroke<VertexSource> outline(vs);
        set_pen(outline, gc, width_px);
        fill(outline, gc.color, gc.antialiased);
        return;
    }
    agg::conv_dash<VertexSource> dash(vs);
    const auto& pattern = gc.dashes.on_off; // points, already x linewidth
    for (size_t i = 0; i + 1 < pattern.size(); i += 2) {
        dash.add_dash(pattern[i] * dots_per_point, pattern[i + 1] * dots_per_point);
    }
    if (pattern.size() % 2 == 1) { // odd pattern repeats, like SVG
        dash.add_dash(pattern.back() * dots_per_point, pattern.front() * dots_per_point);
    }
    dash.dash_start(gc.dashes.offset * dots_per_point);
    agg::conv_stroke<agg::conv_dash<VertexSource>> outline(dash);
    set_pen(outline, gc, width_px);
    fill(outline, gc.color, gc.antialiased);
}

AggRenderer::AggRenderer(int width_px, int height_px, double dpi)
    : Renderer(dpi), impl_(std::make_unique<Impl>(width_px, height_px)) {}

AggRenderer::~AggRenderer() = default;

Size AggRenderer::canvas_size() const {
    return impl_->canvas;
}

void AggRenderer::set_canvas_size(Size size) {
    impl_->canvas = size;
}

std::span<const unsigned char> AggRenderer::buffer() const {
    return impl_->buf;
}

// Port of RendererAgg::draw_markers: rasterize the marker once at the origin,
// serialize the coverage spans, then replay them at whole-pixel positions.
void AggRenderer::draw_markers(const GraphicsContext& gc, const Path& marker,
                               const Affine2D& marker_transform, const Path& positions,
                               const Affine2D& transform, const std::optional<Color>& face) {
    const bool has_face = face && face->a > 0.0;
    const bool has_stroke = gc.color.a > 0.0 && gc.linewidth > 0.0;
    if (marker.empty() || positions.empty() || (!has_face && !has_stroke)) {
        return;
    }
    Impl& I = *impl_;
    const double width_px = points_to_pixels(gc.linewidth);

    Path outline = detail::remove_nonfinite(
        marker.transformed(marker_transform.then(Affine2D::scaling(1.0, -1.0))));
    if (!detail::snap_to_pixels(outline, gc.snap, width_px)) {
        // Unsnapped markers (circles) are centered in the pixel they mark.
        outline = outline.transformed(Affine2D::translation(0.5, 0.5));
    }
    agg::path_storage mp = to_agg(outline);
    agg::conv_curve<agg::path_storage> curve(mp);

    const auto capture = [&I](auto& source) {
        // Captured unclipped (blend-time clip below); the box only keeps the
        // 24.8 fixed-point coordinates in range.
        I.ras.clip_box(-16384.0, -16384.0, 16384.0, 16384.0);
        I.rasterize(source);
        agg::scanline_storage_aa8 storage;
        agg::render_scanlines(I.ras, I.sl, storage);
        std::vector<agg::int8u> spans(storage.byte_size());
        storage.serialize(spans.data());
        return spans;
    };
    std::vector<agg::int8u> fill_spans;
    if (has_face) {
        fill_spans = capture(curve);
    }
    std::vector<agg::int8u> stroke_spans;
    if (has_stroke) {
        agg::conv_stroke<decltype(curve)> stroke(curve);
        set_pen(stroke, gc, width_px);
        stroke_spans = capture(stroke);
    }

    // The replay bypasses the rasterizer: clip at blend time.
    if (!I.set_clip(gc, I.rb)) {
        return;
    }
    agg::renderer_scanline_aa_solid<Impl::RendererBase> ren(I.rb);
    agg::serialized_scanlines_adaptor_aa8 spans;
    agg::serialized_scanlines_adaptor_aa8::embedded_scanline sl;
    const auto stamp = [&](const std::vector<agg::int8u>& data, const Color& color, double x,
                           double y) {
        if (!data.empty()) {
            spans.init(data.data(), static_cast<unsigned>(data.size()), x, y);
            ren.color(to_rgba8(color));
            agg::render_scanlines(spans, sl, ren);
        }
    };
    const Affine2D to_px = transform.then(I.flip());
    // Beyond this a marker (captured within +/-16384 px) cannot reach the canvas.
    const double reach = 16384.0 + std::max(I.width, I.height);
    for (const Point& v : positions.vertices()) {
        const Point p = to_px.apply(v);
        if (!(std::abs(p.x) <= reach) || !(std::abs(p.y) <= reach)) { // also NaN
            continue;
        }
        const double x = detail::round_to_pixel(p.x);
        const double y = detail::round_to_pixel(p.y);
        if (has_face) {
            stamp(fill_spans, *face, x, y);
        }
        stamp(stroke_spans, gc.color, x, y);
    }
    I.rb.reset_clipping(true); // draw_path relies on the rasterizer clip only
}

void AggRenderer::draw_path(const GraphicsContext& gc, const Path& path, const Affine2D& transform,
                            const std::optional<Color>& face) {
    const bool has_face = face && face->a > 0.0;
    const bool has_stroke = gc.color.a > 0.0 && gc.linewidth > 0.0;
    if (path.empty() || (!has_face && !has_stroke)) {
        return;
    }
    Impl& I = *impl_;
    const Path px =
        detail::device_path(path, transform.then(I.flip()),
                            {.width = static_cast<double>(I.width),
                             .height = static_cast<double>(I.height),
                             .stroke_only = !has_face,
                             .snapping = true,
                             .snap = gc.snap,
                             .stroke_width_px = has_stroke ? points_to_pixels(gc.linewidth) : 0.0});
    if (!I.set_clip(gc, I.ras)) {
        return;
    }
    const double dots_per_point = points_to_pixels(1.0);

    // agg.path.chunksize: bound rasterizer memory on huge polylines by
    // stroking vertex ranges (each chunk restarts from the last vertex of the
    // previous one). Default 0 = off.
    const double chunk_rc = rc().number("agg.path.chunksize");
    const size_t chunksize = chunk_rc > 0.0 ? static_cast<size_t>(chunk_rc) : 0;
    if (chunksize >= 2 && !has_face && px.size() > chunksize && is_polyline(px)) {
        const auto verts = px.vertices();
        for (size_t start = 0; start + 1 < verts.size(); start += chunksize - 1) {
            const size_t end = std::min(verts.size(), start + chunksize);
            agg::path_storage chunk;
            chunk.move_to(verts[start].x, verts[start].y);
            for (size_t i = start + 1; i < end; ++i) {
                if (px.code_at(i) == PathCode::moveto) {
                    chunk.move_to(verts[i].x, verts[i].y);
                } else {
                    chunk.line_to(verts[i].x, verts[i].y);
                }
            }
            I.stroke(chunk, gc, dots_per_point);
        }
        return;
    }

    agg::path_storage ps = to_agg(px);
    agg::conv_curve<agg::path_storage> curve(ps);
    if (has_face) {
        I.fill(curve, *face, gc.antialiased);
    }
    if (has_stroke) {
        I.stroke(curve, gc, dots_per_point);
    }
}

void AggRenderer::draw_image(const GraphicsContext& gc, const Bbox& dest, const ImageBuffer& image,
                             Interp interpolation, const std::optional<Affine2D>& transform) {
    if (transform) {
        throw ValueError("draw_image: affine image transforms are not supported");
    }
    // The negated comparisons also reject a NaN rectangle.
    if (image.width <= 0 || image.height <= 0 || !(dest.width() > 0) || !(dest.height() > 0)) {
        return;
    }
    Impl& I = *impl_;
    // The visible part, dest ∩ clip ∩ canvas (y up).
    double cx0 = 0;
    double cy0 = 0;
    double cx1 = I.width;
    double cy1 = I.height;
    if (gc.clip_rect) {
        cx0 = std::max(cx0, gc.clip_rect->x0());
        cy0 = std::max(cy0, gc.clip_rect->y0());
        cx1 = std::min(cx1, gc.clip_rect->x1());
        cy1 = std::min(cy1, gc.clip_rect->y1());
    }
    const Bbox seen = Bbox::from_extents(std::max(dest.x0(), cx0), std::max(dest.y0(), cy0),
                                         std::min(dest.x1(), cx1), std::min(dest.y1(), cy1));
    if (!(seen.width() > 0) || !(seen.height() > 0)) {
        return;
    }
    // mpl stretches it to whole pixels and rounds its lower left corner.
    const int cols = std::max(1, detail::image_pixels(seen.width()));
    const int rows = std::max(1, detail::image_pixels(seen.height()));
    const int left = static_cast<int>(detail::round_to_pixel(seen.x0()));
    const int bottom = static_cast<int>(detail::round_to_pixel(seen.y0()));

    auto texel = [&](int ix, int iy) { // iy in image rows (0 = top)
        ix = std::clamp(ix, 0, image.width - 1);
        iy = std::clamp(iy, 0, image.height - 1);
        return &image.rgba[(static_cast<size_t>(iy) * static_cast<size_t>(image.width) +
                            static_cast<size_t>(ix)) *
                           4];
    };

    if (!I.set_clip(gc, I.rb)) { // whole-pixel placement can reach past the axes
        return;
    }
    for (int row = 0; row < rows; ++row) {
        // Pixel center in dest-normalized coords; image row 0 at the rect TOP.
        const double y = seen.y0() + (row + 0.5) * seen.height() / rows;
        const double v = (dest.y1() - y) / dest.height() * image.height;
        for (int col = 0; col < cols; ++col) {
            const double x = seen.x0() + (col + 0.5) * seen.width() / cols;
            const double u = (x - dest.x0()) / dest.width() * image.width;
            double rgba[4];
            if (interpolation == Interp::nearest) {
                const unsigned char* t =
                    texel(static_cast<int>(std::floor(u)), static_cast<int>(std::floor(v)));
                for (int c = 0; c < 4; ++c) {
                    rgba[c] = t[c];
                }
            } else { // bilinear on straight alpha (edge behavior noted in PARITY)
                const double fu = u - 0.5;
                const double fv = v - 0.5;
                const int iu = static_cast<int>(std::floor(fu));
                const int iv = static_cast<int>(std::floor(fv));
                const double du = fu - iu;
                const double dv = fv - iv;
                const unsigned char* t00 = texel(iu, iv);
                const unsigned char* t10 = texel(iu + 1, iv);
                const unsigned char* t01 = texel(iu, iv + 1);
                const unsigned char* t11 = texel(iu + 1, iv + 1);
                for (int c = 0; c < 4; ++c) {
                    rgba[c] = (1 - du) * (1 - dv) * t00[c] + du * (1 - dv) * t10[c] +
                              (1 - du) * dv * t01[c] + du * dv * t11[c];
                }
            }
            const double a = rgba[3]; // artist alpha is baked into the buffer
            if (a <= 0) {
                continue;
            }
            const agg::rgba8 c(static_cast<agg::int8u>(std::lround(rgba[0])),
                               static_cast<agg::int8u>(std::lround(rgba[1])),
                               static_cast<agg::int8u>(std::lround(rgba[2])),
                               static_cast<agg::int8u>(std::lround(a)));
            I.rb.blend_pixel(left + col, I.height - 1 - bottom - row, c, 255); // clips; y down
        }
    }
    I.rb.reset_clipping(true);
}

// Glyph outlines, like the base class; but mpl's Text.draw flips y with the
// canvas height, where everything else uses the buffer's whole pixels.
void AggRenderer::draw_text(const GraphicsContext& gc, Point pos, std::string_view text,
                            const FontProperties& font, double angle_deg, HAlign ha, VAlign va) {
    pos.y += impl_->height - impl_->canvas.height;
    Renderer::draw_text(gc, pos, text, font, angle_deg, ha, va);
}

namespace {

void append_be32(std::string& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<char>((v >> shift) & 0xFFU));
    }
}

// The PNG chunk with the resolution, so that dpi = 300 prints at its true size.
std::string phys_chunk(double dpi) {
    const auto per_meter = static_cast<std::uint32_t>(dpi / 0.0254 + 0.5); // as Pillow rounds
    std::string body = "pHYs";
    append_be32(body, per_meter);
    append_be32(body, per_meter);
    body.push_back(1); // unit: meter
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char c : body) {
        crc ^= static_cast<unsigned char>(c);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ ((crc & 1U) != 0 ? 0xEDB88320U : 0U);
        }
    }
    std::string out;
    append_be32(out, static_cast<std::uint32_t>(body.size() - 4));
    out += body;
    append_be32(out, crc ^ 0xFFFFFFFFU);
    return out;
}

} // namespace

void AggRenderer::write_png(const std::filesystem::path& filename) const {
    const Impl& I = *impl_;
    detail::check_png_size(I.width, I.height);
    std::string png;
    const int ok = stbi_write_png_to_func(
        [](void* ctx, void* data, int size) {
            static_cast<std::string*>(ctx)->append(static_cast<const char*>(data),
                                                   static_cast<size_t>(size));
        },
        &png, I.width, I.height, 4, I.buf.data(), I.width * 4);
    if (ok == 0) {
        throw Error("savefig: PNG encoding failed");
    }
    constexpr size_t after_ihdr = 8 + 25; // the signature and the header chunk
    png.insert(after_ihdr, phys_chunk(dpi()));
    std::ofstream out(filename, std::ios::binary);
    out.write(png.data(), static_cast<std::streamsize>(png.size()));
    out.flush(); // a full disk only shows up here
    if (!out) {
        throw Error("savefig: cannot write '" + filename.string() + "'");
    }
}

} // namespace graphlib
