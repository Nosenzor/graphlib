#pragma once
// Mirrors matplotlib.style: style sheets are rcParams overlays.
#include <string_view>
#include <vector>

namespace graphlib::style {

/// Apply a style sheet: 'default', 'ggplot', 'dark_background'.
/// A sheet overlays the current rcParams, so sheets and rc().set() calls
/// accumulate; only 'default' restores everything (mirrors plt.style.use).
/// Throws graphlib::KeyError on unknown names, changing nothing.
void use(std::string_view name);

/// Names accepted by use().
std::vector<std::string_view> available();

} // namespace graphlib::style
