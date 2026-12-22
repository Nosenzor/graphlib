#include "graphlib/contour.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

#include "core/color_mapping.hpp"
#include "graphlib/axes.hpp"
#include "graphlib/backend/renderer.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/rc.hpp"
#include "graphlib/ticker.hpp"

namespace graphlib {

namespace {

using detail::ContourGrid;

// Boundary tracing over the grid, with the same rules as contourpy's mpl2014
// algorithm (mpl's default): "above" is z > level, saddles are resolved by the
// cell average, and a cell with a single masked corner contributes the triangle
// of the other three (corner_mask=True).
//
// Outlines are chains of nodes. A node is a grid corner or the crossing of a
// level with a grid edge, so neighboring cells agree on it exactly and the
// chains can be joined by node id.
class ContourTracer {
public:
    explicit ContourTracer(const ContourGrid& grid)
        : grid_(grid), cols_(grid.x.size()), rows_(grid.y.size()), points_(cols_ * rows_) {}

    Path lines(double level) {
        for_each_cell([&](const Cell& cell) { add_chords(cell, level, 0, /*reversed=*/false); });
        return link(/*rings_by_cell=*/true);
    }

    Path band(double lower, double upper) {
        std::vector<unsigned char> uses(3 * points_, 0); // cells sharing each edge
        for_each_cell([&](const Cell& cell) {
            for (int i = 0; i < cell.n; ++i) {
                ++uses[cell.edge[static_cast<size_t>(i)]];
            }
        });
        lower_ = lower;
        upper_ = upper;
        for_each_cell([&](const Cell& cell) {
            add_chords(cell, lower, 0, /*reversed=*/false);
            add_chords(cell, upper, 1, /*reversed=*/true);
            for (int i = 0; i < cell.n; ++i) {
                if (uses[cell.edge[static_cast<size_t>(i)]] == 1) { // domain boundary
                    add_boundary(cell, i);
                }
            }
        });
        return link(/*rings_by_cell=*/false);
    }

private:
    // Corners counter-clockwise (in index space); edge i joins corner i to i+1.
    struct Cell {
        int n = 0;
        std::array<size_t, 4> corner{};
        std::array<size_t, 4> edge{};
    };
    struct Segment {
        size_t from;
        size_t to;
    };

    template <class Fn> void for_each_cell(Fn&& fn) const {
        for (size_t r = 0; r + 1 < rows_; ++r) {
            for (size_t c = 0; c + 1 < cols_; ++c) {
                const size_t k = r * cols_ + c;
                const std::array<size_t, 4> corner = {k, k + 1, k + cols_ + 1, k + cols_};
                // Edge ids: horizontal, then vertical, then diagonal (one per cell).
                const std::array<size_t, 4> edge = {k, points_ + k + 1, k + cols_, points_ + k};
                int masked = -1;
                int masked_count = 0;
                for (int i = 0; i < 4; ++i) {
                    if (!std::isfinite(grid_.z[corner[static_cast<size_t>(i)]])) {
                        masked = i;
                        ++masked_count;
                    }
                }
                if (masked_count > 1) {
                    continue;
                }
                Cell cell;
                for (int i = 0; i < 4; ++i) {
                    const auto u = static_cast<size_t>(i);
                    if (i == masked) {
                        continue;
                    }
                    const auto n = static_cast<size_t>(cell.n);
                    cell.corner[n] = corner[u];
                    cell.edge[n] = (i + 1) % 4 == masked ? 2 * points_ + k : edge[u];
                    ++cell.n;
                }
                fn(cell);
            }
        }
    }

    // Node ids: the corners, then one crossing per edge for each of two levels.
    size_t crossing_node(size_t edge, size_t level_slot) const {
        return points_ * (1 + 3 * level_slot) + edge;
    }

    Point corner_point(size_t k) const { return {grid_.x[k % cols_], grid_.y[k / cols_]}; }

