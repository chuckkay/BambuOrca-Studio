#ifndef BAMBUORCA_MAKE_OVERHANGS_PRINTABLE_HPP
#define BAMBUORCA_MAKE_OVERHANGS_PRINTABLE_HPP

#include "libslic3r/ExPolygon.hpp"

#include <cmath>

namespace Slic3r {

// Horizontal distance (mm) that a layer may overhang the layer below at `angle_deg`
// for the given layer height. 90 degrees allows any overhang (the caller skips
// the pass). 0 degrees allows none.
inline double bambuorca_overhang_support_distance_mm(double angle_deg, double layer_height_mm)
{
    constexpr double kPi = 3.14159265358979323846;
    return std::tan(angle_deg * kPi / 180.0) * layer_height_mm;
}

// Shrink `upper_layer` by `scaled_negative_offset` (a negative scaled distance) and
// cut base holes that the layer above completely covers when they are smaller than
// `scaled_max_hole_area`. The returned polygons are what the lower layer must cover
// so that steeper overhangs become printable conical material.
// Ported from OrcaSlicer PrintObject::apply_conical_overhang (v2.5.3).
ExPolygons bambuorca_offset_upper_for_overhang(const ExPolygons &current_layer,
                                                const ExPolygons &upper_layer,
                                                double            scaled_negative_offset,
                                                double            scaled_max_hole_area);

} // namespace Slic3r

#endif
