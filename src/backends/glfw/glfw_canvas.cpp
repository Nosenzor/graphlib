// GLFW interactive backend (GRAPHLIB_INTERACTIVE=ON). One window per figure;
// each frame is rendered by AggRenderer at framebuffer resolution (retina-
// aware) and blitted with glDrawPixels — deliberately loader-free legacy GL,
// fine for a pixel blit (ADR-0002).
//
// GLFW must run on the main thread (macOS requirement); graphlib is
// thread-confined anyway.
#define GL_SILENCE_DEPRECATION
#include <GLFW/glfw3.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <exception>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "graphlib/backend/agg.hpp"
#include "graphlib/backend/interactive.hpp"
#include "graphlib/errors.hpp"
#include "graphlib/figure.hpp"

namespace graphlib::backend {

struct FigureWindow {
    static bool& closed(Figure& figure) { return figure.window_closed_; }
};

namespace {

std::string key_name(int key, int mods) {
    std::string name;
    if ((mods & GLFW_MOD_CONTROL) != 0) {
        name += "ctrl+";
    }
    if ((mods & GLFW_MOD_ALT) != 0) {
        name += "alt+";
    }
    switch (key) { // the specials mpl names; printables via glfwGetKeyName
    case GLFW_KEY_LEFT_SHIFT:
    case GLFW_KEY_RIGHT_SHIFT:
        return "shift";
    case GLFW_KEY_LEFT_CONTROL:
    case GLFW_KEY_RIGHT_CONTROL:
        return "control";
    case GLFW_KEY_LEFT_ALT:
    case GLFW_KEY_RIGHT_ALT:
        return "alt";
    case GLFW_KEY_LEFT:
        return name + "left";
    case GLFW_KEY_RIGHT:
        return name + "right";
    case GLFW_KEY_UP:
        return name + "up";
    case GLFW_KEY_DOWN:
        return name + "down";
    case GLFW_KEY_ESCAPE:
        return name + "escape";
    case GLFW_KEY_ENTER:
        return name + "enter";
    case GLFW_KEY_SPACE:
        return name + " ";
    default:
        break;
    }
    const char* printable = glfwGetKeyName(key, 0);
    std::string text = printable != nullptr ? printable : "";
    if ((mods & GLFW_MOD_SHIFT) != 0 && text.size() == 1) { // shift+a is "A" in mpl
        text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    }
    return name + text;
}

// An exception must not unwind through GLFW's C frames: callbacks park it here
// and the event loop rethrows it.
std::exception_ptr callback_error;

class Canvas {
public:
    explicit Canvas(Figure& figure) : figure_(&figure) {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2); // legacy blit path
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
        const int w = static_cast<int>(std::lround(figure.figsize[0] * figure.dpi));
        const int h = static_cast<int>(std::lround(figure.figsize[1] * figure.dpi));
        window_ = glfwCreateWindow(w, h, "graphlib", nullptr, nullptr);
        if (window_ == nullptr) {
            throw Error("interactive: glfwCreateWindow failed (no display?)");
        }
        glfwSetWindowUserPointer(window_, this);
        glfwSetCursorPosCallback(window_, [](GLFWwindow* win, double x, double y) {
            dispatch(win, [&](Canvas& c) { c.on_cursor(x, y); });
        });
        glfwSetMouseButtonCallback(window_, [](GLFWwindow* win, int button, int action, int) {
            dispatch(win, [&](Canvas& c) { c.on_button(button, action); });
        });
        glfwSetScrollCallback(window_, [](GLFWwindow* win, double, double yoff) {
            dispatch(win, [&](Canvas& c) { c.on_scroll(yoff); });
        });
        glfwSetKeyCallback(window_, [](GLFWwindow* win, int key, int, int action, int mods) {
            if (action == GLFW_PRESS) {
                dispatch(win, [&](Canvas& c) { c.on_key(key, mods); });
            }
        });
        glfwSetFramebufferSizeCallback(window_, [](GLFWwindow* win, int fbw, int fbh) {
            dispatch(win, [&](Canvas& c) { c.on_resize(fbw, fbh); });
        });
        glfwSetWindowCloseCallback(
            window_, [](GLFWwindow* win) { dispatch(win, [](Canvas& c) { c.on_close(); }); });
        for (const auto& ax : figure.axes()) {
            ax->save_home(); // 'h' returns here
        }
    }

    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    ~Canvas() {
        if (window_ != nullptr) {
            glfwDestroyWindow(window_);
        }
    }

    [[nodiscard]] bool open() const {
        return window_ != nullptr && glfwWindowShouldClose(window_) == 0;
    }
    void mark_dirty() { dirty_ = true; }
    /// The figure is going away while its window cannot be destroyed yet.
    void detach() {
        figure_ = nullptr;
        nav_axes_ = nullptr;
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    }

