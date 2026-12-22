vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Nosenzor/graphlib
    REF v1.1.1
    SHA512 745dfe9dbf3ab260bb0a3d5df807ddb3ea595f224fb395326bc79c483b7d788c5ca426953c11ea2d67a5848d8320b0f9682cae15ab6bbe0e88909cbce45119e0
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
