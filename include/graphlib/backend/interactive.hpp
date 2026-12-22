#pragma once
// The interactive entry points. Implemented by the GLFW backend when built
// with GRAPHLIB_INTERACTIVE=ON; otherwise a stub throws a clear ValueError
// (deviation D5). The pyplot facade calls through here.
#include <vector>

namespace graphlib {

class Figure;

namespace backend {

/// Open a window per figure and block until all close (mirrors plt.show()). A
/// figure whose window the user closed stays closed. Keys: 'h' home, 's' save PNG, 'q' close. Drag
/// pans, scroll zooms at the cursor.
void show(const std::vector<Figure*>& figures);

/// Pump window events for `seconds` (mirrors plt.pause) — the animation
/// heartbeat. Returns false, without waiting further, once every window has been
/// closed; without any window it just sleeps.
bool pause(const std::vector<Figure*>& figures, double seconds);

/// Destroy the window of `figure`, if it has one. Must be called before the
/// Figure is destroyed (pyplot::close does); a no-op without a window. Inside
/// an event callback the window goes away once the event loop regains control.
void close(Figure* figure);

/// True when the library was built with GRAPHLIB_INTERACTIVE.
[[nodiscard]] bool interactive_available();

} // namespace backend
} // namespace graphlib