    void render_if_dirty() {
        if (figure_ == nullptr || !open() || !dirty_) {
            return;
        }
        dirty_ = false;
        glfwMakeContextCurrent(window_);
        int fbw = 0;
        int fbh = 0;
        glfwGetFramebufferSize(window_, &fbw, &fbh);
        if (fbw <= 0 || fbh <= 0) {
            return;
        }
        // Retina: render at framebuffer resolution with proportionally scaled
        // dpi so points map to the same physical size.
        int ww = 0;
        int wh = 0;
        glfwGetWindowSize(window_, &ww, &wh);
        const double scale = ww > 0 ? static_cast<double>(fbw) / ww : 1.0;
        AggRenderer renderer(fbw, fbh, figure_->dpi * scale);
        figure_->draw(renderer);

        glViewport(0, 0, fbw, fbh);
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        // AGG buffer rows are top-down; flip with a negative pixel zoom.
        glRasterPos2f(-1.0F, 1.0F);
        glPixelZoom(1.0F, -1.0F);
        glDrawPixels(fbw, fbh, GL_RGBA, GL_UNSIGNED_BYTE, renderer.buffer().data());
        glfwSwapBuffers(window_);

        Event ev;
        ev.name = std::string(event_names::draw);
        figure_->process_event(ev, {static_cast<double>(fbw), static_cast<double>(fbh)});
    }

private:
    /// Run a callback for the window's canvas, unless its figure is gone.
    template <class Fn> static void dispatch(GLFWwindow* win, Fn&& fn) {
        Canvas& canvas = *static_cast<Canvas*>(glfwGetWindowUserPointer(win));
        if (canvas.figure_ == nullptr) {
            return;
        }
        try {
            fn(canvas);
        } catch (...) {
            callback_error = std::current_exception();
        }
    }

    [[nodiscard]] Size fb_size() const {
        int fbw = 0;
        int fbh = 0;
        glfwGetFramebufferSize(window_, &fbw, &fbh);
        return {static_cast<double>(fbw), static_cast<double>(fbh)};
    }

    /// Cursor in display coords: framebuffer pixels, origin bottom-left (mpl).
    [[nodiscard]] Point cursor_display(double x, double y) const {
        int ww = 0;
        int wh = 0;
        glfwGetWindowSize(window_, &ww, &wh);
        const Size fb = fb_size();
        const double scale = ww > 0 ? fb.width / ww : 1.0;
        return {x * scale, fb.height - y * scale};
    }

    Axes* axes_at(Point display) const {
        const Size fb = fb_size();
        for (auto it = figure_->axes().rbegin(); it != figure_->axes().rend(); ++it) {
            if ((*it)->bbox_pixels(fb).contains(display)) {
                return it->get();
            }
        }
        return nullptr;
    }

    void on_cursor(double x, double y) {
        const Point pos = cursor_display(x, y);
        const auto& axes = figure_->axes(); // a handler may have cleared the figure
        const bool alive = std::any_of(axes.begin(), axes.end(),
                                       [&](const auto& ax) { return ax.get() == nav_axes_; });
        if (dragging_ && alive) {
            nav_axes_->pan(pos.x - last_.x, pos.y - last_.y, fb_size());
            mark_dirty();
        }
        last_ = pos;
        Event ev;
        ev.name = std::string(event_names::motion_notify);
        ev.x = pos.x;
        ev.y = pos.y;
        figure_->process_event(ev, fb_size());
    }

    void on_button(int button, int action) {
        Event ev;
        ev.name = std::string(action == GLFW_PRESS ? event_names::button_press
                                                   : event_names::button_release);
        ev.x = last_.x;
        ev.y = last_.y;
        ev.button = button == GLFW_MOUSE_BUTTON_LEFT     ? 1
                    : button == GLFW_MOUSE_BUTTON_MIDDLE ? 2
                                                         : 3; // mpl numbering
        if (button == GLFW_MOUSE_BUTTON_LEFT) {
            dragging_ = action == GLFW_PRESS;
            nav_axes_ = dragging_ ? axes_at(last_) : nullptr;
        }
        figure_->process_event(ev, fb_size());
    }

    void on_scroll(double yoff) {
        if (Axes* ax = axes_at(last_)) {
            ax->zoom_at(std::pow(1.2, yoff), last_, fb_size()); // zoom at the cursor
            mark_dirty();
        }
        Event ev;
        ev.name = std::string(event_names::scroll);
        ev.x = last_.x;
        ev.y = last_.y;
        ev.step = yoff;
        figure_->process_event(ev, fb_size());
    }

