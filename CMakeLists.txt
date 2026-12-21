cmake_minimum_required(VERSION 3.24)

project(graphlib
    VERSION 1.0.1
    DESCRIPTION "A modern C++ plotting library that mimics matplotlib"
    HOMEPAGE_URL "https://github.com/Nosenzor/graphlib"
    LANGUAGES CXX)

option(GRAPHLIB_BUILD_TESTS "Build graphlib tests" ${PROJECT_IS_TOP_LEVEL})
option(GRAPHLIB_BUILD_EXAMPLES "Build graphlib examples" ${PROJECT_IS_TOP_LEVEL})
option(GRAPHLIB_WERROR "Treat warnings as errors (CI)" OFF)
option(GRAPHLIB_INTERACTIVE "Build the GLFW window backend (fetches GLFW)" OFF)
option(GRAPHLIB_BUILD_BENCHMARKS "Build Google Benchmark suite (dev-only)" OFF)
option(GRAPHLIB_INSTALL "Generate install/export rules" ${PROJECT_IS_TOP_LEVEL})
# Package managers forbid vendored dependencies (vcpkg maintainer guide). OFF keeps
# the pinned third_party/stb copy, which is what the golden baselines are generated
# against; ON resolves stb externally (the vcpkg port sets it).
option(GRAPHLIB_USE_SYSTEM_STB "Resolve stb headers externally instead of third_party/stb" OFF)

