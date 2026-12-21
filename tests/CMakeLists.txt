include(FetchContent)
FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
)
FetchContent_MakeAvailable(Catch2)

add_executable(graphlib_tests
    image/pdf_golden.cpp
    image/png_golden.cpp
    image/stb_image_impl.cpp
    image/svg_golden.cpp
    unit/test_annotate.cpp
    unit/test_axes.cpp
    unit/test_backends.cpp
    unit/test_color.cpp
    unit/test_events_nav.cpp
    unit/test_colormaps.cpp
    unit/test_contour.cpp
    unit/test_dates.cpp
    unit/test_figure_oracle.cpp
    unit/test_fills_spans.cpp
    unit/test_imshow.cpp
    unit/test_layout.cpp
    unit/test_log_minor.cpp
    unit/test_mathtext.cpp
    unit/test_offset_formatter.cpp
    unit/test_patches_bar.cpp
    unit/test_path.cpp
    unit/test_path_simplify.cpp
    unit/test_plots.cpp
    unit/test_pyplot.cpp
    unit/test_rc.cpp
    unit/test_savefig.cpp
    unit/test_scatter_legend.cpp
    unit/test_text_metrics.cpp
    unit/test_ticker.cpp
    unit/test_transforms.cpp
)
target_link_libraries(graphlib_tests PRIVATE graphlib::graphlib Catch2::Catch2WithMain)
# fixtures/fixtures.inc is included relative to the tests dir; internal
# headers (text/font_manager.hpp) are white-box-tested from src/.
target_include_directories(graphlib_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_include_directories(graphlib_tests SYSTEM PRIVATE
    $<IF:$<BOOL:${GRAPHLIB_USE_SYSTEM_STB}>,${GRAPHLIB_STB_INCLUDE_DIR},${CMAKE_CURRENT_SOURCE_DIR}/../third_party/stb>)
set_source_files_properties(image/stb_image_impl.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
target_compile_definitions(graphlib_tests PRIVATE
    GRAPHLIB_TESTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(graphlib_tests PRIVATE /utf-8)
endif()

if(GRAPHLIB_INTERACTIVE)
    add_executable(interactive_smoke interactive/smoke.cpp)
    target_link_libraries(interactive_smoke PRIVATE graphlib::graphlib)
    add_test(NAME interactive_smoke COMMAND interactive_smoke)
endif()

# Regenerate golden baselines (review with `git diff` before committing!)
add_custom_target(update-baselines
    COMMAND ${CMAKE_COMMAND} -E env GRAPHLIB_UPDATE_BASELINES=1
            $<TARGET_FILE:graphlib_tests> "[golden]"
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    COMMENT "Regenerating golden baselines (svg, png, pdf)")

list(APPEND CMAKE_MODULE_PATH ${Catch2_SOURCE_DIR}/extras)
include(Catch)
# Two disjoint sets, so `ctest -R unit` / `-R image` select what they say; the
# labels (`-L unit` / `-L image`) do the same whatever the test names contain.
# (No space after the colon: CMake strips trailing blanks from -D values.)
# Goldens keep the word "golden" in their names: `ctest -R golden`.
catch_discover_tests(graphlib_tests
    TEST_SPEC "~[golden]~[png]~[pdf]"
    TEST_PREFIX "unit:"
    PROPERTIES LABELS unit)
catch_discover_tests(graphlib_tests
    TEST_SPEC "[golden],[png],[pdf]"
    TEST_PREFIX "image:"
    PROPERTIES LABELS image)
