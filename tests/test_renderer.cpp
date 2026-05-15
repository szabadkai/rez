// ─────────────────────────────────────────────────────────────────────────────
// test_renderer.cpp — tests for segment chaining and slice rasterisation
//
// We avoid pixel-perfect image comparison because antialiasing and platform
// rasterisers can differ slightly.  Instead these tests assert stable facts:
// dimensions, black background for empty layers, and presence of white pixels
// for a simple filled square.
// ─────────────────────────────────────────────────────────────────────────────

#include <doctest/doctest.h>

#include "slicerenderer.h"

using namespace cppSlicer;

namespace {

BoundingBox unitSquareBounds() {
    BoundingBox bounds;
    bounds.min = {0.f, 0.f, 0.f};
    bounds.max = {1.f, 1.f, 0.f};
    return bounds;
}

Layer squareLayer() {
    Layer layer;
    layer.z = 0.f;

    // Deliberately unordered, with mixed directions.  A useful chainer should
    // reconnect these into one loop anyway.
    layer.segments = {
        Segment{{1.f, 0.f, 0.f}, {1.f, 1.f, 0.f}},
        Segment{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
        Segment{{0.f, 1.f, 0.f}, {0.f, 0.f, 0.f}},
        Segment{{1.f, 1.f, 0.f}, {0.f, 1.f, 0.f}}
    };
    return layer;
}

int countWhitePixels(const QImage& image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qRed(image.pixel(x, y)) > 200 &&
                qGreen(image.pixel(x, y)) > 200 &&
                qBlue(image.pixel(x, y)) > 200)
            {
                ++count;
            }
        }
    }
    return count;
}

int countNonBlackPixels(const QImage& image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qRed(image.pixel(x, y)) != 0 ||
                qGreen(image.pixel(x, y)) != 0 ||
                qBlue(image.pixel(x, y)) != 0)
            {
                ++count;
            }
        }
    }
    return count;
}

} // namespace

TEST_CASE("chainSegments reconnects an unordered square into one polyline") {
    const std::vector<Polyline> polylines =
        SliceRenderer::chainSegments(squareLayer().segments);

    REQUIRE(polylines.size() == 1);
    CHECK(polylines[0].size() == 5);
    CHECK(polylines[0].front().x == doctest::Approx(polylines[0].back().x));
    CHECK(polylines[0].front().y == doctest::Approx(polylines[0].back().y));
}

TEST_CASE("chainSegments keeps disconnected contours separate") {
    const std::vector<Segment> segments = {
        Segment{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
        Segment{{10.f, 0.f, 0.f}, {11.f, 0.f, 0.f}}
    };

    const std::vector<Polyline> polylines = SliceRenderer::chainSegments(segments);

    CHECK(polylines.size() == 2);
}

TEST_CASE("chainSegments tolerates tiny endpoint mismatch") {
    const std::vector<Segment> segments = {
        Segment{{0.f, 0.f, 0.f}, {1.f, 0.f, 0.f}},
        Segment{{1.f + 0.00001f, 0.f, 0.f}, {1.f, 1.f, 0.f}}
    };

    const std::vector<Polyline> polylines =
        SliceRenderer::chainSegments(segments, 0.001f);

    REQUIRE(polylines.size() == 1);
    CHECK(polylines[0].size() == 3);
}

TEST_CASE("renderLayer preserves explicit image dimensions") {
    RenderParams params;
    params.imageWidth = 64;
    params.imageHeight = 32;

    const SliceRenderer renderer;
    const QImage image = renderer.renderLayer(squareLayer(), unitSquareBounds(), params);

    CHECK(image.width() == 64);
    CHECK(image.height() == 32);
}

TEST_CASE("renderLayer computes height from mesh aspect ratio") {
    BoundingBox bounds;
    bounds.min = {0.f, 0.f, 0.f};
    bounds.max = {2.f, 1.f, 0.f};

    RenderParams params;
    params.imageWidth = 100;
    params.imageHeight = 0;

    const SliceRenderer renderer;
    const QImage image = renderer.renderLayer(squareLayer(), bounds, params);

    CHECK(image.width() == 100);
    CHECK(image.height() == 50);
}

TEST_CASE("renderLayer keeps an empty layer black") {
    RenderParams params;
    params.imageWidth = 32;
    params.imageHeight = 32;

    const SliceRenderer renderer;
    const QImage image = renderer.renderLayer(Layer{}, unitSquareBounds(), params);

    CHECK(countNonBlackPixels(image) == 0);
}

TEST_CASE("renderLayer fills a simple square with white pixels") {
    RenderParams params;
    params.imageWidth = 64;
    params.imageHeight = 64;
    params.marginFrac = 0.f;

    const SliceRenderer renderer;
    const QImage image = renderer.renderLayer(squareLayer(), unitSquareBounds(), params);

    CHECK(countWhitePixels(image) > 0);
}
