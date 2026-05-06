// ─────────────────────────────────────────────────────────────────────────────
// slicerenderer.cpp — segment chaining and QPainter rendering
// ─────────────────────────────────────────────────────────────────────────────

#include "slicerenderer.h"

// Qt includes
#include <QDir>           // QDir          — for checking/creating output directory
#include <QPainter>       // QPainter      — Qt's 2D drawing API
#include <QPainterPath>   // QPainterPath  — compound shape built from subpaths
#include <QPolygonF>      // QPolygonF     — sequence of QPointF

#include <cmath>         // std::sqrt

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// distanceSq — squared Euclidean distance between two Vec3 points (XY only)
//
// We use XY only because all endpoints in a given layer have (approximately)
// the same Z value, so comparing Z adds noise from floating-point rounding.
// Squared distance avoids a sqrt, which is fine for threshold comparisons:
//   dist < tol  ↔  distSq < tol*tol
// ─────────────────────────────────────────────────────────────────────────────
static float distanceSq(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    return dx*dx + dy*dy;
}

// ─────────────────────────────────────────────────────────────────────────────
// SliceRenderer::chainSegments
//
// Turns an unordered bag of segments into ordered polylines.
//
// WHY CHAINING IS NEEDED:
//   The slicer processes triangles independently, so the segments it produces
//   are in triangle order, NOT in the geometric order of the boundary.
//   To draw a smooth contour with QPainter::drawPolyline, we need points in
//   sequence along the boundary.  Chaining does exactly this reconnection.
//
// ALGORITHM (simple O(n²) version, adequate for < ~100k segments per layer):
//
//   We maintain a `visited` bit-vector.  We repeatedly:
//     1. Find the first unvisited segment → start a new polyline with it.
//     2. Loop: scan all remaining unvisited segments for one whose endpoint
//        is within `tolerance` of the current polyline's tail.
//     3. If found: extend the polyline (possibly reversing the segment so
//        the matching end connects to the tail), mark it visited.
//     4. If not found: this polyline is done (open end or no neighbour).
//   Repeat until all segments are visited.
//
// RESULT:
//   Closed loops produce polylines where first ≈ last point.
//   Open paths (from non-manifold / holey meshes) are also supported —
//   QPainter's drawPolyline handles them fine.
// ─────────────────────────────────────────────────────────────────────────────
std::vector<Polyline> SliceRenderer::chainSegments(
    const std::vector<Segment>& segs, float tolerance)
{
    std::vector<Polyline> result;
    if (segs.empty()) return result;

    const float tolSq = tolerance * tolerance;  // compare squared distances
    const int n = static_cast<int>(segs.size());

    // Track which segments have been consumed.
    std::vector<bool> visited(n, false);

    for (int startIdx = 0; startIdx < n; ++startIdx) {
        if (visited[startIdx]) continue;

        // ── Start a new polyline ───────────────────────────────────────────────
        Polyline poly;
        poly.push_back(segs[startIdx].a);
        poly.push_back(segs[startIdx].b);
        visited[startIdx] = true;

        // ── Grow the polyline forward (from its tail) ─────────────────────────
        // We keep searching until no more segments connect to the current tail.
        bool extended = true;
        while (extended) {
            extended = false;
            const Vec3& tail = poly.back();

            for (int i = 0; i < n; ++i) {
                if (visited[i]) continue;

                // Does segment i connect to the tail?
                // Check both orientations: tail→a or tail→b.
                if (distanceSq(tail, segs[i].a) < tolSq) {
                    // Connect in forward direction: append b.
                    poly.push_back(segs[i].b);
                    visited[i] = true;
                    extended = true;
                    break;  // Restart search from the new tail.
                }
                if (distanceSq(tail, segs[i].b) < tolSq) {
                    // Connect in reverse direction: append a.
                    poly.push_back(segs[i].a);
                    visited[i] = true;
                    extended = true;
                    break;
                }
            }
        }

        result.push_back(std::move(poly));
    }

    return result;
}