    void set_crossing(size_t node, size_t a, size_t b, double level) {
        const Point pa = corner_point(a);
        const Point pb = corner_point(b);
        const double f = (level - grid_.z[a]) / (grid_.z[b] - grid_.z[a]);
        nodes_[node] = {pa.x + f * (pb.x - pa.x), pa.y + f * (pb.y - pa.y)};
    }

    // Segments across one cell, oriented with the higher side on the left.
    void add_chords(const Cell& cell, double level, size_t slot, bool reversed) {
        if (nodes_.empty()) {
            nodes_.resize(7 * points_);
        }
        struct Crossing {
            size_t node;
            bool up; // low to high along the cell boundary
        };
        std::array<Crossing, 4> crossings{};
        size_t n = 0;
        double sum = 0.0;
        for (int i = 0; i < cell.n; ++i) {
            const auto u = static_cast<size_t>(i);
            // Interpolate each edge in one direction whatever the cell, so that
            // both neighbors get the same bits.
            const size_t a = cell.corner[u];
            const size_t b = cell.corner[static_cast<size_t>((i + 1) % cell.n)];
            sum += grid_.z[a];
            const bool a_high = grid_.z[a] > level;
            const bool b_high = grid_.z[b] > level;
            if (a_high != b_high) {
                const size_t node = crossing_node(cell.edge[u], slot);
                set_crossing(node, std::min(a, b), std::max(a, b), level);
                crossings[n++] = {node, b_high};
            }
        }
        if (n == 0) {
            return;
        }
        // Leaving the high side at a down-crossing, the outline re-enters at the
        // next up-crossing, or (saddle with a low center) at the previous one.
        const bool center_high = sum / cell.n > level;
        for (size_t i = 0; i < n; ++i) {
            if (crossings[i].up) {
                continue;
            }
            const size_t from = crossings[i].node;
            const size_t to = crossings[(i + (n == 4 && !center_high ? n - 1 : 1)) % n].node;
            segments_.push_back(reversed ? Segment{to, from} : Segment{from, to});
        }
    }

    // The parts of a domain-boundary edge that lie inside the band.
    void add_boundary(const Cell& cell, int i) {
        const auto u = static_cast<size_t>(i);
        const size_t a = cell.corner[u];
        const size_t b = cell.corner[static_cast<size_t>((i + 1) % cell.n)];
        const double za = grid_.z[a];
        const double zb = grid_.z[b];
        const auto level_of = [this](double z) { return z > upper_ ? 2 : (z > lower_ ? 1 : 0); };
        int side = level_of(za); // 0 below, 1 inside, 2 above the band
        const int last = level_of(zb);
        size_t node = a;
        while (side != last) {
            const int next = side < last ? side + 1 : side - 1;
            const size_t slot = std::max(side, next) == 1 ? 0 : 1; // which level is crossed
            const size_t cross = crossing_node(cell.edge[u], slot);
            if (side == 1) {
                segments_.push_back({node, cross});
            }
            node = cross;
            side = next;
        }
        if (side == 1) {
            segments_.push_back({node, b});
        }
    }

