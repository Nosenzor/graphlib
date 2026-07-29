vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Nosenzor/graphlib
    REF v1.0.1
    SHA512 9fccd712245b56ac15808bed1851442add0f6772a139ffb0fb01166a831f78946172e2bae4454a12ff55d8c3511ca55ac8d35af1b57762a4069f72369e0e8bed
    HEAD_REF main
)

# add_library(graphlib STATIC) is deliberate: the public API passes std::span,
# std::string and exceptions across the boundary, and no symbols are exported.
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DGRAPHLIB_BUILD_TESTS=OFF
        -DGRAPHLIB_BUILD_EXAMPLES=OFF
        -DGRAPHLIB_INSTALL=ON
        -DGRAPHLIB_USE_SYSTEM_STB=ON
)

vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/graphlib)
vcpkg_copy_pdbs()

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include"
                    "${CURRENT_PACKAGES_DIR}/debug/share")

file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage"
     DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")

# AGG is compiled into the library and the DejaVu faces are embedded as byte
# arrays, so both licenses ship with the package.
vcpkg_install_copyright(
    COMMENT "graphlib itself is MIT. It compiles in Anti-Grain Geometry 2.4 and embeds the DejaVu fonts; their licenses follow."
    FILE_LIST
        "${SOURCE_PATH}/LICENSE"
        "${SOURCE_PATH}/third_party/agg/copying"
        "${SOURCE_PATH}/third_party/fonts/LICENSE"
)
