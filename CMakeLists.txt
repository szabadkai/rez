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
#     Widgets    — QMainWindow, QPushButton, QLabel, QFileDialog, …
#     Concurrent — QtConcurrent::run() for off-thread work
find_package(Qt6 6.0 REQUIRED COMPONENTS Core Gui Widgets Concurrent)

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

# ── Source files ──────────────────────────────────────────────────────────────
# Listing headers explicitly is not required for compilation, but it makes
# them show up in IDEs (Xcode, CLion, VS) and documents the project structure.
set(SOURCES
    src/main.cpp
    src/mainwindow.cpp
    src/mesh.cpp
    src/slicer.cpp
    src/slicerenderer.cpp
)

set(HEADERS
    src/mainwindow.h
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

# Link our executable against the libraries it needs.
#   PRIVATE means these are implementation details — not exposed to anything
#   that might depend on cppSlicer (irrelevant for an executable, but good habit).
target_link_libraries(cppSlicer PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Concurrent
    tinyobjloader          # provides the tiny_obj_loader.h API
)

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
