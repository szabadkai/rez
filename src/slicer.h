#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// slicer.h — 3D mesh slicing engine
//
// A "slicer" cuts a 3D mesh with a series of horizontal planes and returns
// the cross-section contours.  This is the same operation that 3D printing
// slicers (Cura, PrusaSlicer, etc.) perform, just without the path planning
// that turns contours into printer toolpaths.
//
// Concepts:
//
//   Segment  — a single line segment in 3D produced where a plane cuts through
//              one triangle.  Every intersecting triangle contributes exactly
//              one segment (two edge crossings = one segment connecting them).
//
//   Layer    — all segments produced by cutting the mesh at a single Z height.
//              The segments are UNORDERED — they haven't been chained into
//              polygons yet.  That job belongs to SliceRenderer.
//
//   SliceParams — user-controllable knobs: how thick each layer is, and what
//              pixel width the output images should be.
//
//   Slicer   — the algorithm itself.  Stateless: it takes a Mesh + params and
//              returns a vector of Layers.  Supports a progress callback so
//              the UI can show a progress bar during long runs.
// ─────────────────────────────────────────────────────────────────────────────

#include "mesh.h"

#include <array>        // std::array
#include <functional>   // std::function — for the progress callback type
#include <vector>       // std::vector

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// Segment — one line segment produced by a plane/triangle intersection
//
// Both endpoints lie exactly on the cutting plane (same Z ≈ the slice Z).
// The segment connects two edges of the triangle that straddle the plane.
// ─────────────────────────────────────────────────────────────────────────────
struct Segment {
    Vec3 a;  // first endpoint
    Vec3 b;  // second endpoint
};

// ─────────────────────────────────────────────────────────────────────────────
// Layer — all segments at one Z height
//
// After slicing, a Layer typically contains hundreds or thousands of segments
// that collectively trace the cross-section boundary.  They are unordered —
// the slicer processes triangles in whatever order they appear in the mesh,
// so adjacent segments are NOT guaranteed to be consecutive in the vector.
// ─────────────────────────────────────────────────────────────────────────────
struct Layer {
    float z;                       // the cutting plane height
    std::vector<Segment> segments; // all intersecting segments, unsorted
};

// ─────────────────────────────────────────────────────────────────────────────
// SliceParams — user-configurable slicing settings
// ─────────────────────────────────────────────────────────────────────────────
struct SliceParams {
    // Vertical distance between consecutive cutting planes, in mesh units
    // (typically millimetres for 3D printing meshes).
    // Smaller = more layers = better detail = slower + more output files.
    float thickness = 0.1f;

    // Width of the output PNG images in pixels.
    // Height is computed automatically to preserve aspect ratio.
    int imageWidth = 1024;
};

// ─────────────────────────────────────────────────────────────────────────────
// Slicer — the slicing algorithm
// ─────────────────────────────────────────────────────────────────────────────
class Slicer {
public:
    // ── Progress callback type ────────────────────────────────────────────────
    // std::function<void(int, int)> is a type-erased callable that accepts
    // (currentLayer, totalLayers).  std::function can hold a lambda, a function
    // pointer, or a functor — the caller decides.
    // A default-constructed std::function is "empty" (falsy) and calling it
    // would throw; we always check `if (cb)` before calling.
    using ProgressCallback = std::function<void(int /*current*/, int /*total*/)>;

    // ── Main entry point ──────────────────────────────────────────────────────
    // Slices `mesh` using `params` and returns one Layer per Z plane, ordered
    // from bottom to top (ascending Z).
    //
    // `cb` is optional (defaults to an empty/null callback).  If provided, it
    // is called after each layer is processed so the caller can update a
    // progress bar.  NOTE: this runs on whatever thread calls slice(), so if
    // called from a worker thread the callback must use thread-safe UI updates.
    std::vector<Layer> slice(const Mesh& mesh,
                             const SliceParams& params,
                             ProgressCallback cb = {}) const;

private:
    // ── Internal helper — single triangle/plane intersection ─────────────────
    // Given a triangle and the signed distances of its three vertices to a
    // horizontal plane at height z, emits 0 or 1 segments into `out`.
    //
    // `d` = {v0.z - z, v1.z - z, v2.z - z}  (pre-computed by the caller to
    //        avoid recomputing the same values in the hot loop)
    void intersectTriangle(const Triangle& tri,
                           float z,
                           const std::array<float, 3>& d,
                           std::vector<Segment>& out) const;
};

} // namespace cppSlicer
