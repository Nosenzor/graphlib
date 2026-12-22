#include "graphlib/figure.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <tuple>
#include <utility>

#include "backends/stb_limits.hpp"
#include "core/annotate.hpp"
#include "core/warn.hpp"
#include "graphlib/backend/agg.hpp"
#include "graphlib/backend/pdf.hpp"
#include "graphlib/backend/svg.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/gridspec.hpp"
#include "graphlib/rc.hpp"

namespace graphlib {

namespace {
std::string lower_ext(const std::filesystem::path& filename) {
    std::string ext = filename.extension().string();
    if (!ext.empty()) {
        ext.erase(0, 1); // the dot
    }
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return ext;
}

GridSpecOpts rc_subplotpars() {
    return {.left = rc().number("figure.subplot.left"),
            .right = rc().number("figure.subplot.right"),
            .bottom = rc().number("figure.subplot.bottom"),
            .top = rc().number("figure.subplot.top"),
            .wspace = rc().number("figure.subplot.wspace"),
            .hspace = rc().number("figure.subplot.hspace")};
}

void write_file(const std::filesystem::path& filename, const std::string& bytes) {
    std::ofstream out(filename, std::ios::binary);
    out << bytes;
    out.flush();
    if (!out) {
        throw Error("savefig: cannot write '" + filename.string() + "'");
    }
}
} // namespace

Figure::Figure(const FigureOpts& opts) {
    if (opts.figsize) {
        figsize = *opts.figsize;
    } else {
        const auto& v = std::get<std::vector<double>>(rc().at("figure.figsize"));
        figsize = {v[0], v[1]};
    }
    for (const double side : figsize) {
        if (!(side > 0.0) || !std::isfinite(side)) {
            throw ValueError("figure size must be positive finite");
        }
    }
    dpi = opts.dpi.value_or(rc().number("figure.dpi"));
    facecolor = opts.facecolor.empty() ? rc().color("figure.facecolor") : to_color(opts.facecolor);
    subplotpars_ = rc_subplotpars();
}

Figure::Figure(Figure&& other) noexcept
    : figsize(other.figsize), dpi(other.dpi), facecolor(other.facecolor) {
    *this = std::move(other);
}

Figure& Figure::operator=(Figure&& other) noexcept {
    if (this == &other) {
        return *this;
    }
    figsize = other.figsize;
    dpi = other.dpi;
    facecolor = other.facecolor;
    subplotpars_ = other.subplotpars_;
    colorbars_ = std::exchange(other.colorbars_, {});
    axes_ = std::exchange(other.axes_, {});
    current_axes_ = std::exchange(other.current_axes_, nullptr);
    suptitle_ = std::exchange(other.suptitle_, Text{});
    events_ = std::exchange(other.events_, EventRegistry{});
    window_closed_ = std::exchange(other.window_closed_, false);
    for (const auto& ax : axes_) {
        ax->figure_ = this;
    }
    return *this;
}

Axes& Figure::add_subplot() {
    return add_subplot(1, 1, 1);
}

Axes& Figure::add_subplot(int nrows, int ncols, int index) {
    const GridSpec gs(nrows, ncols, subplotpars_); // validates the grid shape
    if (index < 1 || index > nrows * ncols) {
        throw ValueError("add_subplot: index out of range (1-based, like matplotlib)");
    }
    const int row = (index - 1) / ncols;
    const int col = (index - 1) % ncols;
    Axes& ax = add_axes(gs.cell(row, col));
    ax.subplot_spec_ = Axes::SubplotSpec{.nrows = nrows, .ncols = ncols, .row = row, .col = col};
    return ax;
}

Axes& Figure::add_axes(Bbox position_fraction) {
    axes_.push_back(std::make_unique<Axes>(*this, position_fraction));
    current_axes_ = axes_.back().get();
    return *current_axes_;
}

std::vector<std::vector<Axes*>> Figure::subplots(int nrows, int ncols, const SubplotsOpts& opts) {
    if (nrows < 1 || ncols < 1) {
        throw ValueError("subplots: the number of rows and columns must be positive");
    }
    std::vector<std::vector<Axes*>> grid(static_cast<size_t>(nrows));
    auto share_x = opts.sharex ? std::make_shared<Axes::ShareGroup>() : nullptr;
    auto share_y = opts.sharey ? std::make_shared<Axes::ShareGroup>() : nullptr;
    for (int r = 0; r < nrows; ++r) {
        for (int c = 0; c < ncols; ++c) {
            Axes& ax = add_subplot(nrows, ncols, r * ncols + c + 1);
            if (share_x) {
                ax.join_share_x(share_x);
            }
            if (share_y) {
                ax.join_share_y(share_y);
            }
            // sharex: only the bottom row keeps x labels; sharey: first column.
            ax.set_tick_label_visibility(!opts.sharex || r == nrows - 1, !opts.sharey || c == 0);
            grid[static_cast<size_t>(r)].push_back(&ax);
        }
    }
    return grid;
}

// mpl suptitle: centered at y=0.98, va='top', rc figure.titlesize = 'large'.
void Figure::suptitle(std::string text) {
    suptitle_.text = std::move(text);
    suptitle_.fontsize = rc().fontsize("figure.titlesize");
    suptitle_.color = rc().color("text.color");
    suptitle_.ha = HAlign::center;
    suptitle_.va = VAlign::top;
}

void Figure::process_event(Event event, Size canvas) {
    event.figure = this;
    // Hit-test axes from topmost (last added) down, mpl-style.
    for (auto it = axes_.rbegin(); it != axes_.rend(); ++it) {
        Axes& ax = **it;
        if (ax.bbox_pixels(canvas).contains({event.x, event.y})) {
            event.inaxes = &ax;
            const Point data = ax.trans_data(canvas).inverted().apply({event.x, event.y});
            const Point p = ax.inverse_scale_point(data); // undo log mapping
            event.xdata = p.x;
            event.ydata = p.y;
            break;
        }
    }
    events_.emit(event);
}

namespace {
Bbox sub_rect(const Bbox& box, const Bbox& fraction) {
    return Bbox::from_extents(
        box.x0() + fraction.x0() * box.width(), box.y0() + fraction.y0() * box.height(),
        box.x0() + fraction.x1() * box.width(), box.y0() + fraction.y1() * box.height());
}
} // namespace

// Port of colorbar.make_axes_gridspec / make_axes (location='right',
// fraction=0.15, pad=0.05, shrink=1, aspect=20).
Axes& Figure::make_colorbar_axes(Axes& host) {
    const Bbox keep = Bbox::from_extents(0.0, 0.0, 1.0 - 0.15 - 0.05, 1.0);
    const Bbox steal = Bbox::from_extents(1.0 - 0.15, 0.0, 1.0, 1.0);

    Axes* const current = current_axes_; // fig.colorbar leaves gca() alone
    Axes& cax = add_axes(sub_rect(host.position, steal));
    current_axes_ = current;
    cax.grid(false); // whatever rc axes.grid says
    cax.box_aspect_ = 20.0;
    cax.anchor_x_ = 0.0;
    if (host.subplot_spec_) {
        cax.subplot_spec_ = host.subplot_spec_;
        cax.subplot_spec_->sub = sub_rect(host.subplot_spec_->sub, steal);
    }
    const Bbox shrunk = sub_rect(host.position, keep);
    std::vector<Axes*> group{&host};
    if (host.twin_group_) { // twins stay glued to their host
        group = host.twin_group_->members;
    }
    for (Axes* ax : group) {
        ax->position = shrunk;
        ax->anchor_x_ = 1.0;
        if (ax->subplot_spec_) {
            ax->subplot_spec_->sub = sub_rect(ax->subplot_spec_->sub, keep);
        }
    }
    return cax;
}

namespace {
void fill_colorbar(Axes& cax, const Colormap& cmap, double vmin, double vmax,
                   std::optional<double> alpha, const ColorbarOpts& opts) {
    std::vector<double> gradient(256);
    for (size_t i = 0; i < gradient.size(); ++i) {
        gradient[i] = vmin + (vmax - vmin) * static_cast<double>(i) / 255.0;
    }
    cax.imshow(gradient, 256, 1,
               {.cmap = cmap.name(),
                .vmin = vmin,
                .vmax = vmax,
                .origin = "lower",
                .extent = {{0.0, 1.0, vmin, vmax}},
                .interpolation = "nearest",
                .alpha = alpha,
                .aspect = "auto"});
    cax.set_xticks({});       // no x axis on a colorbar
    cax.yaxis().tick_right(); // values read on the right, like mpl
    cax.yaxis().set_label_position("right");
    if (!opts.label.empty()) {
        cax.set_ylabel(std::string(opts.label));
    }
}
} // namespace

template <class Mappable>
Colorbar& Figure::add_colorbar(const Mappable& mappable, const ColorbarOpts& opts) {
    if (mappable.axes == nullptr || &mappable.axes->figure() != this) {
        throw ValueError("colorbar: the mappable must belong to this figure");
    }
    // Constant data still gets a scale. The mappable's own norm widens with it,
    // so that its color matches the bar (Colorbar._process_values).
    for (const auto& child : mappable.axes->children_) {
        if (child.get() == &mappable) {
            auto& owned = static_cast<Mappable&>(*child);
            std::tie(owned.vmin, owned.vmax) = detail::nonsingular(owned.vmin, owned.vmax, 0.1);
        }
    }
    Axes& cax = make_colorbar_axes(*mappable.axes);
    fill_colorbar(cax, *mappable.cmap, mappable.vmin, mappable.vmax, mappable.alpha, opts);
    colorbars_.push_back(std::make_unique<Colorbar>(cax));
    return *colorbars_.back();
}

Colorbar& Figure::colorbar(const AxesImage& mappable, const ColorbarOpts& opts) {
    return add_colorbar(mappable, opts);
}

Colorbar& Figure::colorbar(const QuadMesh& mappable, const ColorbarOpts& opts) {
    return add_colorbar(mappable, opts);
}

Axes& Figure::gca() {
    return current_axes_ != nullptr ? *current_axes_ : add_subplot();
}

void Figure::sca(Axes& ax) {
    if (&ax.figure() != this) {
        throw ValueError("sca: the Axes must belong to this figure");
    }
    current_axes_ = &ax;
}

void Figure::clear() {
    colorbars_.clear();
    axes_.clear();
    current_axes_ = nullptr;
    suptitle_ = Text{};
    subplotpars_ = rc_subplotpars();
}

void Figure::draw(Renderer& renderer) const {
    for (const auto& ax : axes_) {
        ax->apply_datalim_aspect(renderer.canvas_size());
    }
    renderer.open_group("figure");
    if (!transparent_render_ && facecolor.a > 0) {
        const Size canvas = renderer.canvas_size();
        Path patch;
        patch.move_to(0, 0);
        patch.line_to(canvas.width, 0);
        patch.line_to(canvas.width, canvas.height);
        patch.line_to(0, canvas.height);
        patch.close_subpath();
        GraphicsContext gc;
        gc.color.a = 0; // rc figure.edgecolor is effectively invisible by default
        renderer.draw_path(gc, patch, Affine2D::identity(), facecolor);
    }
    for (const auto& ax : axes_) {
        ax->draw(renderer);
    }
    if (!suptitle_.text.empty()) {
        const Size canvas = renderer.canvas_size();
        Text title = suptitle_;
        title.position = {0.5 * canvas.width, 0.98 * canvas.height};
        title.draw(renderer);
    }
    renderer.close_group();
}

void Figure::update_subplot_positions() {
    for (const auto& ax : axes_) {
        if (ax->subplot_spec_) {
            const Axes::SubplotSpec& spec = *ax->subplot_spec_;
            const Bbox cell =
                GridSpec(spec.nrows, spec.ncols, subplotpars_).cell(spec.row, spec.col);
            ax->position = sub_rect(cell, spec.sub);
        }
    }
}

// Port of _tight_layout.get_tight_layout_figure + _auto_adjust_subplotpars
// (h_pad/w_pad/rect at their defaults).
void Figure::tight_layout(double pad) {
    const Size canvas{figsize[0] * 72.0, figsize[1] * 72.0}; // 1 px == 1 pt

    // Axes sharing a grid cell (twins, colorbars) are measured together.
    struct Cell {
        int nrows, ncols, row, col;
        Bbox tight = Bbox::null();
    };
    std::vector<Cell> cells;
    bool incompatible = false;
    for (const auto& ax : axes_) {
        ax->apply_datalim_aspect(canvas);
    }
    for (const auto& ax : axes_) {
        if (!ax->subplot_spec_) {
            incompatible = true;
            continue;
        }
        const Axes::SubplotSpec& spec = *ax->subplot_spec_;
        auto it = std::find_if(cells.begin(), cells.end(), [&](const Cell& c) {
            return c.nrows == spec.nrows && c.ncols == spec.ncols && c.row == spec.row &&
                   c.col == spec.col;
        });
        if (it == cells.end()) {
            it = cells.insert(cells.end(), Cell{spec.nrows, spec.ncols, spec.row, spec.col});
        }
        it->tight.update(ax->layout_bbox(canvas, 1.0));
    }
    if (incompatible) {
        detail::warn("This figure includes Axes that are not compatible with tight_layout, so "
                     "results might be incorrect.");
    }
    if (cells.empty()) {
        return;
    }
    int rows = 1;
    int cols = 1;
    for (const Cell& c : cells) {
        rows = std::max(rows, c.nrows);
        cols = std::max(cols, c.ncols);
    }

    // Decoration overhang per grid gap: hspaces[row][0..cols], vspaces[0..rows][col].
    const auto nr = static_cast<size_t>(rows);
    const auto nc = static_cast<size_t>(cols);
    std::vector<std::vector<double>> hspaces(nr, std::vector<double>(nc + 1, 0.0));
    std::vector<std::vector<double>> vspaces(nr + 1, std::vector<double>(nc, 0.0));
    for (const Cell& c : cells) {
        if (rows % c.nrows != 0 || cols % c.ncols != 0) {
            detail::warn("tight_layout not applied: number of rows and columns in subplot "
                         "specifications must be multiples of one another.");
            return;
        }
        const Bbox cell = GridSpec(c.nrows, c.ncols, subplotpars_).cell(c.row, c.col);
        const size_t dr = nr / static_cast<size_t>(c.nrows);
        const size_t dc = nc / static_cast<size_t>(c.ncols);
        const size_t r0 = static_cast<size_t>(c.row) * dr;
        const size_t c0 = static_cast<size_t>(c.col) * dc;
        for (size_t r = r0; r < r0 + dr; ++r) {
            hspaces[r][c0] += cell.x0() - c.tight.x0() / canvas.width;
            hspaces[r][c0 + dc] += c.tight.x1() / canvas.width - cell.x1();
        }
        for (size_t k = c0; k < c0 + dc; ++k) {
            vspaces[r0][k] += c.tight.y1() / canvas.height - cell.y1();
            vspaces[r0 + dr][k] += cell.y0() - c.tight.y0() / canvas.height;
        }
    }

    const double pad_pt = pad * rc().number("font.size");
    const double pad_x = pad_pt / canvas.width;
    const double pad_y = pad_pt / canvas.height;
    // Margins can be negative for axes with an aspect applied.
    const auto column_max = [&](size_t k) {
        double m = -std::numeric_limits<double>::infinity();
        for (const auto& row : hspaces) {
            m = std::max(m, row[k]);
        }
        return m;
    };
    const auto row_max = [&](size_t r) {
        return *std::max_element(vspaces[r].begin(), vspaces[r].end());
    };
    const double left = std::max(column_max(0), 0.0) + pad_x;
    const double right = std::max(column_max(nc), 0.0) + pad_x;
    double top = std::max(row_max(0), 0.0) + pad_y;
    const double bottom = std::max(row_max(nr), 0.0) + pad_y;
    if (!suptitle_.text.empty()) {
        top += detail::text_window_extent(suptitle_, canvas, 1.0).height() / canvas.height + pad_y;
    }
    if (left + right >= 1.0 || top + bottom >= 1.0) {
        detail::warn("Tight layout not applied. The margins cannot be made large enough to "
                     "accommodate all Axes decorations.");
        return;
    }

    GridSpecOpts pars = subplotpars_;
    pars.left = left;
    pars.right = 1.0 - right;
    pars.bottom = bottom;
    pars.top = 1.0 - top;
    if (cols > 1) {
        double gap = -std::numeric_limits<double>::infinity();
        for (size_t k = 1; k < nc; ++k) {
            gap = std::max(gap, column_max(k));
        }
        gap += pad_x;
        const double w = (1.0 - right - left - gap * (cols - 1)) / cols;
        if (w < 0.0) {
            detail::warn("Tight layout not applied. tight_layout cannot make Axes width small "
                         "enough to accommodate all Axes decorations.");
            return;
        }
        pars.wspace = gap / w;
    }
    if (rows > 1) {
        double gap = -std::numeric_limits<double>::infinity();
        for (size_t r = 1; r < nr; ++r) {
            gap = std::max(gap, row_max(r));
        }
        gap += pad_y;
        const double h = (1.0 - top - bottom - gap * (rows - 1)) / rows;
        if (h < 0.0) {
            detail::warn("Tight layout not applied. tight_layout cannot make Axes height small "
                         "enough to accommodate all Axes decorations.");
            return;
        }
        pars.hspace = gap / h;
    }
    subplotpars_ = pars;
    update_subplot_positions();
}

void Figure::render(Renderer& renderer, bool transparent) const {
    // Restored even when drawing throws (a bad mathtext string, say).
    struct Scope {
        bool& flag;
        ~Scope() { flag = false; }
    } scope{transparent_render_};
    transparent_render_ = transparent;
    draw(renderer);
}

void Figure::savefig(const std::filesystem::path& filename, const SaveOpts& opts) const {
    const std::string ext = lower_ext(filename);
    if (ext.empty()) { // rc savefig.format = 'png'
        std::filesystem::path with_ext = filename;
        with_ext += filename.string().ends_with('.') ? "png" : ".png";
        savefig(with_ext, opts);
        return;
    }
    // The vector formats render at 72 dpi on a pt-sized canvas, exactly like
    // matplotlib's; dpi applies to raster output.
    if (ext == "svg") {
        SvgRenderer renderer(figsize[0] * 72.0, figsize[1] * 72.0);
        render(renderer, opts.transparent);
        write_file(filename, renderer.finalize());
        return;
    }
    if (ext == "png") {
        const double render_dpi = opts.dpi.value_or(dpi); // rc savefig.dpi = 'figure'
        if (!(render_dpi > 0) || !std::isfinite(render_dpi)) {
            throw ValueError("savefig: dpi must be positive");
        }
        detail::check_png_size(figsize[0] * render_dpi, figsize[1] * render_dpi);
        // Truncated like mpl's canvas; the epsilon keeps 6.4 in x 100 dpi whole.
        const int w = static_cast<int>(figsize[0] * render_dpi + 1e-9);
        const int h = static_cast<int>(figsize[1] * render_dpi + 1e-9);
        if (w < 1 || h < 1) {
            throw ValueError("savefig: the image would have no pixels");
        }
        AggRenderer renderer(w, h, render_dpi);
        renderer.set_canvas_size({figsize[0] * render_dpi, figsize[1] * render_dpi});
        render(renderer, opts.transparent);
        renderer.write_png(filename);
        return;
    }
    if (ext == "pdf") {
        PdfRenderer renderer(figsize[0] * 72.0, figsize[1] * 72.0);
        render(renderer, opts.transparent);
        write_file(filename, renderer.finalize());
        return;
    }
    throw ValueError("savefig: unknown format '" + ext + "' (supported: svg, png, pdf)");
}

} // namespace graphlib
