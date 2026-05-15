# cppSlicer

A minimal C++ / Qt6 desktop application that opens a 3D mesh file (STL or OBJ) and exports every horizontal cross-section as a PNG image — the same fundamental operation that 3D printing slicers perform, without the toolpath planning.

Built primarily as a **learning aid**: every file is commented line-by-line explaining the *why*, not just the *what*.

![screenshot placeholder — drag a screenshot here once the app is running]

---

## Table of Contents

1. [What it does](#what-it-does)
2. [Project structure](#project-structure)
3. [How to read the code](#how-to-read-the-code)
4. [Dependencies](#dependencies)
5. [Build instructions](#build-instructions)
6. [macOS AGL workaround](#macos-agl-workaround)
7. [Usage](#usage)
8. [Known limitations](#known-limitations)
9. [Tests](#tests)
10. [Static analysis with clang-tidy](#static-analysis-with-clang-tidy)
11. [Concepts covered](#concepts-covered)

---

## What it does

```
[ Open STL / OBJ or sample rook ]  →  [ Preview mesh ]  →  [ Slice ]  →  [ Browse layers ]  →  [ Export PNG ]
```

1. **Load** a binary or ASCII STL file, a Wavefront OBJ file, or the bundled sample rook.
2. **Preview** — inspect the loaded mesh in an orbit/pan/zoom OpenGL viewport.
3. **Slice** — cut the mesh with a series of horizontal planes spaced `thickness` mm apart. Each plane that intersects the mesh produces a set of line segments tracing the cross-section boundary.
4. **Browse** — scroll through the generated cross-sections in the Layer Preview panel.
5. **Render** — chain the segments into polylines and draw them onto a black SLA-style canvas with Qt's `QPainter`. Save each layer as `slice_00000.png`, `slice_00001.png`, etc.

Everything heavy (slicing + saving hundreds of files) runs on a background thread via `QtConcurrent` so the UI never freezes.

---

## Project structure

```
cppSlicer/
├── CMakeLists.txt          ← build system (CMake)
├── samples/
│   └── models/
│       └── chess-rook.stl  ← bundled sample mesh
├── stubs/
│   └── AGL.framework/
│       └── AGL.tbd         ← macOS linker stub (see AGL workaround)
└── src/
    ├── main.cpp                    ← entry point: QApplication + event loop
    ├── mesh.h / mesh.cpp           ← Vec3, Triangle, BoundingBox, STL/OBJ loaders
    ├── arcballcamera.h / arcballcamera.cpp  ← orbit/pan/zoom camera math
    ├── meshviewer.h / meshviewer.cpp        ← educational 3D mesh preview
    ├── slicer.h / slicer.cpp               ← plane-triangle intersection algorithm
    ├── slicerenderer.h / slicerenderer.cpp ← segment chaining + QPainter
    └── mainwindow.h / mainwindow.cpp       ← Qt Widgets UI + threading
```

### Data flow (one sentence per layer)

```
Mesh::loadSTL / loadOBJ
    fills  std::vector<Triangle>  and a BoundingBox

MeshViewer
    projects mesh vertices through ArcballCamera matrices → paints preview triangles

Slicer::slice
    for each Z plane, tests every Triangle → emits Segment{a, b}
    returns  std::vector<Layer>   (one Layer per Z height)

SliceRenderer::chainSegments
    greedy O(n²) endpoint-matching → std::vector<Polyline>

SliceRenderer::renderLayer
    QPainter draws polylines onto QImage  →  preview pixmap and QImage::save("slice_N.png")

MainWindow
    keeps the last std::vector<Layer> in memory so the sidebar slider can preview layers
```

---

## How to read the code

The files are ordered from simplest to most complex. Read them in this order:

### 1. `src/main.cpp` — start here (20 lines)
The entire Qt startup sequence in one screen. Shows what `QApplication` does, why `app.exec()` blocks, and what the return value means.

### 2. `src/mesh.h` — data model (60 lines)
Defines every data structure in the project: `Vec3`, `Triangle`, `BoundingBox`, `Mesh`. Read the struct comments to understand the "pre-expanded triangles" design decision and why it was chosen over an indexed mesh.

### 3. `src/mesh.cpp` — file I/O (170 lines)
Two file formats parsed from scratch:
- **STL binary** — teaches raw binary file reading with `std::ifstream`, endianness, `memcpy`-based type punning, and binary-vs-ASCII detection.
- **STL ASCII** — teaches line-by-line parsing with `std::getline` and `std::istringstream`.
- **OBJ via tinyobjloader** — shows how to consume a third-party header-only library and map its output to your own types.

### 4. `src/arcballcamera.h` + `src/arcballcamera.cpp` — viewport camera
Introduces a turntable/orbit camera: yaw, pitch, distance, target point, view matrix, projection matrix, panning, zooming, and fitting the camera to a mesh bounding box.

### 5. `src/meshviewer.h` + `src/meshviewer.cpp` — 3D preview
Shows a compact GPU rendering pipeline. Mesh triangles are expanded into a vertex buffer, transformed by a GLSL vertex shader, depth-tested by OpenGL, and lit with a small fragment shader.

### 6. `src/slicer.h` — algorithm types (55 lines)
Introduces `Segment`, `Layer`, `SliceParams`, and the `Slicer` class interface. The comment block at the top of the header explains the signed-distance intersection math before you see any code.

### 7. `src/slicer.cpp` — the core algorithm (130 lines)
Read the large `MATHEMATICAL BACKGROUND` block at the top first — it explains the geometry with ASCII diagrams. Then follow:
- `lerp()` — the interpolation helper
- `intersectTriangle()` — handles all 7 vertex-sign combinations
- `Slicer::slice()` — the outer Z-plane loop with the cheap early-exit optimisation

### 8. `src/slicerenderer.h` — renderer types (55 lines)
Defines `Polyline`, `RenderParams`, and the two-step render pipeline interface.

### 9. `src/slicerenderer.cpp` — Qt drawing (130 lines)
Two algorithms:
- `chainSegments()` — O(n²) greedy polyline chaining; the comment explains why chaining is necessary at all.
- `renderLayer()` — teaches `QImage`, `QPainter`, `QPen`, `QPolygonF`, and the world→pixel coordinate transform with Y-axis flip.

### 10. `src/mainwindow.h` + `src/mainwindow.cpp` — Qt UI & threading (250 lines combined)
The most Qt-heavy file. Key concepts:
- `Q_OBJECT`, signals, slots, `connect()`
- Programmatic layout with `QVBoxLayout` / `QHBoxLayout`
- `QtConcurrent::run()` and `QFutureWatcher<T>` for non-blocking background work
- `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` for safe cross-thread UI updates

### 11. `CMakeLists.txt` — build system (130 lines)
Every line is commented. Covers: `cmake_minimum_required`, `project`, C++ standard settings, `find_package(Qt6)`, `qt_standard_project_setup()`, `FetchContent` for tinyobjloader, `qt_add_executable`, `target_include_directories`, `target_link_libraries`, and macOS bundle metadata.

---

## Dependencies

| Dependency | Version | How it arrives |
|---|---|---|
| **CMake** | ≥ 3.21 | Install via Homebrew: `brew install cmake` |
| **Qt6** (Core, Gui, Widgets, OpenGL, OpenGLWidgets, Concurrent) | ≥ 6.0 (tested on 6.9.1) | `brew install qt` |
| **tinyobjloader** | `release` branch | Downloaded automatically by CMake `FetchContent` at configure time — no manual install needed |
| **Apple Clang** | ≥ 14 (Xcode ≥ 14) | Ships with Xcode Command Line Tools |

No other libraries are required. The STL loader is written from scratch; the slicing algorithm is custom.

---

## Build instructions

### Prerequisites (macOS)

```bash
# Install Xcode Command Line Tools (if not already present)
xcode-select --install

# Install Homebrew (if not already present)
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"

# Install Qt6 and CMake
brew install qt cmake
```

### Configure & build

```bash
cd /path/to/cppSlicer

# 1. Configure — generates build files, downloads tinyobjloader via FetchContent
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=/opt/homebrew

# 2. Compile & link  (--parallel uses all CPU cores)
cmake --build build --parallel

# 3. Run
open build/cppSlicer.app
```

#### Release build

```bash
cmake -B build-release -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build-release --parallel
open build-release/cppSlicer.app
```

#### Cleaning a build

```bash
rm -rf build/          # wipe and start fresh
# or, to keep downloaded dependencies but recompile:
cmake --build build --target clean
```

### What happens during configure

`cmake -B build` will:
1. Detect your compiler and C++ standard support
2. Find Qt6 under `/opt/homebrew` (via `CMAKE_PREFIX_PATH`)
3. Clone tinyobjloader from GitHub into `build/_deps/tinyobjloader-src/` (first run only; subsequent runs use the cached clone)
4. Generate `build/Makefile` (or `build.ninja` if Ninja is installed)

You should see output ending with:
```
-- Configuring done
-- Generating done
-- Build files have been written to: .../cppSlicer/build
```

The `Could NOT find WrapVulkanHeaders` warning is harmless — Qt looks for Vulkan but it's not needed for this app.

---

## macOS AGL workaround

**TL;DR:** `stubs/AGL.framework/AGL.tbd` is a fake framework stub that silences a linker error. You don't need to touch it.

**The full story:**

AGL (Apple OpenGL) was a legacy macOS framework providing a C API on top of OpenGL. It was removed in macOS Sonoma/Sequoia/Tahoe.

Homebrew's Qt 6.9.1 was compiled against an older macOS SDK that still had AGL, so `QtGui.framework` has a hard `LC_LOAD_DYLIB` reference to it baked into its binary. When you link against `QtGui`, Apple's linker requires the AGL framework to be present — even though none of the AGL code paths are ever exercised on modern macOS (they're guarded by `@available(macOS ...)` checks at runtime).

The fix is a `.tbd` file — Text-Based Dynamic Library, a YAML-like format Apple SDKs use to describe a library's exported symbols without shipping the actual binary. We ship a minimal stub that exports the handful of AGL symbols Qt references. The linker is satisfied; no actual AGL code ever runs.

The stub lives in `stubs/AGL.framework/AGL.tbd` and is referenced in `CMakeLists.txt` via:
```cmake
target_link_options(cppSlicer PRIVATE
    -F${CMAKE_SOURCE_DIR}/stubs
    -Wl,-undefined,dynamic_lookup
)
```

If a future Qt update removes the AGL reference, the stub becomes a no-op and can be deleted.

---

## Usage

1. **Open** a mesh: `File → Open…` or click **Open Mesh…**. Supported formats: `.stl` (binary and ASCII), `.obj`. You can also click **Load Sample Rook** to use the bundled `samples/models/chess-rook.stl`.
2. **Inspect the preview**: left-drag orbits, right/middle-drag pans, and the mouse wheel zooms.
3. **Set slice thickness**: the vertical distance between successive cutting planes, in the mesh's native units (typically millimetres). Smaller = more detail = more output files.
4. **Set image width**: the pixel width of each PNG. Height is computed automatically to preserve the mesh's XY aspect ratio.
5. **Set output directory**: where the PNG files will be written. The directory is created if it doesn't exist.
6. Click **Export Slices**. A progress bar tracks the two phases: *slicing* (computing intersections) and *saving* (rendering + writing PNG files).
7. When done, the output directory will contain `slice_00000.png` through `slice_NNNNN.png`, one image per layer, ordered bottom to top.
8. Use the **Layer Preview** slider to scroll through the generated cross-sections inside the app.

---

## Known limitations

cppSlicer is intentionally a learning project, not a production slicer. Current limitations:

- No G-code generation, infill, supports, printer profiles, or toolpath planning.
- No mesh repair, manifold checks, or automatic fixing for broken input geometry.
- No model transform UI yet; meshes are sliced in their original coordinate space.
- The 3D preview is an inspection viewport, not a full CAD renderer; it uses flat shading and does not show textures/materials.
- Segment chaining is a readable greedy `O(n²)` algorithm, not a spatially indexed production contour builder.
- Coplanar triangle handling is simplified to avoid duplicate contour noise.
- Exported PNGs follow an SLA/MSLA-style black-background, white-solid convention.

---

## Tests

The project uses [doctest](https://github.com/doctest/doctest) for small C++ tests. CMake downloads it automatically during configure, the same way it downloads `tinyobjloader`.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=/opt/homebrew
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Current tests cover:

- `Vec3` arithmetic and vector helpers
- `Mesh::computeBounds`
- basic slicer layer generation and cube slicing
- segment chaining
- slice image dimensions and simple black/white raster output

The OpenGL preview is not covered by automated tests yet because reliable cross-platform GL testing needs a separate harness.

---

## Static analysis with clang-tidy

`.clang-tidy` is included in the project root and enforces two goals:

- **Reasonable function length** — `readability-function-size` limits every function to 80 lines, 40 statements, 4 nesting levels, 5 parameters, and 10 branches. Exceeding any one threshold is a flag to split the function.
- **Deep abstractions** — `readability-function-cognitive-complexity` (threshold 20) penalises nested conditions, mixed logical operators, and recursion. Combined with the parameter limit (5), it mechanically pushes you toward grouping related data into named structs and extracting helper functions.

The config also enforces consistent identifier naming, bans implicit narrowing conversions, and covers the full `bugprone-*`, `modernize-*`, and `performance-*` check sets (with a small commented-out exclusion list explaining each disabled check).

### Install clang-tidy

Xcode does not ship clang-tidy. Install it from LLVM via Homebrew:

```bash
brew install llvm
# Add to PATH — put this in your ~/.zshrc or ~/.zprofile:
export PATH="/opt/homebrew/opt/llvm/bin:$PATH"
clang-tidy --version   # should print LLVM 18+
```

### Generate compile_commands.json

clang-tidy needs to know how each file is compiled (include paths, defines, flags). CMake generates this when you pass `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`:

```bash
cmake -B build -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_PREFIX_PATH=/opt/homebrew

# Symlink it to the project root so clang-tidy and clangd (LSP) find it:
ln -sf build/compile_commands.json compile_commands.json
```

### Run clang-tidy

```bash
# Check all source files, print warnings:
clang-tidy src/*.cpp src/*.h

# Apply safe automatic fixes (e.g. modernize-use-nullptr, redundant casts):
clang-tidy src/*.cpp src/*.h --fix --fix-errors

# Check a single file with verbose output:
clang-tidy src/slicer.cpp --checks=readability-function-size --explain-config
```

### Reading the output

Each diagnostic looks like:
```
src/slicer.cpp:42:5: warning: function 'slice' has 97 lines (threshold 80)
  [readability-function-size]
```
The `[check-name]` at the end maps directly to a rule in `.clang-tidy`.
The comment block above each `CheckOptions` entry explains the threshold choice and what refactoring it's pushing you toward.

---

## Concepts covered

| Concept | Where |
|---|---|
| CMake build system, `FetchContent` | `CMakeLists.txt` |
| Binary file I/O, endianness, `memcpy` type punning | `mesh.cpp` |
| Single-header library pattern (`TINYOBJLOADER_IMPLEMENTATION`) | `mesh.cpp` |
| Orbit camera matrices, panning, zooming | `arcballcamera.cpp` |
| `QOpenGLWidget`, VBOs, VAOs, GLSL shaders, depth buffering | `meshviewer.cpp` |
| Signed-distance plane–triangle intersection | `slicer.cpp` |
| Linear interpolation (lerp) on mesh edges | `slicer.cpp` |
| Degenerate geometry handling (coplanar faces, tangent vertices) | `slicer.cpp` |
| Greedy O(n²) polyline chaining | `slicerenderer.cpp` |
| World-to-pixel coordinate transform + Y-axis flip | `slicerenderer.cpp` |
| `QPainter`, `QImage`, `QPen`, `QPolygonF` | `slicerenderer.cpp` |
| Qt Widgets programmatic layout (`QVBoxLayout`, `QHBoxLayout`, `QGridLayout`) | `mainwindow.cpp` |
| Viewer/sidebar application layout and Qt stylesheet polish | `mainwindow.cpp` |
| Layer preview slider backed by generated `Layer` data | `mainwindow.cpp` |
| Qt signal/slot system, `Q_OBJECT`, `connect()` | `mainwindow.h/cpp` |
| Off-thread work: `QtConcurrent::run()` + `QFutureWatcher<T>` | `mainwindow.cpp` |
| Thread-safe UI updates: `QMetaObject::invokeMethod` | `mainwindow.cpp` |
| macOS `.app` bundle, `Info.plist` metadata via CMake | `CMakeLists.txt` |
| macOS `.tbd` framework stub format | `stubs/AGL.framework/AGL.tbd` |
| CTest and doctest-based unit tests | `tests/` |
| Static analysis config, cognitive complexity | `.clang-tidy` |