    void on_key(int key, int mods) {
        // mpl-style keymap: 'h' home, 's' save, 'q' close.
        if (key == GLFW_KEY_H) {
            for (const auto& ax : figure_->axes()) {
                ax->restore_home();
            }
            mark_dirty();
        } else if (key == GLFW_KEY_S) {
            figure_->savefig("graphlib_figure.png");
        } else if (key == GLFW_KEY_Q) {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
        Event ev;
        ev.name = std::string(event_names::key_press);
        ev.key = key_name(key, mods);
        ev.x = last_.x;
        ev.y = last_.y;
        figure_->process_event(ev, fb_size());
        if (key == GLFW_KEY_Q && figure_ != nullptr) {
            on_close(); // glfwSetWindowShouldClose does not call the callback
        }
    }

    void on_resize(int fbw, int fbh) {
        // FigureManager.resize -> set_size_inches: tick density and savefig follow
        // the window. A minimized one reports 0 x 0.
        int ww = 0;
        int wh = 0;
        glfwGetWindowSize(window_, &ww, &wh);
        if (ww > 0 && wh > 0) {
            figure_->figsize = {ww / figure_->dpi, wh / figure_->dpi};
        }
        mark_dirty();
        render_if_dirty(); // live relayout while dragging the window edge
        if (figure_ == nullptr) {
            return; // closed by its draw_event handler
        }
        Event ev;
        ev.name = std::string(event_names::resize);
        ev.width = fbw;
        ev.height = fbh;
        figure_->process_event(ev, {static_cast<double>(fbw), static_cast<double>(fbh)});
    }

    void on_close() {
        Event ev;
        ev.name = std::string(event_names::close);
        figure_->process_event(ev, fb_size());
    }

    Figure* figure_; // null once detached
    GLFWwindow* window_ = nullptr;
    bool dirty_ = true;
    bool dragging_ = false;
    Point last_{};
    Axes* nav_axes_ = nullptr;
};

// Global canvas registry: pause() must find the windows show()/pause created.
std::map<Figure*, std::unique_ptr<Canvas>>& canvases() {
    static std::map<Figure*, std::unique_ptr<Canvas>> map;
    return map;
}

// True while render_all_and_poll runs: event handlers may close figures then,
// but glfwDestroyWindow must not be called from a callback. Such windows wait in
// closing() for the end of the outermost loop iteration.
bool in_event_loop = false;
std::vector<std::unique_ptr<Canvas>>& closing() {
    static std::vector<std::unique_ptr<Canvas>> list;
    return list;
}

void remove_canvas(Figure* figure) {
    const auto it = canvases().find(figure);
    if (it == canvases().end()) {
        return;
    }
    if (in_event_loop) {
        it->second->detach();
        closing().push_back(std::move(it->second));
    }
    canvases().erase(it);
}

std::vector<Figure*> canvas_figures() {
    std::vector<Figure*> out;
    for (const auto& [fig, canvas] : canvases()) {
        out.push_back(fig);
    }
    return out;
}

void ensure_glfw() {
    static bool initialized = false;
    if (!initialized) {
        if (glfwInit() == GLFW_FALSE) {
            throw Error("interactive: glfwInit failed (no display available?)");
        }
        initialized = true;
    }
}

/// Afterwards canvases() holds exactly `figures`, less those whose window the
/// user closed: mpl destroys such figures, so they do not come back.
void ensure_canvases(const std::vector<Figure*>& figures) {
    for (Figure* fig : canvas_figures()) {
        if (std::find(figures.begin(), figures.end(), fig) == figures.end()) {
            remove_canvas(fig);
        }
    }
    for (Figure* fig : figures) {
        if (!FigureWindow::closed(*fig) && canvases().find(fig) == canvases().end()) {
            ensure_glfw();
            canvases().emplace(fig, std::make_unique<Canvas>(*fig));
        }
    }
}

void prune_closed() {
    for (Figure* fig : canvas_figures()) {
        if (!canvases().at(fig)->open()) {
            FigureWindow::closed(*fig) = true;
            remove_canvas(fig);
        }
    }
}

bool render_all_and_poll(double wait_seconds) {
    struct LoopScope {
        bool outer = std::exchange(in_event_loop, true);
        ~LoopScope() {
            in_event_loop = outer;
            if (!outer) {
                closing().clear();
            }
        }
    } scope;
    for (Figure* fig : canvas_figures()) { // draw_event handlers may close figures
        const auto it = canvases().find(fig);
        if (it != canvases().end()) {
            it->second->render_if_dirty();
        }
    }
    if (canvases().empty()) {
        return false; // nothing left to wait for
    }
    if (wait_seconds > 0) {
        glfwWaitEventsTimeout(wait_seconds);
    } else {
        glfwWaitEvents();
    }
    prune_closed();
    if (callback_error) {
        std::rethrow_exception(std::exchange(callback_error, nullptr));
    }
    return !canvases().empty();
}

} // namespace

void show(const std::vector<Figure*>& figures) {
    ensure_canvases(figures);
    while (render_all_and_poll(0.0)) {
    }
}

bool pause(const std::vector<Figure*>& figures, double seconds) {
    using Clock = std::chrono::steady_clock;
    using Seconds = std::chrono::duration<double>;
    const Seconds interval{std::max(1e-3, seconds)};
    ensure_canvases(figures);
    if (canvases().empty()) { // pyplot.pause without a figure: time.sleep
        std::this_thread::sleep_for(interval);
        return false;
    }
    for (auto& [fig, canvas] : canvases()) {
        canvas->mark_dirty(); // animation frames redraw unconditionally
    }
    // Events wake the wait up early; the pause still lasts `seconds`.
    const auto start = Clock::now();
    for (;;) {
        const double left = (interval - Seconds(Clock::now() - start)).count();
        if (left <= 0.0) {
            return true;
        }
        if (!render_all_and_poll(left)) {
            return false;
        }
    }
}

void close(Figure* figure) {
    remove_canvas(figure);
}

bool interactive_available() {
    return true;
}

} // namespace graphlib::backend
