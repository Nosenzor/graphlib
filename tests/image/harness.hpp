#pragma once
// Shared plumbing of the image tests (image-tests skill): where baselines and
// failure dumps live, when baselines may be rewritten, and the byte-exact
// comparison used by the SVG and PDF goldens. PNG comparison (RMS) is in
// png_golden.cpp.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace graphlib::test {

/// True when this run rewrites baselines instead of comparing against them.
/// Only GRAPHLIB_UPDATE_BASELINES=1 counts: any other value ("0", "", "false")
/// compares as usual, so a leaked variable cannot turn every golden into a pass.
/// Fails the test when CI is set, because CI must never bless its own output.
inline bool update_mode() {
    const char* update = std::getenv("GRAPHLIB_UPDATE_BASELINES");
    if (update == nullptr || std::string_view(update) != "1") {
        return false;
    }
    const char* ci = std::getenv("CI");
    if (ci != nullptr && *ci != '\0') {
        FAIL("GRAPHLIB_UPDATE_BASELINES=1 is refused while CI is set (CI=" << ci << ")");
    }
    return true;
}

/// tests/image/baselines/<format>/<name>.<format>
inline std::filesystem::path baseline_path(const std::string& name, const std::string& format) {
    return std::filesystem::path(GRAPHLIB_TESTS_DIR) / "image" / "baselines" / format /
           (name + "." + format);
}

/// image_failures/<name>/, relative to the working directory (CTest runs the
/// tests in build/<preset>/tests).
inline std::filesystem::path failure_dir(const std::string& name) {
    return std::filesystem::path("image_failures") / name;
}

[[noreturn]] inline void fail_missing_baseline(const std::filesystem::path& baseline) {
    FAIL("missing baseline " << baseline.string()
                             << " — run: cmake --build --preset dev --target update-baselines");
    std::abort(); // unreachable: FAIL throws, but is not declared [[noreturn]]
}

inline void write_bytes(const std::filesystem::path& file, const std::string& bytes) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << bytes;
}

/// Compares `got` byte for byte against the committed baseline. On a mismatch,
/// writes got.<format> and expected.<format> to failure_dir(name) and fails.
inline void check_bytes(const std::string& name, const std::string& format,
                        const std::string& got) {
    const std::filesystem::path baseline = baseline_path(name, format);
    if (update_mode()) {
        write_bytes(baseline, got);
        WARN("baseline updated: " << baseline.string());
        return;
    }
    std::ifstream in(baseline, std::ios::binary);
    if (!in) {
        fail_missing_baseline(baseline);
    }
    std::stringstream expected;
    expected << in.rdbuf();
    if (got != expected.str()) {
        const std::filesystem::path dir = failure_dir(name);
        write_bytes(dir / ("got." + format), got);
        write_bytes(dir / ("expected." + format), expected.str());
        FAIL(format << " mismatch for '" << name << "' — inspect "
                    << std::filesystem::absolute(dir).string());
    }
    SUCCEED();
}

} // namespace graphlib::test
