#pragma once
// The scripting layer — mirrors matplotlib.pyplot's stateful API.
// Canonical usage:  namespace plt = graphlib::pyplot;
// State (figure registry, current figure/axes) is process-global and
// thread-confined, exactly like matplotlib.
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "graphlib/figure.hpp"
#include "graphlib/style.hpp"

namespace graphlib::pyplot {

namespace style = graphlib::style; // plt::style::use("ggplot")

/// Create a new figure and make it current (plt.figure()).
Figure& figure(const FigureOpts& opts = {});
/// Create or activate figure `num` (plt.figure(num)).
Figure& figure(int num, const FigureOpts& opts = {});
/// Current figure (created on demand).
Figure& gcf();
/// Current axes of the current figure (created on demand).
Axes& gca();
/// Make `ax` (and its figure) current.
void sca(Axes& ax);
/// Clear the current figure / the current axes.
void clf();
void cla();

/// Create a figure and a grid of axes: `auto [fig, axs] = plt::subplots(2, 2);`.
std::pair<Figure&, std::vector<std::vector<Axes*>>> subplots(int nrows = 1, int ncols = 1,
                                                             const SubplotsOpts& opts = {},
                                                             const FigureOpts& fig_opts = {});
/// Add a subplot to the current figure, or return the one already in that cell
/// (1-based index), and make it current.
Axes& subplot(int nrows, int ncols, int index);
/// Twin of the current axes with its own y axis (twinx) or x axis (twiny).
Axes& twinx();
Axes& twiny();

Line2D& plot(std::span<const double> x, std::span<const double> y, std::string_view fmt = "",
             const LineOpts& opts = {});
Line2D& plot(std::span<const double> x, std::span<const double> y, const LineOpts& opts);
Line2D& plot(std::span<const double> y, std::string_view fmt = "", const LineOpts& opts = {});
Text& text(double x, double y, std::string s, const TextOpts& opts = {});
Annotation& annotate(std::string s, Point xy, const AnnotateOpts& opts = {});
PathCollection& scatter(std::span<const double> x, std::span<const double> y,
                        const ScatterOpts& opts = {});
Legend& legend(const LegendOpts& opts = {});
std::vector<Rectangle*> bar(std::span<const double> x, std::span<const double> height,
                            const BarOpts& opts = {});
std::vector<Rectangle*> bar(const std::vector<std::string>& labels, std::span<const double> height,
                            const BarOpts& opts = {});
std::vector<Rectangle*> barh(std::span<const double> y, std::span<const double> width,
                             const BarOpts& opts = {});
HistResult hist(std::span<const double> data, const HistOpts& opts = {});
Polygon& fill_between(std::span<const double> x, std::span<const double> y1,
                      std::span<const double> y2, const FillOpts& opts = {});
Polygon& fill_between(std::span<const double> x, std::span<const double> y1,
                      const FillOpts& opts = {});
Line2D& step(std::span<const double> x, std::span<const double> y, std::string_view fmt = "",
             const LineOpts& opts = {});
Line2D& axhline(double y, double xmin = 0.0, double xmax = 1.0, const LineOpts& opts = {});
Line2D& axvline(double x, double ymin = 0.0, double ymax = 1.0, const LineOpts& opts = {});
Rectangle& axhspan(double ymin, double ymax, const FillOpts& opts = {});
Rectangle& axvspan(double xmin, double xmax, const FillOpts& opts = {});
Line2D& hlines(std::span<const double> y, double xmin, double xmax, const LineOpts& opts = {});
Line2D& vlines(std::span<const double> x, double ymin, double ymax, const LineOpts& opts = {});
ErrorbarResult errorbar(std::span<const double> x, std::span<const double> y,
                        const ErrorbarOpts& opts = {});
PieResult pie(std::span<const double> sizes, const PieOpts& opts = {});
AxesImage& imshow(std::span<const double> data, int rows, int cols, const ImshowOpts& opts = {});
QuadMesh& pcolormesh(std::span<const double> x_edges, std::span<const double> y_edges,
                     std::span<const double> values, const PcolorOpts& opts = {});
ContourSet& contour(std::span<const double> x, std::span<const double> y, std::span<const double> z,
                    const ContourOpts& opts = {});
ContourSet& contourf(std::span<const double> x, std::span<const double> y,
                     std::span<const double> z, const ContourOpts& opts = {});

/// Add a colorbar for `mappable` to the current figure.
Colorbar& colorbar(const AxesImage& mappable, const ColorbarOpts& opts = {});
Colorbar& colorbar(const QuadMesh& mappable, const ColorbarOpts& opts = {});

void title(std::string t);
void suptitle(std::string t);
void xlabel(std::string t);
void ylabel(std::string t);
void xlim(double left, double right);
void ylim(double bottom, double top);
void xscale(std::string_view scale); // "linear" | "log"
void yscale(std::string_view scale);
void xticks(std::vector<double> ticks, std::vector<std::string> labels = {});
void yticks(std::vector<double> ticks, std::vector<std::string> labels = {});
void minorticks_on();
void grid(bool on = true);
void tight_layout(double pad = 1.08);

void savefig(const std::filesystem::path& filename, const SaveOpts& opts = {});

/// Open windows for every figure and block until all are closed (plt.show).
/// Requires a build with -DGRAPHLIB_INTERACTIVE=ON; throws ValueError otherwise.
void show();
/// Pump window events for `seconds` (plt.pause) — the animation heartbeat.
void pause(double seconds);

/// Close the current figure, or figure `num`. The figure activated last among
/// the remaining ones becomes current.
void close();
void close(int num);
void close_all();

} // namespace graphlib::pyplot
