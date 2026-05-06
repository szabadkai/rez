// ─────────────────────────────────────────────────────────────────────────────
// slicer.cpp — implementation of the plane/mesh intersection algorithm
//
// MATHEMATICAL BACKGROUND
// ═══════════════════════
// We cut the mesh with a horizontal plane at height z.
// For a triangle with vertices A, B, C:
//
//   Define the "signed distance" of each vertex to the plane:
//       d_A = A.z - z,   d_B = B.z - z,   d_C = C.z - z
//
//   If a vertex has d > 0, it is ABOVE the plane.
//   If a vertex has d < 0, it is BELOW the plane.
//   If a vertex has d = 0, it lies EXACTLY ON the plane.
//
//   A triangle is intersected by the plane if and only if its vertices are
//   NOT all on the same side — i.e., at least one d is positive AND at least
//   one is negative (vertices straddling zero).
//
//   For any edge (P, Q) where d_P and d_Q have opposite signs, the plane
//   crosses the edge.  The crossing point X is found by linear interpolation:
//
//       t = d_P / (d_P - d_Q)       ← t is in (0, 1)
//       X = P + t * (Q - P)
//
//   This is just the parametric line equation: X = P + t*(Q-P).
//   At t=0, X=P; at t=1, X=Q.  Since the signs of d_P and d_Q differ,
//   the denominator (d_P - d_Q) is always non-zero, so no division by zero.
//
//   For a general triangle with signs (+, +, -) or (-, -, +), exactly TWO
//   edges are crossed, yielding two intersection points → one segment.
//
//   Special (degenerate) cases are handled separately (see below).
// ─────────────────────────────────────────────────────────────────────────────

#include "slicer.h"

#include <cassert>   // assert — lightweight runtime checks in debug builds
#include <cmath>     // std::abs

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// lerp — linear interpolation on an edge
//
// Given two 3D points P and Q and the signed distances of each to the plane,
// computes the crossing point X = P + t*(Q-P) where t = dP/(dP-dQ).
//
// Precondition: dP and dQ have opposite signs (or one is zero).
// ─────────────────────────────────────────────────────────────────────────────
static Vec3 lerp(const Vec3& P, float dP, const Vec3& Q, float dQ) {
    const float t = dP / (dP - dQ);
    // P + t*(Q-P) expanded: P*(1-t) + Q*t
    return P + (Q - P) * t;
}

// ─────────────────────────────────────────────────────────────────────────────
// Slicer::intersectTriangle
//
// The heart of the algorithm.  Checks one triangle against one Z plane and
// appends 0 or 1 segments to `out`.
//
// d[0], d[1], d[2] = verts[0].z - z, verts[1].z - z, verts[2].z - z
// ─────────────────────────────────────────────────────────────────────────────
void Slicer::intersectTriangle(const Triangle& tri,
                                float /*z*/,
                                const std::array<float, 3>& d,
                                std::vector<Segment>& out) const
{
    // ── Degenerate case: coplanar triangle ────────────────────────────────────
    // All three vertices are exactly on the plane (d[i] == 0 for all i).
    // This shouldn't happen often (it requires a face flush with the slice
    // height) but when it does, including the triangle's edges would produce
    // duplicate/redundant segments that confuse the chainer.  Skip it.
    if (d[0] == 0.f && d[1] == 0.f && d[2] == 0.f) return;

    // ── Build sign arrays ─────────────────────────────────────────────────────
    // sign[i] = +1 if vertex i is above the plane, -1 if below, 0 if on it.
    // We use this to classify each vertex and determine which edges cross.
    const int sign[3] = {
        (d[0] > 0.f) ? +1 : (d[0] < 0.f) ? -1 : 0,
        (d[1] > 0.f) ? +1 : (d[1] < 0.f) ? -1 : 0,
        (d[2] > 0.f) ? +1 : (d[2] < 0.f) ? -1 : 0
    };

    // ── Early exit: all vertices strictly on the same side ────────────────────
    // If all signs are +1 (all above) or all -1 (all below), no intersection.
    // Note: a vertex with sign 0 (on the plane) does NOT trigger this exit —
    //        it could still be part of a crossing configuration.
    const bool anyPos = (sign[0] > 0) || (sign[1] > 0) || (sign[2] > 0);
    const bool anyNeg = (sign[0] < 0) || (sign[1] < 0) || (sign[2] < 0);
    if (!anyPos || !anyNeg) return;  // all same side (ignoring zeros)

    // ── Collect crossing points ───────────────────────────────────────────────
    // Walk all 3 edges (0→1, 1→2, 2→0) and find those that cross the plane.
    // An edge (i, j) crosses if sign[i] and sign[j] have opposite nonzero signs,
    // OR if exactly one of them is zero and the other is nonzero (the plane
    // touches one vertex but the edge is still "entering" or "exiting").
    //
    // We store up to 2 crossing points in `pts`.  In the normal case we always
    // get exactly 2; with on-plane vertices we might get 1 or 2.
    Vec3 pts[2];
    int  nPts = 0;

    // Helper lambda: tries to find a crossing on edge (i→j).
    auto tryEdge = [&](int i, int j) {
        if (nPts >= 2) return;  // already have both points

        const int si = sign[i], sj = sign[j];

        if (si == 0 && sj == 0) {
            // Both endpoints on the plane — coplanar edge.
            // We already handled the all-three-zero case above.
            // For a two-vertex-zero edge, we could emit the edge itself,
            // but this tends to create duplicate segments at shared edges.
            // Skip to avoid noise.
            return;
        }
        if (si == 0) {
            // Vertex i is exactly on the plane — it IS the crossing point.
            // Only count it if the edge actually transitions across the plane
            // (i.e., vertex j is on the opposite side from the majority).
            // We add it only once (when the adjacent edge would also fire,
            // deduplication happens naturally because nPts is capped at 2).
            pts[nPts++] = tri.verts[i];
            return;
        }
        if (sj == 0) {
            // Vertex j is exactly on the plane.
            pts[nPts++] = tri.verts[j];
            return;
        }
        if (si != sj) {
            // Normal case: edge truly crosses the plane.  Interpolate.
            pts[nPts++] = lerp(tri.verts[i], d[i], tri.verts[j], d[j]);
        }
    };

    tryEdge(0, 1);
    tryEdge(1, 2);
    tryEdge(2, 0);

    // ── Emit segment ──────────────────────────────────────────────────────────
    if (nPts == 2) {
        // Guard against degenerate zero-length segments (both endpoints equal).
        // These arise from zero-area triangles or precision edge cases.
        // A zero-length segment would create a "spike" in the chained polygon.
        const Vec3 delta = pts[1] - pts[0];
        const float lenSq = delta.x*delta.x + delta.y*delta.y + delta.z*delta.z;
        if (lenSq > 1e-12f) {
            out.push_back({pts[0], pts[1]});
        }
    }
    // nPts == 1 means a tangent touch at a single vertex — no area crossing,
    // so we emit nothing.  nPts == 0 would be caught by the early exit above.
}

