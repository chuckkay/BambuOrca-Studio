#include "MakeOverhangsPrintable.hpp"

#include "ClipperUtils.hpp"
#include "Layer.hpp"
#include "Print.hpp"

#include <algorithm>

#include <boost/log/trivial.hpp>

namespace Slic3r {

ExPolygons bambuorca_offset_upper_for_overhang(const ExPolygons &current_layer, const ExPolygons &upper_layer,
                                                double scaled_negative_offset, double scaled_max_hole_area)
{
    ExPolygons upper = upper_layer;
    if (scaled_max_hole_area > 0.0) {
        for (const ExPolygon &layer_polygon : current_layer) {
            for (const Polygon &hole : layer_polygon.holes) {
                if (std::abs(hole.area()) >= scaled_max_hole_area)
                    continue;
                ExPolygon hole_poly(hole);
                ExPolygons hole_with_above = intersection_ex(upper, hole_poly);
                if (hole_with_above.empty())
                    continue;
                // The layer above completely covers this base hole. Cut it back out so
                // conical material does not seal the hole.
                if (xor_ex(hole_with_above, hole_poly).empty())
                    upper = diff_ex(upper, hole_poly);
            }
        }
    }
    return offset_ex(upper, scaled_negative_offset);
}

void PrintObject::apply_conical_overhang()
{
    // Preview "Overhang changes" data is rebuilt on every slice, so stale data never survives.
    for (Layer *layer : m_layers)
        layer->bambuorca_overhang_added.clear();

    if (m_layers.empty())
        return;

    const double conical_overhang_angle = this->config().make_overhang_printable_angle;
    if (conical_overhang_angle >= 90.0)
        return;

    const double max_hole_area = this->config().make_overhang_printable_hole_size;
    const double layer_thickness = m_config.layer_height.value;
    const double max_dist_from_lower_layer =
        bambuorca_overhang_support_distance_mm(conical_overhang_angle, layer_thickness);
    const double scaled_max_dist_from_lower_layer = -double(scale_(max_dist_from_lower_layer));
    const double scaled_max_hole_area = double(scale_(scale_(max_hole_area)));

    BOOST_LOG_TRIVIAL(info) << "BambuOrca: make overhangs printable, angle " << conical_overhang_angle
                            << " max hole area " << max_hole_area << " mm^2";

    for (auto it = m_layers.rbegin() + 1; it != m_layers.rend(); ++it) {
        m_print->throw_if_canceled();
        Layer *layer = *it;
        Layer *upper_layer = layer->upper_layer;
        if (upper_layer == nullptr || upper_layer->empty())
            continue;

        if (std::all_of(layer->regions().begin(), layer->regions().end(), [](const LayerRegion *region) {
                return region->slices.empty() || !region->region().config().make_overhang_printable;
            }))
            continue;

        // Offset the merged layer. Per-region offsets would open a gap on the boundary.
        ExPolygons upper_poly = union_ex(upper_layer->merged(float(SCALED_EPSILON)));
        ExPolygons current_poly = union_ex(layer->merged(float(SCALED_EPSILON)));
        upper_poly = bambuorca_offset_upper_for_overhang(current_poly, upper_poly, scaled_max_dist_from_lower_layer,
                                                          scaled_max_hole_area);

        // Everything this pass adds to the current layer (all regions), for the Preview overlay.
        ExPolygons layer_added;

        for (size_t region_id = 0; region_id < this->num_printing_regions(); ++region_id) {
            if (!upper_layer->regions()[region_id]->region().config().make_overhang_printable)
                continue;

            // PrintObject is a friend of Layer, so it can mutate the private region list.
            ExPolygons upper_region = to_expolygons(upper_layer->m_regions[region_id]->slices.surfaces);
            ExPolygons added = union_ex(intersection_ex(upper_region, upper_poly));
            added.erase(std::remove_if(added.begin(), added.end(),
                                        [&current_poly](const ExPolygon &ex) {
                                            return diff_ex(ex, current_poly).empty();
                                        }),
                        added.end());

            ExPolygons layer_polygons = to_expolygons(layer->m_regions[region_id]->slices.surfaces);
            layer->m_regions[region_id]->slices.set(union_ex(layer_polygons, added), stInternal);

            for (size_t other_region = 0; other_region < this->num_printing_regions(); ++other_region) {
                if (other_region == region_id)
                    continue;
                ExPolygons other = to_expolygons(layer->m_regions[other_region]->slices.surfaces);
                layer->m_regions[other_region]->slices.set(diff_ex(other, added, ApplySafetyOffset::Yes), stInternal);
            }

            layer_added.insert(layer_added.end(), added.begin(), added.end());
        }

        // Exact new material = what was added minus what the layer already had before this pass.
        if (!layer_added.empty())
            layer->bambuorca_overhang_added = diff_ex(union_ex(layer_added), current_poly);
    }
}

} // namespace Slic3r
