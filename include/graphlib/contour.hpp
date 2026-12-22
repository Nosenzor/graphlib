#pragma once
// Mirrors matplotlib.contour.ContourSet — iso-lines and filled bands over a
// regular grid, extracted with marching squares.
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "graphlib/artist.hpp"
#include "graphlib/colormaps.hpp"
#include "graphlib/path.hpp"

namespace graphlib {

class Axes;

/// kwargs of Axes::contour / contourf.
struct ContourOpts {
    std::span<const double> levels{};   // explicit; default: MaxNLocator over the data range
    std::string_view cmap{};            // rc image.cmap = 'viridis'
    std::string_view colors{};          // single color for all levels (overrides cmap)
    std::optional<double> linewidths{}; // contour lines; rc lines.linewidth
    std::optional<double> alpha{};
};

/// Store a set of contour lines or filled regions.
class ContourSet final : public Artist {
public:
    ContourSet() { zorder = 2.0; } // mpl contour zorder

    std::vector<double> x; // column coordinates (size cols)
    std::vector<double> y; // row coordinates (size rows)
    std::vector<double> z; // rows x cols, row-major
    std::vector<double> levels;
    bool filled = false;
    const Colormap* cmap = nullptr;
    std::optional<Color> single_color;
    double linewidth = 1.5;

    Axes* axes = nullptr;

    void draw(Renderer& renderer) override;
    [[nodiscard]] Bbox data_extents() const;

private:
    friend class Axes;  // builds it
    double zmin_ = 0.0; // finite data range
    double zmax_ = 0.0;
};

namespace detail {
/// Regular grid view used by the contour extraction: z is rows x cols,
/// row-major; non-finite samples are masked.
struct ContourGrid {
    std::span<const double> x;
    std::span<const double> y;
    std::span<const double> z;
};
/// Iso-lines at `level`: joined polylines, closed where they do not reach the
/// domain edge.
[[nodiscard]] Path contour_lines(const ContourGrid& grid, double level);
/// Outline of the region lower < z <= upper, holes wound the other way.
[[nodiscard]] Path contour_band(const ContourGrid& grid, double lower, double upper);
/// Port of ContourSet._autolev for the default level count.
[[nodiscard]] std::vector<double> auto_contour_levels(double zmin, double zmax);
} // namespace detail

} // namespace graphlib
