// ─────────────────────────────────────────────────────────────────────────────
// test_slicer.cpp — tests for plane/triangle intersection and layer generation
//
// These tests build tiny meshes directly in C++.  That keeps the tests focused
// on slicing math rather than file parsing, and makes each geometric case easy
// to see at a glance.
// ─────────────────────────────────────────────────────────────────────────────

#include <doctest/doctest.h>

#include "slicer.h"

using namespace cppSlicer;

namespace {

Mesh makeMesh(std::vector<Triangle> triangles) {
    Mesh mesh;
    mesh.triangles = std::move(triangles);
    mesh.computeBounds();
    return mesh;
}

// Unit cube with 12 triangles, spanning [0, 1] on every axis.
// Each face is split into two triangles.
Mesh makeUnitCube() {
    const Vec3 p000{0.f, 0.f, 0.f};
    const Vec3 p100{1.f, 0.f, 0.f};
    const Vec3 p110{1.f, 1.f, 0.f};
    const Vec3 p010{0.f, 1.f, 0.f};
    const Vec3 p001{0.f, 0.f, 1.f};
    const Vec3 p101{1.f, 0.f, 1.f};
    const Vec3 p111{1.f, 1.f, 1.f};
    const Vec3 p011{0.f, 1.f, 1.f};

    return makeMesh({
        // bottom and top
        Triangle{{p000, p100, p110}}, Triangle{{p000, p110, p010}},
        Triangle{{p001, p111, p101}}, Triangle{{p001, p011, p111}},

        // four vertical sides
        Triangle{{p000, p101, p100}}, Triangle{{p000, p001, p101}},
        Triangle{{p100, p111, p110}}, Triangle{{p100, p101, p111}},
        Triangle{{p110, p011, p010}}, Triangle{{p110, p111, p011}},
        Triangle{{p010, p001, p000}}, Triangle{{p010, p011, p001}}
    });
}

} // namespace

TEST_CASE("slicing an empty mesh returns no layers") {
    const Slicer slicer;
    const Mesh mesh;

    const std::vector<Layer> layers = slicer.slice(mesh, SliceParams{});

    CHECK(layers.empty());
}

TEST_CASE("non-positive thickness returns no layers") {
    const Slicer slicer;
    const Mesh cube = makeUnitCube();

    SliceParams params;
    params.thickness = 0.f;

    const std::vector<Layer> layers = slicer.slice(cube, params);

    CHECK(layers.empty());
}

TEST_CASE("a triangle crossing a slice plane produces one segment") {
    const Mesh mesh = makeMesh({
        Triangle{{Vec3{0.f, 0.f, 0.f},
                  Vec3{1.f, 0.f, 1.f},
                  Vec3{0.f, 1.f, 1.f}}}
    });

    SliceParams params;
    params.thickness = 1.f;  // one plane at z = 0.5

    const Slicer slicer;
    const std::vector<Layer> layers = slicer.slice(mesh, params);

    REQUIRE(layers.size() == 1);
    CHECK(layers[0].z == doctest::Approx(0.5f));
    CHECK(layers[0].segments.size() == 1);
}

TEST_CASE("a flat coplanar triangle is skipped instead of producing noisy edges") {
    const Mesh mesh = makeMesh({
        Triangle{{Vec3{0.f, 0.f, 0.f},
                  Vec3{1.f, 0.f, 0.f},
                  Vec3{0.f, 1.f, 0.f}}}
    });

    SliceParams params;
    params.thickness = 0.5f;

    const Slicer slicer;
    const std::vector<Layer> layers = slicer.slice(mesh, params);

    // The mesh has zero height, so no slice planes are generated.
    CHECK(layers.empty());
}

TEST_CASE("unit cube with 0.25 thickness produces four layers") {
    const Slicer slicer;
    const Mesh cube = makeUnitCube();

    SliceParams params;
    params.thickness = 0.25f;

    const std::vector<Layer> layers = slicer.slice(cube, params);

    REQUIRE(layers.size() == 4);
    CHECK(layers[0].z == doctest::Approx(0.125f));
    CHECK(layers[1].z == doctest::Approx(0.375f));
    CHECK(layers[2].z == doctest::Approx(0.625f));
    CHECK(layers[3].z == doctest::Approx(0.875f));
}

TEST_CASE("unit cube middle slice intersects the eight side-face triangles") {
    const Slicer slicer;
    const Mesh cube = makeUnitCube();

    SliceParams params;
    params.thickness = 1.f;  // one plane at z = 0.5

    const std::vector<Layer> layers = slicer.slice(cube, params);

    REQUIRE(layers.size() == 1);
    CHECK(layers[0].segments.size() == 8);
}
