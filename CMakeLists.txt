# ─────────────────────────────────────────────────────────────────────────────
# CMakeLists.txt — top-level build script for cppSlicer
#
# CMake is a "meta-build system": it generates the actual build files
# (Makefiles, Ninja files, Xcode projects, etc.) from this description.
# You never edit Makefiles by hand; you edit CMakeLists.txt.
#
# Typical workflow:
#   cmake -B build                  ← configure (generate build files into build/)
#   cmake --build build --parallel  ← compile & link
# ─────────────────────────────────────────────────────────────────────────────

# Minimum CMake version required.  3.21 gives us:
#   - FetchContent improvements
#   - qt_standard_project_setup() support
cmake_minimum_required(VERSION 3.21)

# Declare the project.
#   VERSION  — sets PROJECT_VERSION_MAJOR/MINOR/PATCH variables automatically
#   LANGUAGES CXX — tells CMake we only use C++ (skips C compiler detection)
project(cppSlicer VERSION 1.0.0 LANGUAGES CXX)

# ── C++ standard ─────────────────────────────────────────────────────────────
# C++17 gives us: std::optional, structured bindings, if-constexpr,
# std::filesystem, and guaranteed copy-elision — all useful here.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)   # error if compiler can't do C++17
set(CMAKE_CXX_EXTENSIONS OFF)          # use -std=c++17 not -std=gnu++17

# ── Qt6 ───────────────────────────────────────────────────────────────────────
# On Homebrew (Apple Silicon) Qt is installed under /opt/homebrew.
# CMAKE_PREFIX_PATH tells find_package() where to look for package config files
# (e.g. /opt/homebrew/lib/cmake/Qt6/Qt6Config.cmake).
list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew")

# find_package locates Qt6 and imports its CMake targets (Qt6::Core, etc.).
#   REQUIRED  — abort if not found
#   COMPONENTS — only import the sub-libraries we actually use:
#     Core       — QString, QFile, QDir, signals/slots meta-object system
#     Gui        — QPainter, QImage, QColor, QPolygonF
#     Widgets       — QMainWindow, QPushButton, QLabel, QFileDialog, …
#     OpenGL        — QOpenGLBuffer, QOpenGLShaderProgram, VAO helpers
#     OpenGLWidgets — QOpenGLWidget for the mesh preview surface
#     Concurrent    — QtConcurrent::run() for off-thread work
find_package(Qt6 6.0 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Concurrent)

# qt_standard_project_setup() is a Qt6 convenience macro that:
#   - Enables CMAKE_AUTOMOC  (auto-runs moc on files with Q_OBJECT)
#   - Enables CMAKE_AUTOUIC  (auto-runs uic on .ui files — we don't use any)
#   - Enables CMAKE_AUTORCC  (auto-runs rcc on .qrc resource files)
#   - Sets sensible install directory defaults
# Without this you'd need: set(CMAKE_AUTOMOC ON) etc. manually.
qt_standard_project_setup()

# ── Third-party: tinyobjloader ────────────────────────────────────────────────
# FetchContent downloads and configures external projects at cmake-configure
# time so you don't need to manually clone them or install them system-wide.
include(FetchContent)

FetchContent_Declare(
    tinyobjloader                          # internal name for this dependency
    GIT_REPOSITORY https://github.com/tinyobjloader/tinyobjloader.git
    GIT_TAG        release                 # "release" branch = latest stable
    GIT_SHALLOW    TRUE                    # only fetch the tip, not full history
)

# Disable the example binary that tinyobjloader's own CMakeLists would build.
# CACHE BOOL "" FORCE makes it override anything set elsewhere.
set(TINYOBJLOADER_BUILD_TEST_LOADER OFF CACHE BOOL "" FORCE)

# Actually download (if not already cached) and add the subdirectory.
# After this, the CMake target "tinyobjloader" is available to link against.
FetchContent_MakeAvailable(tinyobjloader)

# ── Test dependency: doctest ─────────────────────────────────────────────────
# doctest is a tiny, single-header C++ test framework.  It fits this project
# because tests can read like small executable examples without much framework
# ceremony.
FetchContent_Declare(
    doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.4.11
    GIT_SHALLOW    TRUE
)

