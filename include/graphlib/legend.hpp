#pragma once
// Mirrors matplotlib.legend.Legend: line/marker/patch handles, loc strings
// including the 'best' candidate scan (port of Legend._find_best_position).
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "graphlib/artist.hpp"
#include "graphlib/backend/renderer.hpp"
#include "graphlib/color.hpp"
#include "graphlib/graphics_context.hpp"
#include "graphlib/markers.hpp"

namespace graphlib {

class Axes;

/// kwargs of Axes::legend.
struct LegendOpts {
    std::string_view loc{};             // rc legend.loc = 'best'
    std::optional<double> fontsize{};   // rc legend.fontsize 'medium' = 10
    std::optional<bool> frameon{};      // rc legend.frameon = true
    std::optional<double> framealpha{}; // rc legend.framealpha = 0.8
};

/// matplotlib's Legend location codes, by their string names.
enum class LegendLoc {
    best = 0,
    upper_right = 1,
    upper_left = 2,
    lower_left = 3,
    lower_right = 4,
    right = 5,
    center_left = 6,
    center_right = 7,
    lower_center = 8,
    upper_center = 9,
    center = 10,
};

/// Place a legend on the figure/axes.
class Legend final : public Artist {
public:
    Legend() { zorder = 5.0; }

    /// One row: a handle sample (line, marker, or patch swatch) + the label.
    struct Entry {
        std::string label;
        Color color;
        LineStyle linestyle{};
        double linewidth = 1.5;
        const Marker* marker = nullptr;
        Color markerfacecolor;
        Color markeredgecolor;
        double markersize = 6.0;
        double markeredgewidth = 1.0;
        double marker_scale = 1.0; // rc legend.markerscale
        bool patch_swatch = false; // bar/hist/fill handles: a filled rectangle
        Color patch_facecolor;
        Color patch_edgecolor;
        double patch_linewidth = 1.0;
        /// Error bars drawn through the handle (mpl HandlerErrorbar).
        struct ErrorBars {
            bool x = false;
            bool y = false;
            Color color;
            double linewidth = 1.5;
            double capsize = 0.0; // full cap width in points, 0 for none
            double capwidth = 1.0;
        };
        std::optional<ErrorBars> errorbars;
        /// Marker height above the text baseline, fraction of the handle
        /// height: 1/2 for lines, 3/8 for scatters (rc legend.scatteryoffsets).
        double marker_y = 0.5;
        /// The sample line has butt caps (hlines/vlines handles).
        bool butt_line = false;
    };

    std::vector<Entry> entries;
    LegendLoc loc = LegendLoc::best;
    double fontsize = 10.0;
    bool frameon = true;
    double framealpha = 0.8;

    Axes* axes = nullptr;

    void draw(Renderer& renderer) override;

    /// Parse a matplotlib location string ("best", "upper right", ...).
    /// Throws graphlib::ValueError on unknown strings.
    [[nodiscard]] static LegendLoc parse_loc(std::string_view loc);

private:
    friend class Axes; // builds it; tight_layout reserves room for the frame

    // rc values captured by Axes::legend(). Pads in fractions of the font size.
    double borderpad_ = 0.4;
    double borderaxespad_ = 0.5;
    double frame_linewidth_ = 1.0;
    Color facecolor_{1, 1, 1, 1};
    Color edgecolor_{0.8, 0.8, 0.8, 1};
    Color labelcolor_{0, 0, 0, 1};

    [[nodiscard]] Bbox frame_bbox(Size canvas, double ppt) const;
};

} // namespace graphlib
