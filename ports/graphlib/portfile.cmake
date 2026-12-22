vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO Nosenzor/graphlib
    REF v1.1.0
    SHA512 63ad391076a3177df6193cc2c98f4f8b80cb33f3f4e8ac589238d5d0d018abe9109dfb90ecd85f3e1eb0a93d40ede35290a7ddb43eab01d9eac531271e4f7901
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