# doctest's own CMake project currently declares an old minimum CMake version
# that CMake 4 rejects.  We do not need its build scripts anyway: doctest is a
# header-only framework.  Fetch the source and expose its include directory as
# a small INTERFACE target named doctest::doctest.
FetchContent_GetProperties(doctest)
if(NOT doctest_POPULATED)
    if(POLICY CMP0169)
        cmake_policy(PUSH)
        cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Populate(doctest)
    if(POLICY CMP0169)
        cmake_policy(POP)
    endif()
endif()

add_library(doctest INTERFACE)
add_library(doctest::doctest ALIAS doctest)
target_include_directories(doctest INTERFACE ${doctest_SOURCE_DIR})

# ── Source files ──────────────────────────────────────────────────────────────
# Listing headers explicitly is not required for compilation, but it makes
# them show up in IDEs (Xcode, CLion, VS) and documents the project structure.
set(SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/arcballcamera.cpp
    src/meshviewer.cpp
    src/mesh.cpp
    src/slicer.cpp
    src/slicerenderer.cpp
)

set(HEADERS
    src/mainwindow.h
    src/arcballcamera.h
    src/meshviewer.h
    src/mesh.h
    src/slicer.h
    src/slicerenderer.h
)

# ── Executable ────────────────────────────────────────────────────────────────
# qt_add_executable is the Qt6-idiomatic replacement for add_executable.
# On macOS it automatically creates a .app bundle; on Windows it sets the
# WIN32 subsystem flag.  It also hooks into AUTOMOC correctly.
qt_add_executable(cppSlicer
    ${SOURCES}
    ${HEADERS}
)

# Make the "src/" directory a search root for #include directives.
# With this, files can write:  #include "mesh.h"  instead of  #include "../src/mesh.h"
target_include_directories(cppSlicer PRIVATE src)

target_compile_definitions(cppSlicer PRIVATE
    CPPSLICER_SAMPLE_MODEL_PATH="${CMAKE_SOURCE_DIR}/samples/models/chess-rook.stl"
)

# Link our executable against the libraries it needs.
#   PRIVATE means these are implementation details — not exposed to anything
#   that might depend on cppSlicer (irrelevant for an executable, but good habit).
target_link_libraries(cppSlicer PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::Concurrent
    tinyobjloader          # provides the tiny_obj_loader.h API
)

# ── Tests ────────────────────────────────────────────────────────────────────
# CTest is CMake's built-in test runner.  After configuring and building, run:
#   ctest --test-dir build --output-on-failure
enable_testing()

qt_add_executable(cppSlicerTests
    tests/test_main.cpp
    tests/test_geometry.cpp
    tests/test_slicer.cpp
    tests/test_renderer.cpp
    src/mesh.cpp
    src/slicer.cpp
    src/slicerenderer.cpp
)

target_include_directories(cppSlicerTests PRIVATE src)

target_link_libraries(cppSlicerTests PRIVATE
    doctest::doctest
    Qt6::Core
    Qt6::Gui
    tinyobjloader
)

if(APPLE)
    target_link_options(cppSlicerTests PRIVATE
        -F${CMAKE_SOURCE_DIR}/stubs
        -Wl,-undefined,dynamic_lookup
    )
endif()

add_test(NAME cppSlicerTests COMMAND cppSlicerTests)

# ── macOS bundle metadata ─────────────────────────────────────────────────────
# These properties fill in the Info.plist of the .app bundle.
# Without them the bundle still works but macOS may complain about missing keys.
if(APPLE)
    set_target_properties(cppSlicer PROPERTIES
        MACOSX_BUNDLE                TRUE
        MACOSX_BUNDLE_BUNDLE_NAME    "cppSlicer"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.example.cppSlicer"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )

    # On macOS Sonoma/Sequoia/Tahoe the legacy AGL (Apple OpenGL) framework
    # was removed, but Qt's own QtGui.framework binary has a hard LC_LOAD_DYLIB
    # reference to it that can't be removed without modifying Qt itself.
    #
    # We provide a minimal stub AGL.framework (a .tbd text-based stub) in the
    # stubs/ directory.  The .tbd format is how modern Apple SDKs describe
    # framework APIs without shipping the actual binary.  This satisfies the
    # linker's need to see the framework at link time; at runtime, the stubs/
    # directory is never consulted — Qt's internal AGL calls are no-ops on
    # modern macOS (the code paths are behind availability guards).
    target_link_options(cppSlicer PRIVATE
        -F${CMAKE_SOURCE_DIR}/stubs   # look in our stubs/ dir for frameworks
        -Wl,-undefined,dynamic_lookup # allow any remaining undefined symbols
    )
endif()
