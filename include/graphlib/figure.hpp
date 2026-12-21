#pragma once
// Mirrors matplotlib.figure.Figure — owns the artist tree, savefig dispatch.
#include <array>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "graphlib/axes.hpp"
#include "graphlib/color.hpp"
#include "graphlib/events.hpp"
#include "graphlib/gridspec.hpp"

namespace graphlib {

namespace backend {
struct FigureWindow;
}

/// kwargs of the Figure constructor (mirrors plt.figure's figsize/dpi/facecolor).
struct FigureOpts {
    std::optional<std::array<double, 2>> figsize{}; // rc figure.figsize, inches
    std::optional<double> dpi{};                    // rc figure.dpi (SVG renders at 72, like mpl)
    std::string_view facecolor{};                   // rc figure.facecolor
};

/// kwargs of Figure::savefig.
struct SaveOpts {
    std::optional<double> dpi; // PNG only; default: the figure's dpi
    bool transparent = false;  // suppress figure/axes face patches
};

/// kwargs of Figure::subplots.
struct SubplotsOpts {
    bool sharex = false; // shared limits; inner rows lose x tick labels
    bool sharey = false;
};

/// Handle to a drawn colorbar (mirrors matplotlib.colorbar.Colorbar): owns
/// nothing, exposes the dedicated axes the gradient lives in.
class Colorbar {
public:
    explicit Colorbar(Axes& cax) : cax_(&cax) {}
    /// The colorbar's own axes (mpl `cbar.ax`).
    [[nodiscard]] Axes& ax() { return *cax_; }
    [[nodiscard]] const Axes& ax() const { return *cax_; }

private:
    Axes* cax_;
};

/// kwargs of Figure::colorbar.
struct ColorbarOpts {
    std::string_view label{};
};

/// The top level container for all the plot elements.
class Figure {
public:
    Figure() : Figure(FigureOpts{}) {}
    explicit Figure(const FigureOpts& opts);
    /// References to the axes and artists stay valid; the moved-from figure is
    /// left without any.
    Figure(Figure&& other) noexcept;
    Figure& operator=(Figure&& other) noexcept;
    ~Figure() = default;

    /// Single axes at the default rect (== add_subplot(1, 1, 1)).
    Axes& add_subplot();
    /// mpl-style grid placement, 1-based index (add_subplot(2, 2, 3)).
    Axes& add_subplot(int nrows, int ncols, int index);
    Axes& add_axes(Bbox position_fraction);

    /// Grid of axes, row-major, row 0 on top (mirrors plt.subplots).
    std::vector<std::vector<Axes*>> subplots(int nrows, int ncols, const SubplotsOpts& opts = {});

    /// Centered figure title (mirrors Figure.suptitle).
    void suptitle(std::string text);

    /// Attach a colorbar for the mappable, stealing space from its host axes
    /// (mirrors fig.colorbar geometry). Returns the colorbar's own Axes.
    Colorbar& colorbar(const AxesImage& mappable, const ColorbarOpts& opts = {});
    Colorbar& colorbar(const QuadMesh& mappable, const ColorbarOpts& opts = {});

    /// Adjust the subplot margins and gaps so that tick labels, axis labels,
    /// titles and the suptitle neither overlap nor leave the figure. `pad` is
    /// in fractions of the font size.
    void tight_layout(double pad = 1.08);

    /// The axes activated last (by adding them or with sca); creates a subplot
    /// if there are none. Adding a colorbar does not change it.
    Axes& gca();
    /// Make `ax` the current axes (mirrors Figure.sca).
    void sca(Axes& ax);
    /// Remove every axes, colorbar and the suptitle (mirrors Figure.clear).
    /// References to them become invalid.
    void clear();

    // ---- events (mirrors canvas.mpl_connect; docs/DESIGN.md §backend) ----
    /// Register a callback for a canonical event name; returns the connection id.
    int mpl_connect(std::string_view event_name, EventCallback callback) {
        return events_.connect(event_name, std::move(callback));
    }
    void mpl_disconnect(int cid) { events_.disconnect(cid); }
    /// Fill inaxes/xdata/ydata from display coordinates, then dispatch to the
    /// registered callbacks. Backends call this; tests synthesize events with it.
    void process_event(Event event, Size canvas);

    /// Render to file. The extension picks the format: .svg, .png or .pdf (none:
    /// ".png" is appended); any other throws ValueError.
    void savefig(const std::filesystem::path& filename, const SaveOpts& opts = {}) const;

    void draw(Renderer& renderer) const;

    std::array<double, 2> figsize;
    double dpi;
    Color facecolor;

    [[nodiscard]] const std::vector<std::unique_ptr<Axes>>& axes() const { return axes_; }

private:
    friend class Axes;                   // reads transparent_render_ when drawing the axes patch
    friend struct backend::FigureWindow; // the window backend, for window_closed_
    /// True while a savefig(transparent=true) render is in flight.
    [[nodiscard]] bool transparent_render() const { return transparent_render_; }

    void update_subplot_positions(); // re-derive positions from subplotpars_
    void render(Renderer& renderer, bool transparent) const; // one savefig pass
    template <class Mappable>
    Colorbar& add_colorbar(const Mappable& mappable, const ColorbarOpts& opts);
    /// Steal room from `host` for a vertical colorbar axes on its right.
    Axes& make_colorbar_axes(Axes& host);

    GridSpecOpts subplotpars_; // rc figure.subplot.*, rewritten by tight_layout
    std::vector<std::unique_ptr<Axes>> axes_;
    Axes* current_axes_ = nullptr; // owned by axes_
    std::vector<std::unique_ptr<Colorbar>> colorbars_;
    Text suptitle_; // position is set at draw time
    EventRegistry events_;
    bool window_closed_ = false;              // by the user: pause() must not reopen it
    mutable bool transparent_render_ = false; // savefig(transparent=true) scope flag
};

} // namespace graphlib
