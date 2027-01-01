cmake_minimum_required(VERSION 3.20)
project(kys_web LANGUAGES C CXX)

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "Configure with emcmake cmake")
endif()

set(WASM_DEPS_DIR "" CACHE PATH "Installed wasm32-emscripten dependency prefix")
set(GAME_DIR "" CACHE PATH "KYS data directory containing config/kysmod.ini")
if(NOT EXISTS "${GAME_DIR}/config/kysmod.ini")
    message(FATAL_ERROR "Set GAME_DIR to an individual game's data directory")
endif()
list(PREPEND CMAKE_FIND_ROOT_PATH "${WASM_DEPS_DIR}")
list(PREPEND CMAKE_PREFIX_PATH "${WASM_DEPS_DIR}")
find_package(SndFile CONFIG REQUIRED)

add_subdirectory(../kys-map-effects kys-map-effects)
target_include_directories(kys_map_effects PRIVATE "${WASM_DEPS_DIR}/include")

file(GLOB sources CONFIGURE_DEPENDS ../src/*.cpp)
add_executable(kys ${sources}
    ../cifa/Cifa.cpp ../mlcc/strfunc.cpp ../mlcc/filefunc.cpp ../mlcc/PotConv.cpp
    ../mlcc/SimpleCC.cpp ../mlcc/SQLite3Wrapper.cpp ../mlcc/ZipFile2.cpp ../others/Hanz2Piny.cpp)
target_compile_features(kys PRIVATE cxx_std_23)
target_compile_options(kys PRIVATE -fexceptions -Werror=unused-result)
target_include_directories(kys PRIVATE ../src ../cifa ../mlcc ../others "${WASM_DEPS_DIR}/include")
target_link_directories(kys PRIVATE "${WASM_DEPS_DIR}/lib")
target_link_libraries(kys PRIVATE kys::map_effects SDL3_mixer fluidsynth SndFile::sndfile SDL3_image
    webpdemux webpmux webp sharpyuv SDL3_ttf freetype plutosvg plutovg png
    brotlidec brotlicommon bz2 yaml-cpp sqlite3 SDL3 z)

set(site "${CMAKE_CURRENT_BINARY_DIR}/site")
file(MAKE_DIRECTORY "${site}")
set_target_properties(kys PROPERTIES SUFFIX ".html" RUNTIME_OUTPUT_DIRECTORY "${site}")
get_filename_component(game_name "${GAME_DIR}" NAME)
set(KYS_SAVE_ID "${game_name}" CACHE STRING "Stable IndexedDB namespace for this edition")
if(NOT KYS_SAVE_ID MATCHES "^[A-Za-z0-9_-]+$")
    message(FATAL_ERROR "Choose a KYS_SAVE_ID containing ASCII letters, digits, underscores or hyphens")
endif()
configure_file(shell.html "${CMAKE_CURRENT_BINARY_DIR}/shell.html" @ONLY)
# Preserve the nested RunNode and Cifa call stacks across browser frame waits.
target_link_options(kys PRIVATE -fexceptions -sASYNCIFY -sASYNCIFY_STACK_SIZE=262144
    -sSTACK_SIZE=1048576 -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=134217728
    -sCASE_INSENSITIVE_FS=1 -sEXIT_RUNTIME=1 -sFORCE_FILESYSTEM=1 -sASYNCIFY_IMPORTS=__syscall_openat
    -lidbfs.js -sEXPORTED_RUNTIME_METHODS=FS,IDBFS,addRunDependency,removeRunDependency,UTF8ToString,stringToNewUTF8
    "--pre-js" "${CMAKE_CURRENT_SOURCE_DIR}/game_assets.js"
    "--shell-file" "${CMAKE_CURRENT_BINARY_DIR}/shell.html")
set_property(TARGET kys APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_BINARY_DIR}/shell.html" "${CMAKE_CURRENT_SOURCE_DIR}/game_assets.js")

# Keep data packaging independent of C++ relinks and track edits to loose game files.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(GLOB_RECURSE assets CONFIGURE_DEPENDS LIST_DIRECTORIES false "${GAME_DIR}/*")
add_custom_command(OUTPUT "${site}/assets/manifest.json"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/package_assets.py" "${GAME_DIR}" "${site}/assets"
    DEPENDS ${assets} "${CMAKE_CURRENT_SOURCE_DIR}/package_assets.py" "${CMAKE_CURRENT_BINARY_DIR}/asset-directory.txt"
    VERBATIM)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/asset-directory.txt" CONTENT "${GAME_DIR}\n${assets}\n")
add_custom_target(game_data
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/package_assets.py" "${GAME_DIR}" "${site}/assets" --ensure
    DEPENDS "${site}/assets/manifest.json"
    VERBATIM)
add_dependencies(kys game_data)
