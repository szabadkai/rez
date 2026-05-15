// ─────────────────────────────────────────────────────────────────────────────
// test_geometry.cpp — tests for the small math/data-model layer
//
// These tests protect the primitives used by both the slicer and the 3D
// preview.  They are intentionally small: each test documents one expectation
// about the geometry vocabulary used everywhere else.
// ─────────────────────────────────────────────────────────────────────────────

#include <doctest/doctest.h>

#include "mesh.h"

using namespace cppSlicer;

TEST_CASE("Vec3 arithmetic adds, subtracts, and scales component-wise") {
    const Vec3 a{1.f, 2.f, 3.f};
    const Vec3 b{4.f, 6.f, 8.f};

    const Vec3 sum = a + b;
    CHECK(sum.x == doctest::Approx(5.f));
    CHECK(sum.y == doctest::Approx(8.f));
    CHECK(sum.z == doctest::Approx(11.f));

    const Vec3 delta = b - a;
    CHECK(delta.x == doctest::Approx(3.f));
    CHECK(delta.y == doctest::Approx(4.f));
    CHECK(delta.z == doctest::Approx(5.f));

    const Vec3 scaled = a * 2.f;
    CHECK(scaled.x == doctest::Approx(2.f));
    CHECK(scaled.y == doctest::Approx(4.f));
    CHECK(scaled.z == doctest::Approx(6.f));
}

TEST_CASE("dot, cross, length, and normalize match basic vector math") {
    const Vec3 x{1.f, 0.f, 0.f};
    const Vec3 y{0.f, 1.f, 0.f};

    CHECK(dot(x, y) == doctest::Approx(0.f));
    CHECK(dot(x, x) == doctest::Approx(1.f));

    const Vec3 z = cross(x, y);
    CHECK(z.x == doctest::Approx(0.f));
    CHECK(z.y == doctest::Approx(0.f));
    CHECK(z.z == doctest::Approx(1.f));

    const Vec3 v{3.f, 4.f, 0.f};
    CHECK(length(v) == doctest::Approx(5.f));

    const Vec3 unit = normalize(v);
    CHECK(length(unit) == doctest::Approx(1.f));
    CHECK(unit.x == doctest::Approx(0.6f));
    CHECK(unit.y == doctest::Approx(0.8f));
}

TEST_CASE("normalizing a zero vector returns a zero vector") {
    const Vec3 unit = normalize({0.f, 0.f, 0.f});

    CHECK(unit.x == doctest::Approx(0.f));
    CHECK(unit.y == doctest::Approx(0.f));
    CHECK(unit.z == doctest::Approx(0.f));
}

TEST_CASE("computeBounds scans every vertex in the mesh") {
    Mesh mesh;
    mesh.triangles = {
        Triangle{{Vec3{-1.f,  2.f,  0.f},
                  Vec3{ 3.f, -4.f,  5.f},
                  Vec3{ 0.f,  1.f, -2.f}}},
        Triangle{{Vec3{ 8.f,  0.f,  1.f},
                  Vec3{ 2.f,  7.f,  3.f},
                  Vec3{-5.f,  4.f,  6.f}}}
    };

    mesh.computeBounds();

    CHECK(mesh.bounds.xMin() == doctest::Approx(-5.f));
    CHECK(mesh.bounds.xMax() == doctest::Approx(8.f));
    CHECK(mesh.bounds.yMin() == doctest::Approx(-4.f));
    CHECK(mesh.bounds.yMax() == doctest::Approx(7.f));
    CHECK(mesh.bounds.zMin() == doctest::Approx(-2.f));
    CHECK(mesh.bounds.zMax() == doctest::Approx(6.f));
}

TEST_CASE("computeBounds leaves an empty mesh at zero bounds") {
    Mesh mesh;
    mesh.computeBounds();

    CHECK(mesh.bounds.xMin() == doctest::Approx(0.f));
    CHECK(mesh.bounds.xMax() == doctest::Approx(0.f));
    CHECK(mesh.bounds.yMin() == doctest::Approx(0.f));
    CHECK(mesh.bounds.yMax() == doctest::Approx(0.f));
    CHECK(mesh.bounds.zMin() == doctest::Approx(0.f));
    CHECK(mesh.bounds.zMax() == doctest::Approx(0.f));
}
