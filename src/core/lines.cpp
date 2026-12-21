#include "graphlib/lines.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#include "core/color_mapping.hpp"
#include "graphlib/axes.hpp"
#include "graphlib/backend/renderer.hpp"
#include "graphlib/errors.hpp"

namespace graphlib {

namespace detail {

ParsedFormat parse_plot_format(std::string_view fmt) {
    ParsedFormat out;
    if (fmt.empty()) {
        return out;
    }
    // Whole string as a colorspec first ("red", "C2", "#abc"), excluding "0"/"1"
    // which mean the tri_down/tri_up markers in a format string (mpl rule).
    if (fmt != "0" && fmt != "1" && is_color_like(fmt)) {
        out.color = std::string(fmt);
        return out;
    }
    size_t i = 0;
    auto fail = [&](const std::string& why) {
        throw ValueError("'" + std::string(fmt) + "' is not a valid format string (" + why + ")");
    };
    while (i < fmt.size()) {
        const char c = fmt[i];
        const std::string_view two = fmt.substr(i, 2);
        if (two == "--" || two == "-.") {
            if (out.linestyle) {
                fail("two linestyle symbols");
            }
            out.linestyle = std::string(two);
            i += 2;
        } else if (c == '-' || c == ':' || c == ' ') {
            if (out.linestyle) {
                fail("two linestyle symbols");
            }
            out.linestyle = std::string(1, c);
            i += 1;
        } else if (is_marker_char(c)) {
            if (out.marker) {
                fail("two marker symbols");
            }
            out.marker = std::string(1, c);
            i += 1;
        } else if (std::string_view("bgrcmykw").find(c) != std::string_view::npos) {
            if (out.color) {
                fail("two color symbols");
            }
            out.color = std::string(1, c);
            i += 1;
        } else if (c == 'C') {
            size_t j = i + 1;
            while (j < fmt.size() && std::isdigit(static_cast<unsigned char>(fmt[j])) != 0) {
                ++j;
            }
            if (j == i + 1) {
                fail("'C' must be followed by a number");
            }
            if (out.color) {
                fail("two color symbols");
            }
            out.color = std::string(fmt.substr(i, j - i));
            i = j;
        } else {
            fail("unrecognized character '" + std::string(1, c) + "'");
        }
    }
    return out;
}

} // namespace detail

Bbox Line2D::data_extents() const {
    Bbox box = Bbox::null();
    for (size_t i = 0; i < xdata.size(); ++i) {
        box.update({xdata[i], ydata[i]}); // NaN points are ignored by update()
    }
    return box;
}

void Line2D::draw(Renderer& renderer) {
    if (!visible || xdata.empty() || axes == nullptr) {
        return;
    }
    const Size canvas = renderer.canvas_size();
    const Affine2D tf = (x_axes_fraction || y_axes_fraction)
                            ? axes->blended_transform(x_axes_fraction, y_axes_fraction, canvas)
                            : axes->trans_data(canvas);

    GraphicsContext gc;
    gc.color = detail::with_alpha(color, alpha);
    gc.linewidth = linewidth;
    gc.dashes = linestyle.dash_pattern(linewidth);
    gc.capstyle = line_collection ? CapStyle::butt : linestyle.default_capstyle();
    gc.joinstyle = JoinStyle::round; // rc lines.solid_joinstyle / dash_joinstyle
    gc.clip_rect = axes->bbox_pixels(canvas);

    // drawstyle: expand to the step staircase before building the path.
    Path path;
    if (drawstyle == DrawStyle::normal || xdata.size() < 2) {
        path = Path::line(xdata, ydata);
    } else {
        std::vector<double> sx;
        std::vector<double> sy;
        sx.push_back(xdata[0]);
        sy.push_back(ydata[0]);
        for (size_t i = 1; i < xdata.size(); ++i) {
            switch (drawstyle) {
            case DrawStyle::steps_pre: // rise first, at the previous x
                sx.insert(sx.end(), {xdata[i - 1], xdata[i]});
                sy.insert(sy.end(), {ydata[i], ydata[i]});
                break;
            case DrawStyle::steps_post: // run first, rise at the new x
                sx.insert(sx.end(), {xdata[i], xdata[i]});
                sy.insert(sy.end(), {ydata[i - 1], ydata[i]});
                break;
            case DrawStyle::steps_mid: { // rise halfway between samples
                const double mid = (xdata[i - 1] + xdata[i]) / 2.0;
                sx.insert(sx.end(), {mid, mid, xdata[i]});
                sy.insert(sy.end(), {ydata[i - 1], ydata[i], ydata[i]});
                break;
            }
            case DrawStyle::normal:
                break;
            }
        }
        path = Path::line(sx, sy);
    }
    path = axes->scale_path(std::move(path), x_axes_fraction, y_axes_fraction);

    renderer.open_group("line2d");
    if (linestyle.drawn()) {
        renderer.draw_path(gc, path, tf);
    }
    if (marker != nullptr) {
        GraphicsContext mgc = gc;
        mgc.dashes = {};
        mgc.capstyle = CapStyle::butt;
        mgc.linewidth = markeredgewidth;
        mgc.color = detail::with_alpha(markeredgecolor, alpha);
        std::optional<Color> face;
        if (marker->filled) {
            face = detail::with_alpha(markerfacecolor, alpha);
        }
        const double s = renderer.points_to_pixels(markersize);
        if (drawstyle != DrawStyle::normal) { // markers sit on the data, not on the stairs
            path = axes->scale_path(Path::line(xdata, ydata), x_axes_fraction, y_axes_fraction);
        }
        const Affine2D marker_tf = marker->prepare(mgc, s);
        renderer.draw_markers(mgc, marker->path, marker_tf, path, tf, face);
    }
    renderer.close_group();
}

} // namespace graphlib