// ─────────────────────────────────────────────────────────────────────────────
// SliceRenderer::renderLayer
//
// SLA RENDERING MODEL
// ═══════════════════
// In SLA (Stereolithography / MSLA resin) printing, the build plate is
// illuminated from below by a UV light source.  Each slice image is projected
// onto the resin vat:
//
//   BLACK pixel (0x000000) → no UV light → resin stays liquid → empty space
//   WHITE pixel (0xFFFFFF) → full UV light → resin cures → solid material
//
// Therefore every slice image must be:
//   • Solid BLACK background
//   • Solid WHITE filled polygons where the mesh cross-section exists
//
// WHY QPainterPath + OddEvenFill?
// ════════════════════════════════
// A cross-section can contain multiple closed contour loops.  For a solid
// object this is just one outer loop.  But for a hollow object — say a
// hollow sphere sliced through the middle — there are TWO concentric loops:
//
//   outer loop → boundary of the outer shell wall
//   inner loop → boundary of the hollow cavity
//
// We need to FILL the wall (between the two loops) but LEAVE the cavity BLACK.
//
// Qt's fill rules determine which regions are considered "inside":
//
//   Qt::WindingFill   ("non-zero winding number rule"):
//     Counts how many times contours wind around a point and which direction.
//     Both loops winding the same way → everything inside the outer = white.
//     Result: cavity gets filled too — WRONG for hollow models.
//
//   Qt::OddEvenFill   ("even-odd rule" or "alternating rule"):
//     Counts how many contours surround a point.  If ODD → inside; if EVEN → outside.
//     • A point in the wall is surrounded by 1 loop → odd → WHITE ✓
//     • A point in the cavity is surrounded by 2 loops → even → BLACK ✓
//     • A point outside everything is surrounded by 0 loops → even → BLACK ✓
//     Islands inside holes (odd number of enclosing loops) also work correctly.
//
// OddEvenFill is the correct choice for SLA because it mirrors how physical
// geometry works: each additional shell toggles solid↔void, regardless of
// winding direction.  This is also what PrusaSlicer and Chitubox use.
//
// IMPLEMENTATION: we build a single QPainterPath, add every chained polyline
// as a subpath (closeSubpath() ensures it is treated as a closed polygon),
// set the fill rule to OddEvenFill, then call fillPath() once.  Qt handles
// the intersection / nesting logic internally.
//
// COORDINATE TRANSFORM — mesh space to pixel space:
//   meshW  = bounds.xMax - bounds.xMin
//   meshH  = bounds.yMax - bounds.yMin
//   scale  = min(contentW / meshW, contentH / meshH)   ← preserves aspect ratio
//   pixelX =  worldX * scale + offsetX
//   pixelY = imgH - (worldY * scale + offsetY)         ← Y-flip (world +Y = up)
// ─────────────────────────────────────────────────────────────────────────────
QImage SliceRenderer::renderLayer(const Layer& layer,
                                  const BoundingBox& bounds,
                                  const RenderParams& params) const
{
    // ── Determine image dimensions ────────────────────────────────────────────
    const int imgW = params.imageWidth;
    const float meshW = bounds.width();
    const float meshH = bounds.depth();  // Y extent of the mesh cross-section

    // Compute height to preserve the XY aspect ratio of the mesh.
    int imgH = params.imageHeight;
    if (imgH <= 0 && meshW > 0.f) {
        imgH = static_cast<int>(imgW * (meshH / meshW));
    }
    if (imgH <= 0) imgH = imgW;  // fallback: square image

    // ── Compute world-to-pixel transform ──────────────────────────────────────
    const float contentW = imgW * (1.f - 2.f * params.marginFrac);
    const float contentH = imgH * (1.f - 2.f * params.marginFrac);

    float scale = 1.f;
    if (meshW > 0.f && meshH > 0.f) {
        scale = std::min(contentW / meshW, contentH / meshH);
    }

    // offsetX/offsetY map bounds.min → the margin corner in pixel space.
    const float offsetX = params.marginFrac * imgW - bounds.xMin() * scale;
    const float offsetY = params.marginFrac * imgH - bounds.yMin() * scale;

    // Lambda: mesh Vec3 → screen QPointF, with Y-axis flip.
    auto toScreen = [&](const Vec3& p) -> QPointF {
        return { static_cast<qreal>(p.x * scale + offsetX),
                 static_cast<qreal>(imgH - (p.y * scale + offsetY)) };
    };

    // ── Create the canvas ─────────────────────────────────────────────────────
    // Format_Grayscale8 would save memory (1 byte/pixel vs 4 for RGB32) but
    // most PNG consumers handle RGB32 fine.  Use RGB32 for broad compatibility.
    QImage image(imgW, imgH, QImage::Format_RGB32);
    image.fill(Qt::black);  // SLA: black = no UV light = empty space

    // ── Set up QPainter ───────────────────────────────────────────────────────
    QPainter painter(&image);

    // Antialiasing produces sub-pixel smooth edges on diagonal contours.
    // In SLA printing this is a feature, not a bug: the gray fringe pixels
    // deliver partial UV exposure, giving smoother curved surfaces than a
    // hard binary edge would.  (Some printers call this "image-based AA".)
    // Disable it if your printer firmware expects strictly 1-bit images.
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Qt::NoPen suppresses any separate stroke around the filled polygons.
    // A stroke would create a slightly different-coloured edge on top of the
    // fill — with a white fill on black we don't want that.
    painter.setPen(Qt::NoPen);

    // ── Build a compound path from all contour loops ───────────────────────────
    // QPainterPath aggregates multiple closed subpaths into one shape.
    // Setting the fill rule BEFORE adding subpaths ensures Qt honours it.
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);  // see explanation in the header comment

    const std::vector<Polyline> polylines = chainSegments(layer.segments);

    for (const Polyline& poly : polylines) {
        if (poly.size() < 2) continue;

        // Build a QPolygonF from the Vec3 chain.
        QPolygonF qpoly;
        qpoly.reserve(static_cast<int>(poly.size()));
        for (const Vec3& pt : poly) {
            qpoly.append(toScreen(pt));
        }

        // addPolygon adds the polygon as a new subpath and implicitly closes it
        // (connects the last point back to the first with a straight line).
        // This is what we want: every contour loop must be a closed region.
        path.addPolygon(qpoly);
        path.closeSubpath();
    }

    // fillPath renders the entire compound shape in one call.
    // Qt applies OddEvenFill across ALL subpaths simultaneously, so nested
    // contours correctly toggle solid↔void without any per-polygon logic.
    painter.fillPath(path, Qt::white);  // SLA: white = full UV = solid resin

    painter.end();
    return image;
}

