cmake_minimum_required(VERSION 3.16)
project(kys-wasm)

set(KYS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
include("${KYS_ROOT}/cmake/KysSources.cmake")
include("${KYS_ROOT}/cmake/KysDeterministicFloatingPoint.cmake")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WASM_DEPS_DIR)
    list(PREPEND CMAKE_PREFIX_PATH "${WASM_DEPS_DIR}")
    list(PREPEND CMAKE_FIND_ROOT_PATH "${WASM_DEPS_DIR}")
    set(SDL3_DIR "${WASM_DEPS_DIR}/share/sdl3")
    set(unordered_dense_DIR "${WASM_DEPS_DIR}/share/unordered_dense")
endif()

find_package(Boost CONFIG REQUIRED COMPONENTS cobalt)
find_package(unordered_dense CONFIG REQUIRED)
find_package(SndFile CONFIG REQUIRED)

kys_collect_all_game_sources(SRC_LIST "${KYS_ROOT}")

# Include directories
include_directories(
    ../src
    ../include
    ../mlcc
    ../others
    ${WASM_DEPS_DIR}/include
)

# Link directories for pre-built WASM deps (vcpkg or manual)
link_directories(${WASM_DEPS_DIR}/lib)

# Compile flags (SDL3 and zlib come from vcpkg, not Emscripten ports)
add_compile_options(
    -O3
    -DNDEBUG
    # Coroutine cancellation must unwind presentation and workflow scopes.
    -fexceptions
)

add_executable(kyschess ${SRC_LIST})
target_compile_definitions(kyschess PRIVATE BOOST_ASIO_DISABLE_THREADS)
kys_enable_deterministic_floating_point(kyschess)

# Link libraries: all from vcpkg wasm32-emscripten
target_link_libraries(kyschess
    Boost::cobalt
    unordered_dense::unordered_dense
    SDL3_mixer
    fluidsynth
    SndFile::sndfile
    SDL3_image
    webpdemux
    webpmux
    webp
    sharpyuv
    SDL3_ttf
    freetype
    plutosvg
    plutovg
    png
    brotlidec
    brotlicommon
    yaml-cpp
    zip
    bz2
    sqlite3
    marisa
    SDL3
    z
)
# Emscripten-specific link flags
set(EM_LINK_FLAGS
    "-O3"
    "-sASYNCIFY"
    "-sASYNCIFY_STACK_SIZE=262144"
    # Battle evaluation and image decoding need more than the default 64 KiB C++ stack.
    "-sSTACK_SIZE=1048576"
    "-sSTACK_OVERFLOW_CHECK=2"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=268435456"
    "-sFORCE_FILESYSTEM=1"
    "-lidbfs.js"
    "-sASYNCIFY_IMPORTS=__syscall_openat"
    "-sASSERTIONS=1"
    "-fexceptions"
    "-sEXCEPTION_STACK_TRACES=1"
    "--profiling-funcs"
    "--shell-file ${CMAKE_SOURCE_DIR}/shell.html"
    "-sEXPORTED_RUNTIME_METHODS=['ccall']"
)

# Join list into a space-separated string for link flags
list(JOIN EM_LINK_FLAGS " " EM_LINK_FLAGS_STR)
set_target_properties(kyschess PROPERTIES LINK_FLAGS "${EM_LINK_FLAGS_STR}")
set_target_properties(kyschess PROPERTIES LINK_DEPENDS "${CMAKE_SOURCE_DIR}/shell.html")

# Output .html so emscripten generates the .js and .wasm alongside it
set_target_properties(kyschess PROPERTIES SUFFIX ".html")

configure_file(wasm-loader.js wasm-loader.js COPYONLY)