    // Join the segments end to start into polylines and rings. rings_by_cell:
    // mpl2014 starts a ring where it enters the first cell it crosses, or at the
    // next crossing if that is the cell's north edge. The start sets the phase
    // of dashes; for fills it does not matter.
    Path link(bool rings_by_cell) {
        std::vector<size_t> by_start(segments_.size());
        for (size_t i = 0; i < by_start.size(); ++i) {
            by_start[i] = i;
        }
        std::stable_sort(by_start.begin(), by_start.end(), [this](size_t i, size_t j) {
            return segments_[i].from < segments_[j].from;
        });
        std::vector<bool> entered(nodes_.size(), false);
        for (const Segment& s : segments_) {
            entered[s.to] = true;
        }
        std::vector<bool> used(segments_.size(), false);
        const auto next_from = [&](size_t node) -> std::optional<size_t> {
            auto it =
                std::lower_bound(by_start.begin(), by_start.end(), node,
                                 [this](size_t i, size_t key) { return segments_[i].from < key; });
            for (; it != by_start.end() && segments_[*it].from == node; ++it) {
                if (!used[*it]) {
                    return *it;
                }
            }
            return std::nullopt;
        };
        const auto point = [this](size_t node) {
            return node < points_ ? corner_point(node) : nodes_[node];
        };

        Path out;
        const auto trace = [&](size_t first) {
            const size_t start = segments_[first].from;
            const Point p0 = point(start);
            out.move_to(p0.x, p0.y);
            std::optional<size_t> seg = first;
            while (seg) {
                used[*seg] = true;
                const size_t to = segments_[*seg].to;
                if (to == start) {
                    out.close_subpath();
                    return;
                }
                const Point p = point(to);
                out.line_to(p.x, p.y);
                seg = next_from(to);
            }
        };
        for (const size_t i : by_start) { // open lines start where nothing arrives
            if (!used[i] && !entered[segments_[i].from]) {
                trace(i);
            }
        }
        for (size_t i = 0; rings_by_cell && i < segments_.size(); ++i) { // in cell order
            if (!used[i]) {
                const size_t from = segments_[i].from;
                const bool north = from >= points_ && from < 2 * points_;
                trace(north ? next_from(segments_[i].to).value_or(i) : i);
            }
        }
        for (const size_t i : by_start) {
            if (!used[i]) {
                trace(i);
            }
        }
        return out;
    }

