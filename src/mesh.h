#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// mesh.h — 3D geometry primitives and mesh file loaders
//
// This header defines the data model for a triangulated 3D mesh:
//
//   Vec3       — a 3-component floating-point vector (position or direction)
//   Triangle   — three Vec3 vertices forming one face of the mesh
//   BoundingBox — axis-aligned box that tightly encloses all vertices
//   Mesh        — the full collection of triangles + its bounding box,
//                 plus loaders for binary/ASCII STL and OBJ formats.
//
// Design choice — "pre-expanded" triangles (not indexed):
//   An indexed mesh stores unique vertices once and references them by index.
//   We instead store all three vertices directly inside each Triangle struct.
//   This uses more memory (3× Vec3 vs 1 index per vertex for shared verts)
//   but makes the slicer's inner loop simpler and more cache-friendly because
//   each triangle is a self-contained 36-byte record.  No pointer chasing.
// ─────────────────────────────────────────────────────────────────────────────

#include <array>    // std::array — fixed-size stack array
#include <cmath>    // std::sqrt — used by length() and normalize()
#include <string>   // std::string — for file paths and error messages
#include <vector>   // std::vector — dynamic array for triangle storage

namespace cppSlicer {

// ─────────────────────────────────────────────────────────────────────────────
// Vec3 — a minimal 3D vector / point type
//
// We only store float (32-bit) precision.  STL files use float natively and
// typical mesh coordinates fit comfortably in float range.  Using double would
// double memory use for no practical benefit in this application.
// ─────────────────────────────────────────────────────────────────────────────
struct Vec3 {
    float x = 0.f;
    float y = 0.f;
    float z = 0.f;

    // ── Arithmetic operators ──────────────────────────────────────────────────
    // These are defined inline (inside the struct body) so the compiler can
    // easily inline them at call sites — no function-call overhead.

    // Vector addition: used when summing weighted points during interpolation.
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }

    // Vector subtraction: used to compute edge direction vectors.
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }

    // Scalar multiplication: used for lerp — P + t*(Q-P) = P + t*delta.
    Vec3 operator*(float t)       const { return {x * t,   y * t,   z * t};   }
};

// ─────────────────────────────────────────────────────────────────────────────
// Vec3 free functions — dot product, cross product, length, normalise
//
// These are the four fundamental operations of 3D vector mathematics.
// They are defined as free functions (not member functions) because they
// take two vectors symmetrically — neither is more "important" than the
// other — and free functions make the call syntax read like the maths:
//   dot(a, b)  instead of  a.dot(b)
//
// All are marked `inline` so the compiler can fold them into call sites
// (same as the operator overloads inside the struct body).
// ─────────────────────────────────────────────────────────────────────────────

// Dot product (inner product): a·b = |a||b|cos(θ).
// Returns a scalar measuring how much two vectors point in the same direction.
// Positive = same hemisphere, zero = perpendicular, negative = opposite.
// Used everywhere: lighting (Lambert's cosine law), projections, hit testing.
inline float dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// Cross product: a×b = a vector perpendicular to both a and b.
// Its magnitude equals the area of the parallelogram formed by a and b.
// Direction follows the right-hand rule: curl fingers from a to b, thumb
// points in the direction of a×b.
// Used for: computing face normals, determining winding order.
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,   // x component
        a.z * b.x - a.x * b.z,   // y component
        a.x * b.y - a.y * b.x    // z component
    };
}

// Euclidean length (magnitude): |v| = √(x² + y² + z²).
inline float length(const Vec3& v) {
    return std::sqrt(dot(v, v));
}

// Normalise: return a unit vector (length 1) pointing in the same direction.
// If the input is (near-)zero-length, returns zero to avoid division by zero.
// Normalised vectors are essential for lighting calculations — the dot product
// of two unit vectors directly gives the cosine of the angle between them.
inline Vec3 normalize(const Vec3& v) {
    const float len = length(v);
    if (len < 1e-12f) return {0.f, 0.f, 0.f};
    const float inv = 1.f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

// ─────────────────────────────────────────────────────────────────────────────
// Triangle — one face of the mesh
//
// std::array<Vec3, 3> is a stack-allocated fixed-size array of exactly 3 Vec3.
// It has the same memory layout as Vec3[3] but with bounds checking in debug
// builds and range-for support.
// ─────────────────────────────────────────────────────────────────────────────
struct Triangle {
    std::array<Vec3, 3> verts;  // verts[0], verts[1], verts[2]
};

// ─────────────────────────────────────────────────────────────────────────────
// BoundingBox — axis-aligned bounding box (AABB)
//
// "Axis-aligned" means the box faces are parallel to the X, Y, Z planes.
// It is defined by just two corner points: the minimum (smallest xyz) and
// the maximum (largest xyz) over all vertices in the mesh.
//
// We use this to:
//   1. Determine the Z range for slicing (zMin → zMax)
//   2. Map world coordinates to pixel coordinates in the renderer
// ─────────────────────────────────────────────────────────────────────────────
struct BoundingBox {
    Vec3 min;  // component-wise minimum of all vertices
    Vec3 max;  // component-wise maximum of all vertices

    float zMin() const { return min.z; }
    float zMax() const { return max.z; }
    float xMin() const { return min.x; }
    float xMax() const { return max.x; }
    float yMin() const { return min.y; }
    float yMax() const { return max.y; }

    float width()  const { return max.x - min.x; }  // X extent
    float depth()  const { return max.y - min.y; }  // Y extent
    float height() const { return max.z - min.z; }  // Z extent
};

// ─────────────────────────────────────────────────────────────────────────────
// Mesh — the complete triangulated surface
// ─────────────────────────────────────────────────────────────────────────────
struct Mesh {
    std::vector<Triangle> triangles;  // all faces; may be millions
    BoundingBox           bounds;     // computed by computeBounds()

    // Returns true if no triangles have been loaded yet.
    bool isEmpty() const { return triangles.empty(); }

    // Recompute bounds by scanning all vertices.
    // Call this after loading is complete.
    void computeBounds();

    // ── File loaders ─────────────────────────────────────────────────────────
    // Both return true on success, or false with errMsg filled in on failure.
    // They both call computeBounds() internally before returning.

    // Load a binary or ASCII STL file.
    // STL (STereoLithography) is the most common 3D printing format.
    // It encodes every triangle as: one normal vector + 3 vertex vectors.
    // We ignore the normal (we don't need it for slicing) and read vertices only.
    bool loadSTL(const std::string& path, std::string& errMsg);

    // Load a Wavefront OBJ file using the tinyobjloader library.
    // OBJ is a text-based format that separates vertex positions from faces.
    // tinyobjloader handles triangulation of quads and n-gons automatically.
    bool loadOBJ(const std::string& path, std::string& errMsg);
};

} // namespace cppSlicer
