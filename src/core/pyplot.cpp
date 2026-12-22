#include "graphlib/pyplot.hpp"

#include "graphlib/errors.hpp"

#include "graphlib/backend/interactive.hpp"

#include <algorithm>
#include <map>
#include <memory>

namespace graphlib::pyplot {

namespace {

// The pyplot state machine. Process-global and thread-confined, like
// matplotlib's Gcf.
struct Registry {
    std::map<int, std::unique_ptr<Figure>> figures;
    std::vector<int> active; // figure numbers in activation order, current last
    void activate(int num) {
        std::erase(active, num);
        active.push_back(num);
    }
};

Registry& registry() {
    static Registry r;
    return r;
}

} // namespace

Figure& figure(const FigureOpts& opts) {
    Registry& r = registry();
    const int num = r.figures.empty() ? 1 : r.figures.rbegin()->first + 1;
    return figure(num, opts);
}

Figure& figure(int num, const FigureOpts& opts) {
    Registry& r = registry();
    auto it = r.figures.find(num);
    if (it == r.figures.end()) {
        it = r.figures.emplace(num, std::make_unique<Figure>(opts)).first;
    }
    r.activate(num);
    return *it->second;
}

Figure& gcf() {
    Registry& r = registry();
    return r.active.empty() ? figure() : *r.figures.at(r.active.back());
}

Axes& gca() {
    return gcf().gca();
}

void sca(Axes& ax) {
    Registry& r = registry();
    for (const auto& [num, fig] : r.figures) {
        if (fig.get() == &ax.figure()) {
            r.activate(num);
            break;
        }
    }
    ax.figure().sca(ax);
}

void clf() {
    gcf().clear();
}
void cla() {
    gca().clear();
}

std::pair<Figure&, std::vector<std::vector<Axes*>>>
subplots(int nrows, int ncols, const SubplotsOpts& opts, const FigureOpts& fig_opts) {
    if (nrows < 1 || ncols < 1) { // before a figure exists
        throw ValueError("subplots: the number of rows and columns must be positive");
    }
    Figure& fig = figure(fig_opts);
    return {fig, fig.subplots(nrows, ncols, opts)};
}

Axes& subplot(int nrows, int ncols, int index) {
    Figure& fig = gcf();
    for (const auto& ax : fig.axes()) {
        const auto& spec = ax->subplot_spec_;
        if (spec && !ax->is_twin_ && spec->nrows == nrows && spec->ncols == ncols &&
            spec->row * ncols + spec->col + 1 == index && spec->sub.x0() == 0.0) {
            fig.sca(*ax);
            return *ax;
        }
    }
    return fig.add_subplot(nrows, ncols, index);
}

Axes& twinx() {
    return gca().twinx();
}
Axes& twiny() {
    return gca().twiny();
}

Line2D& plot(std::span<const double> x, std::span<const double> y, std::string_view fmt,
             const LineOpts& opts) {
    return gca().plot(x, y, fmt, opts);
}

Line2D& plot(std::span<const double> x, std::span<const double> y, const LineOpts& opts) {
    return gca().plot(x, y, opts);
}

Line2D& plot(std::span<const double> y, std::string_view fmt, const LineOpts& opts) {
    return gca().plot(y, fmt, opts);
}

Text& text(double x, double y, std::string s, const TextOpts& opts) {
    return gca().text(x, y, std::move(s), opts);
}

Annotation& annotate(std::string s, Point xy, const AnnotateOpts& opts) {
    return gca().annotate(std::move(s), xy, opts);
}

PathCollection& scatter(std::span<const double> x, std::span<const double> y,
                        const ScatterOpts& opts) {
    return gca().scatter(x, y, opts);
}

Legend& legend(const LegendOpts& opts) {
    return gca().legend(opts);
}

std::vector<Rectangle*> bar(std::span<const double> x, std::span<const double> height,
                            const BarOpts& opts) {
    return gca().bar(x, height, opts);
}
std::vector<Rectangle*> bar(const std::vector<std::string>& labels, std::span<const double> height,
                            const BarOpts& opts) {
    return gca().bar(labels, height, opts);
}
std::vector<Rectangle*> barh(std::span<const double> y, std::span<const double> width,
                             const BarOpts& opts) {
    return gca().barh(y, width, opts);
}
HistResult hist(std::span<const double> data, const HistOpts& opts) {
    return gca().hist(data, opts);
}
Polygon& fill_between(std::span<const double> x, std::span<const double> y1,
                      std::span<const double> y2, const FillOpts& opts) {
    return gca().fill_between(x, y1, y2, opts);
}
Polygon& fill_between(std::span<const double> x, std::span<const double> y1, const FillOpts& opts) {
    return gca().fill_between(x, y1, opts);
}
Line2D& step(std::span<const double> x, std::span<const double> y, std::string_view fmt,
             const LineOpts& opts) {
    return gca().step(x, y, fmt, opts);
}
Line2D& axhline(double y, double xmin, double xmax, const LineOpts& opts) {
    return gca().axhline(y, xmin, xmax, opts);
}
Line2D& axvline(double x, double ymin, double ymax, const LineOpts& opts) {
    return gca().axvline(x, ymin, ymax, opts);
}
Rectangle& axhspan(double ymin, double ymax, const FillOpts& opts) {
    return gca().axhspan(ymin, ymax, opts);
}
Rectangle& axvspan(double xmin, double xmax, const FillOpts& opts) {
    return gca().axvspan(xmin, xmax, opts);
}
Line2D& hlines(std::span<const double> y, double xmin, double xmax, const LineOpts& opts) {
    return gca().hlines(y, xmin, xmax, opts);
}
Line2D& vlines(std::span<const double> x, double ymin, double ymax, const LineOpts& opts) {
    return gca().vlines(x, ymin, ymax, opts);
}
ErrorbarResult errorbar(std::span<const double> x, std::span<const double> y,
                        const ErrorbarOpts& opts) {
    return gca().errorbar(x, y, opts);
}
PieResult pie(std::span<const double> sizes, const PieOpts& opts) {
    return gca().pie(sizes, opts);
}
AxesImage& imshow(std::span<const double> data, int rows, int cols, const ImshowOpts& opts) {
    return gca().imshow(data, rows, cols, opts);
}
QuadMesh& pcolormesh(std::span<const double> x_edges, std::span<const double> y_edges,
                     std::span<const double> values, const PcolorOpts& opts) {
    return gca().pcolormesh(x_edges, y_edges, values, opts);
}
ContourSet& contour(std::span<const double> x, std::span<const double> y, std::span<const double> z,
                    const ContourOpts& opts) {
    return gca().contour(x, y, z, opts);
}
ContourSet& contourf(std::span<const double> x, std::span<const double> y,
                     std::span<const double> z, const ContourOpts& opts) {
    return gca().contourf(x, y, z, opts);
}

Colorbar& colorbar(const AxesImage& mappable, const ColorbarOpts& opts) {
    return gcf().colorbar(mappable, opts);
}
Colorbar& colorbar(const QuadMesh& mappable, const ColorbarOpts& opts) {
    return gcf().colorbar(mappable, opts);
}

void suptitle(std::string t) {
    gcf().suptitle(std::move(t));
}
void title(std::string t) {
    gca().set_title(std::move(t));
}
void xlabel(std::string t) {
    gca().set_xlabel(std::move(t));
}
void ylabel(std::string t) {
    gca().set_ylabel(std::move(t));
}
void xlim(double left, double right) {
    gca().set_xlim(left, right);
}
void ylim(double bottom, double top) {
    gca().set_ylim(bottom, top);
}
void xscale(std::string_view scale) {
    gca().set_xscale(scale);
}
void yscale(std::string_view scale) {
    gca().set_yscale(scale);
}
void xticks(std::vector<double> ticks, std::vector<std::string> labels) {
    gca().set_xticks(std::move(ticks), std::move(labels));
}
void yticks(std::vector<double> ticks, std::vector<std::string> labels) {
    gca().set_yticks(std::move(ticks), std::move(labels));
}
void minorticks_on() {
    gca().minorticks_on();
}
void grid(bool on) {
    gca().grid(on);
}
void tight_layout(double pad) {
    gcf().tight_layout(pad);
}

void savefig(const std::filesystem::path& filename, const SaveOpts& opts) {
    gcf().savefig(filename, opts);
}

namespace {
std::vector<Figure*> all_figures() {
    std::vector<Figure*> out;
    for (auto& [num, fig] : registry().figures) {
        out.push_back(fig.get());
    }
    return out;
}
} // namespace

void show() {
    backend::show(all_figures());
}

void pause(double seconds) {
    backend::pause(all_figures(), seconds);
}

void close() {
    if (!registry().active.empty()) {
        close(registry().active.back());
    }
}

void close(int num) {
    Registry& r = registry();
    if (const auto it = r.figures.find(num); it != r.figures.end()) {
        backend::close(it->second.get()); // its window refers to the figure
        r.figures.erase(it);
    }
    std::erase(r.active, num);
}

void close_all() {
    Registry& r = registry();
    for (const auto& [num, fig] : r.figures) {
        backend::close(fig.get());
    }
    r.figures.clear();
    r.active.clear();
}

} // namespace graphlib::pyplot
