#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// slicerenderer.h — turns raw segments into SLA-ready PNG images
//
// The Slicer gives us bags of unordered line segments.  This module has two
// jobs:
//
//   1. CHAIN segments into polylines — find which segment endpoints connect
//      to which, and build continuous chains (closed polygons or open paths).
//
//   2. RENDER polylines to a QImage — use Qt's QPainter API to fill the
//      cross-section geometry WHITE on a BLACK canvas (SLA format), using
//      OddEvenFill so hollow regions and nested shells are handled correctly.
//      Save the result as PNG.
//
// SLA image convention:
//   BLACK (0x000000) = no UV exposure  = liquid resin = empty space
//   WHITE (0xFFFFFF) = full UV exposure = cured resin = solid material
//
// Why two separate steps?
//   Chaining is a pure geometric operation with no Qt dependency.  Keeping
//   it separate makes it easy to test in isolation and also means you could
//   swap out the renderer (e.g., render to SVG) without touching the chainer.
// ─────────────────────────────────────────────────────────────────────────────

#include "slicer.h"   // for Segment, Layer, Vec3

#include <functional> // std::function
#include <vector>     // std::vector

// Qt forward declarations — avoids including the full Qt headers in every
// file that includes slicerenderer.h.
#include <QImage>
#include <QString>

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// Polyline — an ordered sequence of 3D points forming a connected path
//
// In practice only the X and Y components are used during rendering (we're
// drawing the 2D cross-section from above).  Z is retained to keep the type
// simple (reuses Vec3) and in case a caller wants to use the raw data.
// ─────────────────────────────────────────────────────────────────────────────
using Polyline = std::vector<Vec3>;

// ─────────────────────────────────────────────────────────────────────────────
// RenderParams — controls how each slice image looks
// ─────────────────────────────────────────────────────────────────────────────
struct RenderParams {
    // Output image width in pixels.
    int imageWidth = 1024;

    // Output image height in pixels.
    // If set to 0, height is computed automatically from the mesh's XY aspect
    // ratio so the cross-section fills the image without stretching.
    int imageHeight = 0;

    // Fraction of the image size to leave as empty border on each side.
    // 0.05 = 5% border → the mesh content fills the middle 90% of the image.
    // SLA printers require a margin so the cured layer doesn't touch the vat walls.
    float marginFrac = 0.05f;
};

// ─────────────────────────────────────────────────────────────────────────────
// SliceRenderer
// ─────────────────────────────────────────────────────────────────────────────
class SliceRenderer {
public:
    // ── Step 1: Chain segments into polylines ─────────────────────────────────
    // Given a bag of unordered segments, returns a list of polylines where
    // each polyline is a sequence of connected points.
    //
    // Algorithm overview (O(n²), adequate for typical layer sizes):
    //   While there are unvisited segments:
    //     1. Start a new polyline with the first unvisited segment.
    //     2. Repeatedly search for an unvisited segment whose start or end
    //        endpoint is within `tolerance` distance of the polyline's tail.
    //     3. Append the matching segment (possibly reversed) to the polyline.
    //     4. Stop when no neighbour is found — this polyline is complete.
    //
    // `tolerance` is the maximum distance (in mesh units) between two
    // endpoints that are considered "the same point".  Float interpolation
    // on shared edges can differ by several ULPs, so a small but nonzero
    // tolerance is needed.
    static std::vector<Polyline> chainSegments(const std::vector<Segment>& segs,
                                               float tolerance = 1e-4f);

    // ── Step 2: Render one layer to a QImage ──────────────────────────────────
    // Converts the segments in `layer` to polylines, then draws them on a
    // white canvas using QPainter.
    //
    // `meshBounds` is used to compute the coordinate mapping from mesh space
    // (arbitrary real numbers) to pixel space (0..imageWidth, 0..imageHeight).
    QImage renderLayer(const Layer& layer,
                       const BoundingBox& meshBounds,
                       const RenderParams& params) const;

    // ── Step 3: Save all layers as PNG files ──────────────────────────────────
    // Calls renderLayer() for every layer and writes the result to:
    //   outDir/slice_00000.png, outDir/slice_00001.png, …
    //
    // Returns false if any file fails to write.
    // `progress(saved, total)` is called after each file is written (optional).
    bool saveAllLayers(const std::vector<Layer>& layers,
                       const BoundingBox& meshBounds,
                       const RenderParams& params,
                       const QString& outDir,
                       std::function<void(int, int)> progress = {}) const;
};

} // namespace cppSlicer
