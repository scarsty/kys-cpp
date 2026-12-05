set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)

file(STRINGS "${CURRENT_INSTALLED_DIR}/include/SDL3/SDL_version.h" sdl_version_defines
    REGEX "^#define SDL_(MAJOR|MINOR|MICRO)_VERSION[ \t]+[0-9]+$")
list(TRANSFORM sdl_version_defines REPLACE "^.*[ \t]([0-9]+)$" "\\1")
list(JOIN sdl_version_defines "." sdl_native_version)
if(NOT "${sdl_native_version}" STREQUAL "${VERSION}")
    message(FATAL_ERROR "SDL Android Java ${VERSION} requires native SDL ${VERSION}, found ${sdl_native_version}")
endif()

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO libsdl-org/SDL
    REF "release-${VERSION}"
    SHA512 91d24360f561e18ad194620300a32cf741ce026a34849cbd284b4e23cfa72ea50ed7a3fcc783e190751a16897623ae75bd52f492fcffc4865cf1c323a40432b5
    HEAD_REF main
)

file(INSTALL "${SOURCE_PATH}/android-project/app/src/main/java/org"
    DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}/java")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.txt")
