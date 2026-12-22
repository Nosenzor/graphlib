#include "graphlib/image.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/color_mapping.hpp"
#include "core/path_converters.hpp"
#include "graphlib/axes.hpp"

namespace graphlib {

Bbox AxesImage::data_extents() const {
    return Bbox::from_extents(std::min(extent[0], extent[1]), std::min(extent[2], extent[3]),
                              std::max(extent[0], extent[1]), std::max(extent[2], extent[3]));
}

void AxesImage::draw(Renderer& renderer) {
    if (!visible || data.empty() || axes == nullptr || cmap == nullptr) {
        return;
    }
    const Size canvas = renderer.canvas_size();
    const Affine2D tf = axes->trans_data(canvas);
    const Point p0 = tf.apply(axes->scale_point({extent[0], extent[2]})); // left, bottom
    const Point p1 = tf.apply(axes->scale_point({extent[1], extent[3]})); // right, top
    // ImageBuffer row 0 is the top. The extent already orients the data (origin
    // 'upper' has bottom > top); an axis inverted against it mirrors the image.
    const bool flip_x = p1.x < p0.x;
    const bool flip_y = p1.y < p0.y;

    Bbox dest = Bbox::null();
    dest.update(p0);
    dest.update(p1);
    GraphicsContext gc;
    gc.clip_rect = axes->bbox_pixels(canvas);

    // Value at a cell of the displayed image: row 0 on top, column 0 on the left.
    const auto value = [&](int row, int col) {
        row = std::clamp(row, 0, rows - 1);
        col = std::clamp(col, 0, cols - 1);
        const int src_row = origin_upper != flip_y ? row : rows - 1 - row;
        const int src_col = flip_x ? cols - 1 - col : col;
        return data[static_cast<size_t>(src_row) * static_cast<size_t>(cols) +
                    static_cast<size_t>(src_col)];
    };

    // rc image.interpolation_stage = 'auto' (_ImageBase._make_image): when each
    // cell covers 3 pixels or more both ways, the DATA is interpolated at device
    // resolution and then colored. Otherwise the backend interpolates colors.
    Interp interp = interpolation;
    Bbox target = dest;
    int out_rows = rows;
    int out_cols = cols;
    const bool nonlinear = axes->nonlinear_scale();
    const bool smooth = interpolation == Interp::bilinear;
    const bool data_stage =
        smooth && (nonlinear || (dest.width() >= 3.0 * cols && dest.height() >= 3.0 * rows));
    // On a log axis the cells are not evenly wide: every device pixel is mapped
    // back to the data on its own.
    const bool resample = data_stage || nonlinear;
    if (resample) {
        const Bbox& clip = *gc.clip_rect;
        const Bbox seen = Bbox::from_extents(std::max({dest.x0(), clip.x0(), 0.0}),
                                             std::max({dest.y0(), clip.y0(), 0.0}),
                                             std::min({dest.x1(), clip.x1(), canvas.width}),
                                             std::min({dest.y1(), clip.y1(), canvas.height}));
        if (!(seen.width() > 0.0) || !(seen.height() > 0.0)) {
            return;
        }
        target = seen;
        out_rows = std::max(1, detail::image_pixels(seen.height()));
        out_cols = std::max(1, detail::image_pixels(seen.width()));
        interp = Interp::nearest; // one image pixel per device pixel
    }
    // Position in the displayed image, in cells from its left and top edges.
    std::vector<double> cell_x;
    std::vector<double> cell_y;
    if (resample) {
        const Affine2D inv = tf.inverted();
        for (int c = 0; c < out_cols; ++c) {
            const double x = target.x0() + (c + 0.5) * target.width() / out_cols;
            double u = (x - dest.x0()) / dest.width();
            if (nonlinear) {
                const double value_x = axes->inverse_scale_point(inv.apply({x, dest.y0()})).x;
                u = (value_x - extent[0]) / (extent[1] - extent[0]);
                u = flip_x ? 1.0 - u : u;
            }
            cell_x.push_back(u * cols);
        }
        for (int r = 0; r < out_rows; ++r) {
            const double y = target.y1() - (r + 0.5) * target.height() / out_rows;
            double v = (dest.y1() - y) / dest.height();
            if (nonlinear) {
                const double value_y = axes->inverse_scale_point(inv.apply({dest.x0(), y})).y;
                v = (extent[3] - value_y) / (extent[3] - extent[2]);
                v = flip_y ? 1.0 - v : v;
            }
            cell_y.push_back(v * rows);
        }
    }
    const auto sample = [&](int r, int c) {
        const double cx = cell_x[static_cast<size_t>(c)];
        const double cy = cell_y[static_cast<size_t>(r)];
        if (!smooth) {
            return value(static_cast<int>(std::floor(cy)), static_cast<int>(std::floor(cx)));
        }
        const double u = cx - 0.5;
        const double v = cy - 0.5;
        const int iu = static_cast<int>(std::floor(u));
        const int iv = static_cast<int>(std::floor(v));
        const double du = u - iu;
        const double dv = v - iv;
        // A NaN cell blanks every pixel it contributes to, like mpl's mask.
        return (1.0 - dv) * ((1.0 - du) * value(iv, iu) + du * value(iv, iu + 1)) +
               dv * ((1.0 - du) * value(iv + 1, iu) + du * value(iv + 1, iu + 1));
    };

    // Data -> RGBA through norm + colormap (artist alpha baked in).
    ImageBuffer buf;
    buf.width = out_cols;
    buf.height = out_rows;
    buf.rgba.reserve(static_cast<size_t>(out_cols) * static_cast<size_t>(out_rows) * 4);
    const Normalize norm{vmin, vmax};
    const double a_mult = std::clamp(alpha.value_or(1.0), 0.0, 1.0);
    const auto put = [&](double channel) {
        buf.rgba.push_back(static_cast<unsigned char>(std::lround(channel * 255.0)));
    };
    for (int r = 0; r < out_rows; ++r) {
        for (int c = 0; c < out_cols; ++c) {
            const Color col = detail::map_value(*cmap, norm, resample ? sample(r, c) : value(r, c));
            put(col.r);
            put(col.g);
            put(col.b);
            put(col.a * a_mult);
        }
    }

    renderer.open_group("image");
    renderer.draw_image(gc, target, buf, interp);
    renderer.close_group();
}

} // namespace graphlib