    ContourGrid grid_;
    size_t cols_;
    size_t rows_;
    size_t points_;
    double lower_ = 0.0;
    double upper_ = 0.0;
    std::vector<Point> nodes_; // crossing positions, by node id
    std::vector<Segment> segments_;
};

} // namespace

namespace detail {

Path contour_lines(const ContourGrid& grid, double level) {
    return ContourTracer(grid).lines(level);
}

Path contour_band(const ContourGrid& grid, double lower, double upper) {
    return ContourTracer(grid).band(lower, upper);
}

std::vector<double> auto_contour_levels(double zmin, double zmax) {
    // MaxNLocator(7 + 1, min_n_ticks=1) with its own default steps, not
    // AutoLocator's.
    const MaxNLocator locator(
        {.nbins = 7 + 1, .steps = {1, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 10}, .min_n_ticks = 1});
    const std::vector<double> lev = locator.tick_values(zmin, zmax);
    // Trim excess levels: keep one at/below zmin and one at/above zmax.
    const auto first_not_below = std::lower_bound(lev.begin(), lev.end(), zmin);
    const auto first_above = std::upper_bound(lev.begin(), lev.end(), zmax);
    const auto i0 = first_not_below == lev.begin() ? lev.begin() : first_not_below - 1;
    const auto i1 = first_above == lev.end() ? lev.end() : first_above + 1;
    if (i1 - i0 < 3) {
        return lev;
    }
    return {i0, i1};
}

} // namespace detail

Bbox ContourSet::data_extents() const {
    Bbox box = Bbox::null();
    for (const double v : x) {
        box.update({v, y.front()});
    }
    for (const double v : y) {
        box.update({x.front(), v});
    }
    return box;
}

void ContourSet::draw(Renderer& renderer) {
    if (!visible || levels.empty() || axes == nullptr || z.empty()) {
        return;
    }
    const Size canvas = renderer.canvas_size();
    const Affine2D tf = axes->trans_data(canvas);
    const Normalize norm{levels.front(), levels.back()};
    const detail::ContourGrid grid{x, y, z};

    const auto level_color = [&](double representative) {
        const Color col = single_color      ? *single_color
                          : cmap != nullptr ? (*cmap)(norm(representative))
                                            : Color{0, 0, 0, 1};
        return detail::with_alpha(col, alpha);
    };

    renderer.open_group(filled ? "contourf" : "contour");
    GraphicsContext gc;
    gc.clip_rect = axes->bbox_pixels(canvas);
    if (filled) {
        gc.color.a = 0;         // fills only
        gc.antialiased = false; // mpl: no seams between the bands
        for (size_t i = 0; i + 1 < levels.size(); ++i) {
            // The lowest band includes the data minimum (_get_lowers_and_uppers).
            const double lower = i == 0 && levels[0] == zmin_ ? levels[0] - 1.0 : levels[i];
            const Path region = detail::contour_band(grid, lower, levels[i + 1]);
            if (!region.empty()) {
                renderer.draw_path(gc, axes->scale_path(region), tf,
                                   level_color((levels[i] + levels[i + 1]) / 2.0));
            }
        }
    } else {
        gc.linewidth = linewidth;
        const double eps = -(zmax_ - zmin_) * 1e-15;
        for (const double level : levels) {
            const Path lines = detail::contour_lines(grid, level);
            if (lines.empty()) {
                continue;
            }
            // rc contour.negative_linestyle = 'dashed', for monochrome contours.
            gc.dashes = single_color && level < eps ? LineStyle::parse("--").dash_pattern(linewidth)
                                                    : DashPattern{};
            gc.color = level_color(level);
            renderer.draw_path(gc, axes->scale_path(lines), tf);
        }
    }
    renderer.close_group();
}

ContourSet& Axes::add_contour(std::span<const double> x, std::span<const double> y,
                              std::span<const double> z, const ContourOpts& opts, bool filled) {
    if (x.size() < 2 || y.size() < 2 || z.size() != x.size() * y.size()) {
        throw ValueError("contour: z must be len(y) x len(x), at least 2 x 2");
    }
    auto cs = std::make_unique<ContourSet>();
    cs->axes = this;
    cs->x.assign(x.begin(), x.end());
    cs->y.assign(y.begin(), y.end());
    cs->z.assign(z.begin(), z.end());
    cs->filled = filled;
    const auto finite = [](double v) { return std::isfinite(v); };
    if (!std::all_of(x.begin(), x.end(), finite) || !std::all_of(y.begin(), y.end(), finite)) {
        throw ValueError("contour: x and y must be finite");
    }
    if (std::none_of(z.begin(), z.end(), finite)) {
        throw ValueError("contour: z has no finite values");
    }
    const Normalize range = detail::autoscaled_norm(z, {}, {});
    cs->zmin_ = range.vmin;
    cs->zmax_ = range.vmax;
    if (!opts.levels.empty()) {
        cs->levels.assign(opts.levels.begin(), opts.levels.end());
        if (std::adjacent_find(cs->levels.begin(), cs->levels.end(), std::greater_equal<>{}) !=
            cs->levels.end()) {
            throw ValueError("Contour levels must be increasing");
        }
        if (filled && cs->levels.size() < 2) {
            throw ValueError("Filled contours require at least 2 levels.");
        }
    } else {
        cs->levels = detail::auto_contour_levels(cs->zmin_, cs->zmax_);
    }
    if (!opts.colors.empty()) {
        cs->single_color = to_color(opts.colors);
    } else {
        cs->cmap =
            &get_cmap(opts.cmap.empty() ? std::string_view(rc().str("image.cmap")) : opts.cmap);
    }
    cs->linewidth = opts.linewidths.value_or(rc().number("lines.linewidth"));
    cs->alpha = detail::checked_alpha(opts.alpha);
    if (filled) {
        cs->zorder = 1.0; // bands sit with the patches, below lines (mpl)
    }

    // Contours sit tight against their grid (sticky edges on all sides).
    const Bbox extent = cs->data_extents();
    ContourSet& ref = *cs;
    children_.push_back(std::move(cs));
    update_datalim({{Point{extent.x0(), extent.y0()}, Point{extent.x1(), extent.y1()}}});
    sticky_x_.insert(sticky_x_.end(), {extent.x0(), extent.x1()});
    sticky_y_.insert(sticky_y_.end(), {extent.y0(), extent.y1()});
    autoscale_view();
    return ref;
}

ContourSet& Axes::contour(std::span<const double> x, std::span<const double> y,
                          std::span<const double> z, const ContourOpts& opts) {
    return add_contour(x, y, z, opts, /*filled=*/false);
}

ContourSet& Axes::contourf(std::span<const double> x, std::span<const double> y,
                           std::span<const double> z, const ContourOpts& opts) {
    return add_contour(x, y, z, opts, /*filled=*/true);
}

} // namespace graphlib
