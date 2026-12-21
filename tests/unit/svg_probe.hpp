#pragma once
// Render a figure to SVG text (72 dpi, like savefig) and count what is in it.
#include <string>
#include <string_view>

#include "graphlib/backend/svg.hpp"
#include "graphlib/figure.hpp"

namespace svg_probe {

inline std::string render(const graphlib::Figure& fig) {
    graphlib::SvgRenderer svg(fig.figsize[0] * 72.0, fig.figsize[1] * 72.0);
    fig.draw(svg);
    return svg.finalize();
}

inline int count(std::string_view text, std::string_view needle) {
    int n = 0;
    for (size_t at = text.find(needle); at != std::string_view::npos;
         at = text.find(needle, at + needle.size())) {
        ++n;
    }
    return n;
}

} // namespace svg_probe
