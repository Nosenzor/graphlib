#pragma once
// Mirrors matplotlib.axis — the tick pipeline (docs/DESIGN.md §8). Owned by Axes.
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "graphlib/backend/renderer.hpp"
#include "graphlib/ticker.hpp"

namespace graphlib {

class Axes;

/// A single x- or y-axis: the locator/formatter tick pipeline plus tick drawing
/// (mirrors matplotlib.axis.Axis; Kind selects x or y instead of subclassing).
class Axis {
public:
    enum class Kind { x, y };

    explicit Axis(Kind kind);

    void set_major_locator(std::unique_ptr<Locator> loc);
    void set_major_formatter(std::unique_ptr<Formatter> fmt) {
        ticker_->formatter = std::move(fmt);
        ticker_->default_formatter = false;
    }
    void set_minor_locator(std::unique_ptr<Locator> loc) {
        ticker_->minor_locator = std::move(loc);
    }
    [[nodiscard]] Locator& major_locator() { return *ticker_->locator; }
    [[nodiscard]] const Locator& major_locator() const { return *ticker_->locator; }
    [[nodiscard]] Locator* minor_locator() { return ticker_->minor_locator.get(); }
    [[nodiscard]] const Locator* minor_locator() const { return ticker_->minor_locator.get(); }
    [[nodiscard]] Kind kind() const { return kind_; }

    struct TickData {
        std::vector<double> locs;        // trimmed to the view interval
        std::vector<std::string> labels; // parallel to locs
        std::string offset_text;         // axis-end offset/scale ("1e6", "+1e8")
    };

    /// Run locator + formatter for the current view (ticks are computed at draw
    /// time — DESIGN §3). Public so tests can pin the pipeline without a backend.
    [[nodiscard]] TickData compute_ticks(const Axes& axes) const;

    /// Move ticks and labels to the far side: right for y, top for x
    /// (mirrors ax.yaxis.tick_right() / ax.xaxis.tick_top()).
    void tick_right() { ticks_far_side_ = true; }
    void tick_top() { ticks_far_side_ = true; }
    /// Back to the default side: left for y, bottom for x.
    void tick_left() { ticks_far_side_ = false; }
    void tick_bottom() { ticks_far_side_ = false; }
    [[nodiscard]] bool ticks_far_side() const { return ticks_far_side_; }

    /// Side of the axis label: "left"/"right" for y, "bottom"/"top" for x. The
    /// tick_*() methods leave it alone, like mpl's.
    void set_label_position(std::string_view position);
    [[nodiscard]] bool label_far_side() const { return label_far_side_; }

    /// Tick marks + labels (grid lines are drawn earlier by Axes, below data).
    /// far_side: right for y / top for x (twin axes). with_labels: sharex/sharey
    /// hide inner labels but keep the marks.
    void draw_ticks(Renderer& renderer, const Axes& axes, const TickData& ticks,
                    bool far_side = false, bool with_labels = true) const;

    /// Minor tick locations for the current view, without those that coincide with
    /// a major tick (empty without a minor locator).
    [[nodiscard]] std::vector<double> compute_minor_ticks(const Axes& axes) const;
    /// Labels for minor tick locations. As in mpl, only log axes label minor
    /// ticks, and only when the view spans at most one decade.
    [[nodiscard]] std::vector<std::string> minor_tick_labels(const Axes& axes,
                                                             const std::vector<double>& locs) const;
    /// Minor tick marks + labels (rc {x,y}tick.minor.*).
    void draw_minor_ticks(Renderer& renderer, const Axes& axes, const std::vector<double>& locs,
                          bool far_side = false, bool with_labels = true) const;

    /// Port of X/YAxis.get_tick_space: how many labels fit along `length_pt`
    /// (heuristic: label aspect 3:1 on x, spacing 2 on y).
    [[nodiscard]] static int tick_space(Kind kind, double length_pt, double label_fontsize_pt);

private:
    friend class Axes; // decoration layout measures the tick labels
    /// Union of the major and minor tick label extents, px (null when there are none).
    [[nodiscard]] Bbox ticklabel_bbox(const Axes& axes, const TickData& ticks, Size canvas,
                                      double ppt, bool far_side) const;

    // One set of locators and formatter for a whole share group (mpl Ticker).
    struct Ticker {
        std::unique_ptr<Locator> locator;
        std::unique_ptr<Formatter> formatter;
        std::unique_ptr<Locator> minor_locator;
        // Whose box and label size set the tick density (mpl locator.axis): the
        // axes that installed the locator. Null on an Axis without an Axes.
        const Axes* owner = nullptr;
        // False once the user chose one (mpl isDefault_majloc/majfmt); category
        // labels then leave it alone.
        bool default_locator = true;
        bool default_formatter = true;
        std::shared_ptr<std::vector<std::string>> categories =
            std::make_shared<std::vector<std::string>>(); // of bar(labels), as positions 0, 1, ...
    };
    void share_ticker(const Axis& other) { ticker_ = other.ticker_; }

    // rc {x,y}tick.* captured at creation, like every mpl artist.
    struct TickStyle {
        double major_size = 0.0; // sizes, widths and pads in points
        double major_width = 0.0;
        double major_pad = 0.0;
        double minor_size = 0.0;
        double minor_width = 0.0;
        double minor_pad = 0.0;
        double labelsize = 0.0;
        Color color;
    };

    /// Hand the locator the axis state it asks for in mpl (get_tick_space,
    /// get_minpos), then run it over the current view.
    [[nodiscard]] std::vector<double> run_locator(Locator& locator, const Axes& axes) const;

    bool ticks_far_side_ = false;
    bool label_far_side_ = false;
    TickStyle style_;
    Kind kind_;
    const Axes* axes_ = nullptr; // set by the owning Axes
    std::shared_ptr<Ticker> ticker_;
};

} // namespace graphlib