// ─────────────────────────────────────────────────────────────────────────────
// SliceRenderer::saveAllLayers
//
// Renders each layer and writes it to disk as a PNG file.
// File naming: slice_00000.png, slice_00001.png, … (zero-padded to 5 digits).
// ─────────────────────────────────────────────────────────────────────────────
bool SliceRenderer::saveAllLayers(const std::vector<Layer>& layers,
                                  const BoundingBox& meshBounds,
                                  const RenderParams& params,
                                  const QString& outDir,
                                  std::function<void(int, int)> progress) const
{
    // Ensure the output directory exists.  QDir::mkpath creates all missing
    // intermediate directories (like `mkdir -p`).
    if (!QDir().mkpath(outDir)) {
        return false;
    }

    const int total = static_cast<int>(layers.size());

    for (int i = 0; i < total; ++i) {
        QImage img = renderLayer(layers[i], meshBounds, params);

        // Build filename: outDir/slice_00042.png
        // QString::arg(value, width, base, fillChar) left-pads `i` with zeros
        // to `width` digits.
        const QString filename = QString("%1/slice_%2.png")
                                    .arg(outDir)
                                    .arg(i, 5, 10, QChar('0'));

        // QImage::save writes the image to disk.
        // The second argument is the format string; "PNG" is lossless.
        if (!img.save(filename, "PNG")) {
            return false;  // disk full, permissions error, etc.
        }

        if (progress) progress(i + 1, total);
    }

    return true;
}

} // namespace cppSlicer
