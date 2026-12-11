#include <catch2/catch.hpp>

#include <cmath>

#include "bambuorca/overhangs/MakeOverhangsPrintable.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ExPolygon.hpp"

using namespace Slic3r;

static ExPolygon axis_aligned_box(coord_t x0, coord_t y0, coord_t x1, coord_t y1)
{
    ExPolygon box;
    box.contour.points = {Point(x0, y0), Point(x1, y0), Point(x1, y1), Point(x0, y1)};
    return box;
}

TEST_CASE("Overhang support distance follows the layer angle", "[BambuOrca][Overhang]")
{
    // tan(45 degrees) * 0.2 mm = 0.2 mm. tan(55 degrees) * 0.2 mm is about 0.286 mm.
    REQUIRE(bambuorca_overhang_support_distance_mm(45.0, 0.2) == Approx(0.2));
    REQUIRE(bambuorca_overhang_support_distance_mm(55.0, 0.2) == Approx(0.285630).epsilon(0.001));
    REQUIRE(bambuorca_overhang_support_distance_mm(0.0, 0.2) == Approx(0.0).margin(1e-12));
}

TEST_CASE("Conical overhang pulls a steep upper layer back onto the layer below", "[BambuOrca][Overhang]")
{
    const coord_t mm = coord_t(scale_(1.0));
    // Lower layer is a 10 mm square. Upper layer extends 10 mm further in +X.
    const ExPolygon lower = axis_aligned_box(0, 0, 10 * mm, 10 * mm);
    const ExPolygon upper = axis_aligned_box(0, 0, 20 * mm, 10 * mm);
    const double scaled_offset = -double(scale_(1.0));

    const ExPolygons covered = bambuorca_offset_upper_for_overhang({lower}, {upper}, scaled_offset, 0.0);
    REQUIRE_FALSE(covered.empty());

    BoundingBox bounds;
    for (const ExPolygon &ex : covered)
        bounds.merge(ex.contour.bounding_box());
    // The 1 mm inset of the 20 mm upper square reaches about 19 mm, not the full 20 mm overhang.
    REQUIRE(bounds.max.x() > 18 * mm);
    REQUIRE(bounds.max.x() < 20 * mm);
    REQUIRE(bounds.min.x() > 0);
    REQUIRE(bounds.min.x() < 2 * mm);
}