# Project-wide baseline (also applies to FetchContent deps like Catch2, so
# their ABI matches ours — e.g. string_view stringification).
# GNUInstallDirs must come before the target's $<INSTALL_INTERFACE:...> uses
# CMAKE_INSTALL_INCLUDEDIR — a fresh single-pass configure otherwise exports
# an empty include dir (caught by the packaging CI job).
include(GNUInstallDirs)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Vendored AGG 2.4 (matplotlib's patched copy — third_party/README.md).
# Exactly the translation units matplotlib compiles; warnings suppressed
# (tier-1 vendored code is never edited, so its warnings are not actionable).
set(GRAPHLIB_AGG_SOURCES
    third_party/agg/src/agg_bezier_arc.cpp
    third_party/agg/src/agg_curves.cpp
    third_party/agg/src/agg_image_filters.cpp
    third_party/agg/src/agg_trans_affine.cpp
    third_party/agg/src/agg_vcgen_contour.cpp
    third_party/agg/src/agg_vcgen_dash.cpp
    third_party/agg/src/agg_vcgen_stroke.cpp
    third_party/agg/src/agg_vpgen_segmentator.cpp
)
set_source_files_properties(${GRAPHLIB_AGG_SOURCES} PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
# GCC's -Wmaybe-uninitialized is a middle-end warning that escapes -isystem
# suppression when AGG header templates inline at -O3 (false positive in
# agg_curves.h). Vendored code is never edited — suppress in the including TU.
set_source_files_properties(src/backends/agg/agg_renderer.cpp PROPERTIES
    COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU>:-Wno-maybe-uninitialized>")

# Embedded DejaVu fonts (build-time generation; no runtime file lookups).
include(cmake/EmbedResource.cmake)
graphlib_embed_resource("${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/DejaVuSans.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/dejavu_sans.cpp" graphlib_font_dejavu_sans)
graphlib_embed_resource("${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/DejaVuSans-Oblique.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/dejavu_sans_oblique.cpp"
    graphlib_font_dejavu_sans_oblique)
graphlib_embed_resource("${CMAKE_CURRENT_SOURCE_DIR}/third_party/fonts/DejaVuSans-Bold.ttf"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/dejavu_sans_bold.cpp"
    graphlib_font_dejavu_sans_bold)

add_library(graphlib STATIC
    ${GRAPHLIB_AGG_SOURCES}
    "${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/dejavu_sans.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/dejavu_sans_bold.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/fonts/dejavu_sans_oblique.cpp"
    src/backends/agg/agg_renderer.cpp
    src/backends/pdf/pdf_renderer.cpp
    src/backends/svg/svg_renderer.cpp
    src/core/axes.cpp
    src/core/axes_limits.cpp
    src/core/axes_layout.cpp
    src/core/axis.cpp
    src/core/collections.cpp
    src/core/color.cpp
    src/core/colormaps.cpp
    src/core/contour.cpp
    src/core/annotate.cpp
    src/core/dates.cpp
    src/core/events.cpp
    src/core/figure.cpp
    src/core/legend.cpp
    src/core/graphics_context.cpp
    src/core/gridspec.cpp
    src/core/image.cpp
    src/core/lines.cpp
    src/core/markers.cpp
    src/core/patches.cpp
    src/core/path.cpp
    src/core/path_converters.cpp
    src/core/path_simplify.cpp
    src/core/pyplot.cpp
    src/core/rc.cpp
    src/core/renderer.cpp
    src/core/text.cpp
    src/core/ticker.cpp
    src/core/transforms.cpp
    src/text/font_manager.cpp
    src/text/mathtext.cpp
    src/text/stb_impl.cpp
    src/text/text_layout.cpp
)
set_source_files_properties(src/text/stb_impl.cpp PROPERTIES
    COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/w,-w>")
add_library(graphlib::graphlib ALIAS graphlib)

# Interactive backend: GLFW window + legacy-GL blit (dependency tier 2 —
# optional, OFF by default; ADR-0002).
if(GRAPHLIB_INTERACTIVE)
    include(FetchContent)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(glfw
        GIT_REPOSITORY https://github.com/glfw/glfw.git
        GIT_TAG 3.4)
    FetchContent_MakeAvailable(glfw)
    find_package(OpenGL REQUIRED)
    target_sources(graphlib PRIVATE src/backends/glfw/glfw_canvas.cpp)
    target_link_libraries(graphlib PRIVATE glfw OpenGL::GL)
else()
    target_sources(graphlib PRIVATE src/backends/glfw/show_stub.cpp)
endif()

target_compile_features(graphlib PUBLIC cxx_std_20)
set_target_properties(graphlib PROPERTIES CXX_EXTENSIONS OFF)

configure_file(cmake/version.hpp.in generated/graphlib/version.hpp @ONLY)
target_include_directories(graphlib PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
# Vendored headers stay an implementation detail (ground rule: backends never
# leak); SYSTEM keeps our warning flags away from them.
target_include_directories(graphlib SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/agg/include)
if(GRAPHLIB_USE_SYSTEM_STB)
    # External stb is a rolling snapshot while third_party/stb is pinned, and
    # stb_truetype glyph outlines drive the golden baselines byte for byte — the
    # "vcpkg port" CI job runs the image tests in this mode to catch drift.
    find_path(GRAPHLIB_STB_INCLUDE_DIR "stb_truetype.h" REQUIRED)
    target_include_directories(graphlib SYSTEM PRIVATE ${GRAPHLIB_STB_INCLUDE_DIR})
else()
    target_include_directories(graphlib SYSTEM PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb)
endif()
# Internal headers (src/text/..., src/core/fmt.hpp) — never installed.
target_include_directories(graphlib PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(MSVC)
    target_compile_options(graphlib PRIVATE /W4 /permissive- /utf-8)
    if(GRAPHLIB_WERROR)
        target_compile_options(graphlib PRIVATE /WX)
    endif()
else()
    target_compile_options(graphlib PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
    # Determinism: compilers fuse a*b+c into one rounding by default where the
    # target has FMA (arm64), and an ulp can move a value to the next color.
    target_compile_options(graphlib PRIVATE -ffp-contract=off)
    if(GRAPHLIB_WERROR)
        target_compile_options(graphlib PRIVATE -Werror)
    endif()
endif()

# Install & export: `find_package(graphlib)` -> graphlib::graphlib
# (v1.0 packaging; see README "Build & play"). Interactive builds link a
# FetchContent GLFW that is not in the export set, so they are not
# installable packages — build with GRAPHLIB_INTERACTIVE=OFF to install.
if(GRAPHLIB_INSTALL AND GRAPHLIB_INTERACTIVE)
    message(STATUS "graphlib: install/export skipped (GRAPHLIB_INTERACTIVE=ON)")
endif()
if(GRAPHLIB_INSTALL AND NOT GRAPHLIB_INTERACTIVE)
    include(CMakePackageConfigHelpers)
    install(TARGETS graphlib EXPORT graphlibTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(DIRECTORY include/graphlib DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/graphlib/version.hpp"
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/graphlib)
    install(EXPORT graphlibTargets NAMESPACE graphlib::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/graphlib)
    configure_package_config_file(cmake/graphlibConfig.cmake.in
        "${CMAKE_CURRENT_BINARY_DIR}/graphlibConfig.cmake"
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/graphlib)
    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/graphlibConfigVersion.cmake"
        COMPATIBILITY SameMajorVersion)
    install(FILES
        "${CMAKE_CURRENT_BINARY_DIR}/graphlibConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/graphlibConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/graphlib)
    install(FILES LICENSE README.md
        DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/graphlib)

    set(CPACK_PACKAGE_NAME graphlib)
    set(CPACK_PACKAGE_VENDOR "graphlib contributors")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "${PROJECT_DESCRIPTION}")
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
    set(CPACK_GENERATOR "TGZ;ZIP")
    set(CPACK_SOURCE_GENERATOR "TGZ")
    # Local state, CI/agent tooling and stray example output stay out of the
    # source package; the last pattern matches images in the repository root only.
    string(REGEX REPLACE "([][+.*()^$?|\\])" "\\\\\\1" root_regex "${CMAKE_CURRENT_SOURCE_DIR}")
    set(CPACK_SOURCE_IGNORE_FILES
        "/build/" "/cmake-build-[^/]*/" "/image_failures/" "/__pycache__/"
        "/\\.git/" "/\\.github/" "/\\.claude/" "/\\.agents/" "/\\.omc/" "/\\.idea/" "/\\.vscode/"
        "^${root_regex}/[^/]*\\.(svg|png|pdf)$")
    include(CPack)
endif()

if(GRAPHLIB_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(GRAPHLIB_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(GRAPHLIB_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()

# Docs site: static pages + generated gallery + Doxygen API reference,
# assembled into build/<preset>/docs/site by one command:
#   cmake --build --preset <p> --target docs
# Top-level builds only: a parent project may well have its own `docs` target.
if(PROJECT_IS_TOP_LEVEL)
    find_package(Doxygen QUIET)
    set(GRAPHLIB_DOCS_OUT "${CMAKE_CURRENT_BINARY_DIR}/docs/site")
    configure_file(docs/Doxyfile.in "${CMAKE_CURRENT_BINARY_DIR}/docs/Doxyfile" @ONLY)
    add_custom_target(docs
        COMMAND ${CMAKE_COMMAND} -E make_directory "${GRAPHLIB_DOCS_OUT}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/docs/site" "${GRAPHLIB_DOCS_OUT}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/docs/gallery" "${GRAPHLIB_DOCS_OUT}/gallery"
        COMMAND ${CMAKE_COMMAND}
                -DGALLERY_DIR=${CMAKE_CURRENT_SOURCE_DIR}/docs/gallery
                -DEXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
                -DOUT_HTML=${GRAPHLIB_DOCS_OUT}/gallery.html
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MakeGallery.cmake"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/docs/conformance/mpl"
                "${GRAPHLIB_DOCS_OUT}/conformance"
        COMMAND ${CMAKE_COMMAND}
                -DGALLERY_DIR=${CMAKE_CURRENT_SOURCE_DIR}/docs/gallery
                -DMPL_DIR=${CMAKE_CURRENT_SOURCE_DIR}/docs/conformance/mpl
                -DOUT_HTML=${GRAPHLIB_DOCS_OUT}/conformance.html
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/MakeConformance.cmake"
        COMMAND $<IF:$<BOOL:${DOXYGEN_FOUND}>,${DOXYGEN_EXECUTABLE},${CMAKE_COMMAND}>
                $<IF:$<BOOL:${DOXYGEN_FOUND}>,${CMAKE_CURRENT_BINARY_DIR}/docs/Doxyfile,-E>
                $<$<NOT:$<BOOL:${DOXYGEN_FOUND}>>:echo>
                $<$<NOT:$<BOOL:${DOXYGEN_FOUND}>>:"doxygen not found - API reference skipped">
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/docs"
        COMMENT "Assembling docs site -> ${GRAPHLIB_DOCS_OUT}"
        VERBATIM)
endif()