// ─────────────────────────────────────────────────────────────────────────────
// Slicer::slice — main entry point
//
// Strategy:
//   1. Determine the Z range of the mesh from its bounding box.
//   2. Generate a list of Z plane heights spaced `thickness` apart, starting
//      at zMin + thickness/2 (centred in the first layer, not flush with
//      the bottom face which could produce only tangent-touch segments).
//   3. For each Z plane, iterate all triangles and collect segments.
//   4. Call the progress callback after each layer.
// ─────────────────────────────────────────────────────────────────────────────
std::vector<Layer> Slicer::slice(const Mesh& mesh,
                                 const SliceParams& params,
                                 ProgressCallback cb) const
{
    std::vector<Layer> result;

    if (mesh.isEmpty()) return result;

    const float zMin      = mesh.bounds.zMin();
    const float zMax      = mesh.bounds.zMax();
    const float thickness = params.thickness;

    // Safety: ensure thickness is sensible (> 0).
    if (thickness <= 0.f) return result;

    // ── Build the list of Z planes ────────────────────────────────────────────
    // Start half a slice above the bottom surface so the first layer is
    // centred in its slice volume (avoids artefacts on flat-bottomed meshes).
    std::vector<float> zPlanes;
    for (float z = zMin + thickness * 0.5f; z < zMax; z += thickness) {
        zPlanes.push_back(z);
    }

    const int total = static_cast<int>(zPlanes.size());
    result.reserve(total);

    // ── Main slice loop ───────────────────────────────────────────────────────
    for (int li = 0; li < total; ++li) {
        const float z = zPlanes[li];
        Layer layer;
        layer.z = z;

        // Reserve a rough estimate of segments per layer.
        // For a dense mesh, roughly sqrt(N) triangles intersect each plane.
        // This is just a heuristic to reduce early reallocations.
        layer.segments.reserve(256);

        // ── Inner loop: test every triangle against this Z plane ──────────────
        for (const Triangle& tri : mesh.triangles) {
            // Compute signed distances once per triangle per plane.
            // d[i] > 0 means vertex i is above the plane.
            // d[i] < 0 means vertex i is below the plane.
            std::array<float, 3> d = {
                tri.verts[0].z - z,
                tri.verts[1].z - z,
                tri.verts[2].z - z
            };

            // ── Cheap early exit (avoids the function call overhead) ──────────
            // If all three vertices are strictly above OR strictly below the
            // plane, there's definitely no intersection.  This is the case for
            // the vast majority of triangles (those far from the current slice),
            // so this check pays for itself many times over.
            if ((d[0] > 0.f && d[1] > 0.f && d[2] > 0.f) ||
                (d[0] < 0.f && d[1] < 0.f && d[2] < 0.f))
            {
                continue;
            }

            // This triangle might intersect — call the detailed handler.
            intersectTriangle(tri, z, d, layer.segments);
        }

        result.push_back(std::move(layer));

        // Notify the UI.  The check `if (cb)` avoids calling a null function.
        if (cb) cb(li + 1, total);
    }

    return result;
}

} // namespace cppSlicer
