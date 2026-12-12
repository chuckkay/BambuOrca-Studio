#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <random>
#include <thread>

#include "noise.h"
#include "libslic3r/Algorithm/LineSegmentation/LineSegmentation.hpp"
#include "libslic3r/Arachne/utils/ExtrusionJunction.hpp"
#include "libslic3r/Arachne/utils/ExtrusionLine.hpp"
#include "libslic3r/PerimeterGenerator.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/PrintConfig.hpp"

#include "FuzzySkin.hpp"

namespace Slic3r {

// Produces a random value between 0 and 1. Thread-safe.
static double random_value()
{
    thread_local std::random_device rd;
    thread_local std::mt19937                           gen(rd.entropy() > 0 ? rd() : std::hash<std::thread::id>()(std::this_thread::get_id()));
    thread_local std::uniform_real_distribution<double> dist(0.0, 1.0);
    return dist(gen);
}

// Classic uniform random noise for fuzzy skin (backward compatible)
class UniformNoise : public noise::module::Module {
public:
    UniformNoise() : Module(GetSourceModuleCount()) {}
    int GetSourceModuleCount() const override { return 0; }
    double GetValue(double, double, double) const override { return random_value() * 2. - 1.; }
};

static std::unique_ptr<noise::module::Module> get_noise_module(const PrintRegionConfig &cfg)
{
    const NoiseType type = cfg.fuzzy_skin_noise_type.value;
    const double    scale = std::max(0.01, (double)cfg.fuzzy_skin_scale.value);
    if (type == NoiseType::Perlin) {
        auto m = std::make_unique<noise::module::Perlin>();
        m->SetFrequency(1. / scale);
        m->SetOctaveCount(cfg.fuzzy_skin_octaves.value);
        m->SetPersistence(cfg.fuzzy_skin_persistence.value);
        return m;
    }
    if (type == NoiseType::Billow) {
        auto m = std::make_unique<noise::module::Billow>();
        m->SetFrequency(1. / scale);
        m->SetOctaveCount(cfg.fuzzy_skin_octaves.value);
        m->SetPersistence(cfg.fuzzy_skin_persistence.value);
        return m;
    }
    if (type == NoiseType::RidgedMulti) {
        auto m = std::make_unique<noise::module::RidgedMulti>();
        m->SetFrequency(1. / scale);
        m->SetOctaveCount(cfg.fuzzy_skin_octaves.value);
        return m;
    }
    if (type == NoiseType::Voronoi) {
        auto m = std::make_unique<noise::module::Voronoi>();
        m->SetFrequency(1. / scale);
        m->SetDisplacement(1.0);
        return m;
    }
    return std::make_unique<UniformNoise>();
}


// ---------------------------------------------------------------------------
// BambuOrca: Ripple fuzzy skin noise, ported from OrcaSlicer v2.5.3
// (src/libslic3r/Feature/FuzzySkin/FuzzySkin.cpp). Deterministic sine-wave
// displacement driven by the cumulative arc length along the path, so the wave
// period is uniform regardless of the outline's shape. The anchor (where the wave
// peaks at zero phase shift) is the leftmost Y=0 crossing of the outline, which
// keeps the pattern aligned across layers. Phase shift per layer group:
//   period_index = layer_id / layers_between_ripple_offset
//   phase_shift  = period_index * (ripple_offset / 100) * 2*pi
// ---------------------------------------------------------------------------
static double ripple_phase_shift_rad(const PrintRegionConfig &config, size_t layer_idx)
{
    const double ripple_offset = config.fuzzy_skin_ripple_offset.value;
    const int    layers_between = config.fuzzy_skin_layers_between_ripple_offset.value;
    if (ripple_offset == 0.0 || layers_between <= 0)
        return 0.0;
    const size_t period_index = layer_idx / size_t(std::max(layers_between, 1));
    const double raw_shift    = double(period_index) * (ripple_offset / 100.0) * (2.0 * M_PI);
    return std::fmod(raw_shift, 2.0 * M_PI);
}

// Arc length (mm) of the visual anchor along the polyline. When !closed the last
// point is not joined back to the first (open painted segment).
static double ripple_anchor_arc_mm(const Points &poly, bool closed)
{
    const size_t np    = poly.size();
    const size_t nsegs = closed ? np : (np > 0 ? np - 1 : 0);

    Vec2d anchor_world(std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
    bool  found_crossing = false;
    for (size_t i = 0; i < nsegs; ++i) {
        const double ya = unscale<double>(poly[i].y());
        const double yb = unscale<double>(poly[(i + 1) % np].y());
        if ((ya <= 0.0 && yb >= 0.0) || (ya >= 0.0 && yb <= 0.0)) {
            const double t       = (std::abs(yb - ya) < 1e-9) ? 0.0 : ya / (ya - yb);
            const double x_cross = unscale<double>(poly[i].x()) +
                                   std::max(0.0, std::min(1.0, t)) * (unscale<double>(poly[(i + 1) % np].x()) - unscale<double>(poly[i].x()));
            if (!found_crossing || x_cross < anchor_world.x()) {
                anchor_world   = Vec2d(x_cross, 0.0);
                found_crossing = true;
            }
        }
    }
    if (!found_crossing) {
        double best_abs_y = std::numeric_limits<double>::max();
        for (const Point &p : poly) {
            const double ay = std::abs(unscale<double>(p.y()));
            if (ay < best_abs_y) {
                best_abs_y   = ay;
                anchor_world = Vec2d(unscale<double>(p.x()), unscale<double>(p.y()));
            }
        }
    }

    double anchor_arc_mm = 0.0;
    double best_dist_sq  = std::numeric_limits<double>::max();
    double accum_mm      = 0.0;
    for (size_t i = 0; i < nsegs; ++i) {
        const Vec2d  pa_mm(unscale<double>(poly[i].x()), unscale<double>(poly[i].y()));
        const Vec2d  pb_mm(unscale<double>(poly[(i + 1) % np].x()), unscale<double>(poly[(i + 1) % np].y()));
        const Vec2d  seg     = pb_mm - pa_mm;
        const double seg_len = seg.norm();
        if (seg_len > 1e-9) {
            const double t       = std::max(0.0, std::min(1.0, (anchor_world - pa_mm).dot(seg) / (seg_len * seg_len)));
            const double dist_sq = (pa_mm + seg * t - anchor_world).squaredNorm();
            if (dist_sq < best_dist_sq) {
                best_dist_sq  = dist_sq;
                anchor_arc_mm = accum_mm + t * seg_len;
            }
        }
        accum_mm += seg_len;
    }
    return anchor_arc_mm;
}

static void fuzzy_polyline_ripple(Points &poly, bool closed, const PrintRegionConfig &config, size_t layer_idx)
{
    const double amplitude    = config.fuzzy_skin_thickness.value;
    const double N            = double(config.fuzzy_skin_ripples_per_layer.value);
    const double fill_step_mm = config.fuzzy_skin_point_distance.value;

    if (N <= 0.0 || fill_step_mm < 1e-6 || poly.size() < 3)
        return;

    const size_t np    = poly.size();
    const size_t nsegs = closed ? np : np - 1;
    double perimeter_mm = 0.0;
    for (size_t i = 0; i < nsegs; ++i)
        perimeter_mm += unscale<double>((poly[(i + 1) % np] - poly[i]).cast<double>().norm());
    if (perimeter_mm < 1e-6)
        return;

    const double anchor_arc_mm   = ripple_anchor_arc_mm(poly, closed);
    const double phase_at_anchor = M_PI * 2.0 + ripple_phase_shift_rad(config, layer_idx);
    auto arc_phase = [&](double arc_mm) -> double { return N * (2.0 * M_PI) * (arc_mm - anchor_arc_mm) / perimeter_mm + phase_at_anchor; };

    Points out;
    out.reserve(size_t(perimeter_mm / fill_step_mm) + np * 2);
    if (!closed)
        out.emplace_back(poly.front());

    double accum_mm = 0.0;
    for (size_t i = 0; i < nsegs; ++i) {
        const Point &p0      = poly[i];
        const Point &p1      = poly[(i + 1) % np];
        const Vec2d  seg     = (p1 - p0).cast<double>();
        const double seg_len = seg.norm();
        if (seg_len < EPSILON)
            continue;
        const double seg_len_mm = unscale<double>(seg_len);
        const Vec2d  seg_perp   = perp(Vec2d(seg / seg_len));
        const double seg_end_mm = accum_mm + seg_len_mm;
        const double first_s    = std::ceil(accum_mm / fill_step_mm) * fill_step_mm;
        for (double s = first_s; s < seg_end_mm; s += fill_step_mm) {
            const double t    = (s - accum_mm) / seg_len_mm;
            const double disp = std::sin(arc_phase(s)) * amplitude;
            const Point  pt   = p0 + (seg * t).cast<coord_t>();
            out.emplace_back(pt + (seg_perp * scale_(disp)).cast<coord_t>());
        }
        accum_mm = seg_end_mm;
    }
    if (!closed)
        out.emplace_back(poly.back());

    while (out.size() < 3)
        out.emplace_back(poly[poly.size() - 2]);
    if (out.size() >= 3)
        poly = std::move(out);
}

static void fuzzy_extrusion_line_ripple(Arachne::ExtrusionLine &ext_line, const PrintRegionConfig &config, size_t layer_idx)
{
    Arachne::ExtrusionJunctions &ext_lines = ext_line.junctions;
    const double amplitude    = config.fuzzy_skin_thickness.value;
    const double N            = double(config.fuzzy_skin_ripples_per_layer.value);
    const double fill_step_mm = config.fuzzy_skin_point_distance.value;
    if (N <= 0.0 || fill_step_mm < 1e-6 || ext_lines.size() < 3)
        return;

    Points poly;
    poly.reserve(ext_lines.size());
    for (const Arachne::ExtrusionJunction &j : ext_lines)
        poly.push_back(j.p);

    // A closed Arachne loop repeats its first junction at the end, so walking consecutive
    // junctions already covers the whole loop.
    const size_t np           = poly.size();
    double       perimeter_mm = 0.0;
    for (size_t i = 0; i + 1 < np; ++i)
        perimeter_mm += unscale<double>((poly[i + 1] - poly[i]).cast<double>().norm());
    if (perimeter_mm < 1e-6)
        return;

    const double anchor_arc_mm   = ripple_anchor_arc_mm(poly, false);
    const double phase_at_anchor = M_PI * 2.0 + ripple_phase_shift_rad(config, layer_idx);
    auto arc_phase = [&](double arc_mm) -> double { return N * (2.0 * M_PI) * (arc_mm - anchor_arc_mm) / perimeter_mm + phase_at_anchor; };

    Arachne::ExtrusionJunctions out;
    out.reserve(size_t(perimeter_mm / fill_step_mm) + np * 2);
    const bool closed = ext_line.is_closed;
    if (!closed)
        out.emplace_back(ext_lines.front());

    double accum_mm = 0.0;
    for (size_t i = 0; i + 1 < np; ++i) {
        const Arachne::ExtrusionJunction &j0 = ext_lines[i];
        const Arachne::ExtrusionJunction &j1 = ext_lines[i + 1];
        const Vec2d  seg     = (j1.p - j0.p).cast<double>();
        const double seg_len = seg.norm();
        if (seg_len < EPSILON)
            continue;
        const double seg_len_mm = unscale<double>(seg_len);
        const Vec2d  seg_perp   = perp(Vec2d(seg / seg_len));
        const double seg_end_mm = accum_mm + seg_len_mm;
        const double first_s    = std::ceil(accum_mm / fill_step_mm) * fill_step_mm;
        for (double s = first_s; s < seg_end_mm; s += fill_step_mm) {
            const double t    = (s - accum_mm) / seg_len_mm;
            const double disp = std::sin(arc_phase(s)) * amplitude;
            const Point  pt   = j0.p + (seg * t).cast<coord_t>();
            out.emplace_back(pt + (seg_perp * scale_(disp)).cast<coord_t>(), j1.w, j1.perimeter_index);
        }
        accum_mm = seg_end_mm;
    }

    if (!closed)
        out.emplace_back(ext_lines.back());

    while (out.size() < 3) {
        size_t point_idx = ext_lines.size() - 2;
        out.emplace_back(ext_lines[point_idx].p, ext_lines[point_idx].w, ext_lines[point_idx].perimeter_index);
        if (point_idx == 0)
            break;
        --point_idx;
    }
    if (out.size() >= 3)
        ext_lines = std::move(out);
}

void fuzzy_polyline(Points &poly, bool closed, coordf_t slice_z, const PrintRegionConfig &config, size_t layer_idx)
{
    if (config.fuzzy_skin_noise_type.value == NoiseType::Ripple) {
        fuzzy_polyline_ripple(poly, closed, config, layer_idx);
        return;
    }
    const double thickness     = scaled<double>(config.fuzzy_skin_thickness.value);
    const double point_distance = scaled<double>(config.fuzzy_skin_point_distance.value);
    const double min_dist_between_points = point_distance * 3. / 4.;
    const double range_random_point_dist = point_distance / 2.;
    double       dist_left_over           = random_value() * (min_dist_between_points / 2.);

    std::unique_ptr<noise::module::Module> noise = get_noise_module(config);

    Points out;
    out.reserve(poly.size());
    Point *p0 = closed ? &poly.back() : &poly.front();
    for (auto it_pt1 = closed ? poly.begin() : std::next(poly.begin()); it_pt1 != poly.end(); ++it_pt1) {
        Point &p1 = *it_pt1;
        Vec2d  p0p1      = (p1 - *p0).cast<double>();
        double p0p1_size = p0p1.norm();
        double p0pa_dist = dist_left_over;
        for (; p0pa_dist < p0p1_size; p0pa_dist += min_dist_between_points + random_value() * range_random_point_dist) {
            Point pa = *p0 + (p0p1 * (p0pa_dist / p0p1_size)).cast<coord_t>();
            double r = noise->GetValue(unscale<double>(pa.x()), unscale<double>(pa.y()), slice_z) * thickness;
            out.emplace_back(pa + (perp(p0p1).cast<double>().normalized() * r).cast<coord_t>());
        }
        dist_left_over = p0pa_dist - p0p1_size;
        p0             = &p1;
    }

    while (out.size() < 3) {
        size_t point_idx = poly.size() - 2;
        out.emplace_back(poly[point_idx]);
        if (point_idx == 0) break;
        --point_idx;
    }
    if (out.size() >= 3)
        poly = std::move(out);
}

void fuzzy_polygon(Polygon &polygon, coordf_t slice_z, const PrintRegionConfig &config, size_t layer_idx)
{
    fuzzy_polyline(polygon.points, true, slice_z, config, layer_idx);
}

void fuzzy_extrusion_line(Arachne::ExtrusionLine &ext_lines, coordf_t slice_z, const PrintRegionConfig &config, size_t layer_idx)
{
    if (config.fuzzy_skin_noise_type.value == NoiseType::Ripple) {
        fuzzy_extrusion_line_ripple(ext_lines, config, layer_idx);
        return;
    }
    const double thickness       = scaled<double>(config.fuzzy_skin_thickness.value);
    const double point_distance = scaled<double>(config.fuzzy_skin_point_distance.value);
    const double min_dist_between_points = point_distance * 3. / 4.;
    const double range_random_point_dist = point_distance / 2.;
    const double min_extrusion_width    = scaled<double>(0.01); // minimum line width (mm) for Extrusion/Combined
    double       dist_left_over         = random_value() * (min_dist_between_points / 2.);

    std::unique_ptr<noise::module::Module> noise = get_noise_module(config);
    const FuzzySkinMode mode = config.fuzzy_skin_mode.value;

    Arachne::ExtrusionJunction *p0 = &ext_lines.front();
    Arachne::ExtrusionJunctions out;
    out.reserve(ext_lines.size());
    for (auto &p1 : ext_lines) {
        if (p0->p == p1.p) {
            out.emplace_back(p1.p, p1.w, p1.perimeter_index);
            continue;
        }
        Vec2d  p0p1      = (p1.p - p0->p).cast<double>();
        double p0p1_size = p0p1.norm();
        double p0pa_dist = dist_left_over;
        for (; p0pa_dist < p0p1_size; p0pa_dist += min_dist_between_points + random_value() * range_random_point_dist) {
            Point  pa = p0->p + (p0p1 * (p0pa_dist / p0p1_size)).cast<coord_t>();
            double r  = noise->GetValue(unscale<double>(pa.x()), unscale<double>(pa.y()), slice_z) * thickness;
            Vec2d  perp_n = perp(p0p1).cast<double>().normalized();
            switch (mode) {
                case FuzzySkinMode::Displacement:
                    out.emplace_back(pa + (perp_n * r).cast<coord_t>(), p1.w, p1.perimeter_index);
                    break;
                case FuzzySkinMode::Extrusion:
                    out.emplace_back(pa, std::max(p1.w + r + min_extrusion_width, min_extrusion_width), p1.perimeter_index);
                    break;
                case FuzzySkinMode::Combined: {
                    double rad = std::max(p1.w + r + min_extrusion_width, min_extrusion_width);
                    out.emplace_back(pa + (perp_n * ((rad - p1.w) / 2.)).cast<coord_t>(), rad, p1.perimeter_index);
                    break;
                }
            }
        }
        dist_left_over = p0pa_dist - p0p1_size;
        p0             = &p1;
    }

    while (out.size() < 3) {
        size_t point_idx = ext_lines.size() - 2;
        out.emplace_back(ext_lines[point_idx].p, ext_lines[point_idx].w, ext_lines[point_idx].perimeter_index);
        if (point_idx == 0) {
            break;
        }

        --point_idx;
    }

    if (ext_lines.back().p == ext_lines.front().p) {
        out.front().p = out.back().p;
        out.front().w = out.back().w;
    }

    if (out.size() >= 3) {
        ext_lines.junctions = std::move(out);
    }
}

bool should_fuzzify(const PrintRegionConfig &config, const size_t layer_idx, const size_t perimeter_idx, const bool is_contour)
{
    const FuzzySkinType fuzzy_skin_type = config.fuzzy_skin.value;

    if (fuzzy_skin_type == FuzzySkinType::None || fuzzy_skin_type == FuzzySkinType::Disabled_fuzzy)
        return false;
    if (!config.fuzzy_skin_first_layer && layer_idx <= 0)
        return false;

    const bool fuzzify_contours = perimeter_idx == 0 || fuzzy_skin_type == FuzzySkinType::AllWalls;
    const bool fuzzify_holes    = fuzzify_contours && (fuzzy_skin_type == FuzzySkinType::All || fuzzy_skin_type == FuzzySkinType::AllWalls);

    return is_contour ? fuzzify_contours : fuzzify_holes;
}

Polygon apply_fuzzy_skin(const Polygon &polygon, const PrintRegionConfig &base_config, const PerimeterRegions &perimeter_regions, size_t layer_idx, size_t perimeter_idx, bool is_contour, coordf_t slice_z)
{
    using namespace Slic3r::Algorithm::LineSegmentation;

    auto apply_fuzzy_skin_on_polygon = [&](const Polygon &polygon, const PrintRegionConfig &config) -> Polygon {
        if (should_fuzzify(config, layer_idx, perimeter_idx, is_contour)) {
            Polygon fuzzified_polygon = polygon;
            fuzzy_polygon(fuzzified_polygon, slice_z, config, layer_idx);
            return fuzzified_polygon;
        }
        return polygon;
    };

    if (perimeter_regions.empty())
        return apply_fuzzy_skin_on_polygon(polygon, base_config);

    PolylineRegionSegments segments = polygon_segmentation(polygon, base_config, perimeter_regions);
    if (segments.size() == 1)
        return apply_fuzzy_skin_on_polygon(polygon, segments.front().config);

    Polygon fuzzified_polygon;
    for (PolylineRegionSegment &segment : segments) {
        const PrintRegionConfig &config = segment.config;
        if (should_fuzzify(config, layer_idx, perimeter_idx, is_contour))
            fuzzy_polyline(segment.polyline.points, false, slice_z, config, layer_idx);

        assert(!segment.polyline.empty());
        if (segment.polyline.empty()) {
            continue;
        } else if (!fuzzified_polygon.empty() && fuzzified_polygon.back() == segment.polyline.front()) {
            // Remove the last point to avoid duplicate points.
            fuzzified_polygon.points.pop_back();
        }

        Slic3r::append(fuzzified_polygon.points, std::move(segment.polyline.points));
    }

    assert(!fuzzified_polygon.empty());
    if (fuzzified_polygon.front() == fuzzified_polygon.back()) {
        // Remove the last point to avoid duplicity between the first and the last point.
        fuzzified_polygon.points.pop_back();
    }

    return fuzzified_polygon;
}

Arachne::ExtrusionLine apply_fuzzy_skin(const Arachne::ExtrusionLine &extrusion, const PrintRegionConfig &base_config, const PerimeterRegions &perimeter_regions, size_t layer_idx, size_t perimeter_idx, bool is_contour, coordf_t slice_z)
{
    using namespace Slic3r::Algorithm::LineSegmentation;
    using namespace Slic3r::Arachne;

    if (perimeter_regions.empty()) {
        if (should_fuzzify(base_config, layer_idx, perimeter_idx, is_contour)) {
            ExtrusionLine fuzzified_extrusion = extrusion;
            fuzzy_extrusion_line(fuzzified_extrusion, slice_z, base_config, layer_idx);
            return fuzzified_extrusion;
        }
        return extrusion;
    }

    ExtrusionRegionSegments segments = extrusion_segmentation(extrusion, base_config, perimeter_regions);
    ExtrusionLine           fuzzified_extrusion(extrusion.inset_idx, extrusion.is_odd, extrusion.is_closed);

    for (ExtrusionRegionSegment &segment : segments) {
        const PrintRegionConfig &config = segment.config;
        if (should_fuzzify(config, layer_idx, perimeter_idx, is_contour))
            fuzzy_extrusion_line(segment.extrusion, slice_z, config, layer_idx);

        assert(!segment.extrusion.empty());
        if (segment.extrusion.empty()) {
            continue;
        } else if (!fuzzified_extrusion.empty() && fuzzified_extrusion.back().p == segment.extrusion.front().p) {
            // Remove the last point to avoid duplicate points (We don't care if the width of both points is different.).
            fuzzified_extrusion.junctions.pop_back();
        }

        Slic3r::append(fuzzified_extrusion.junctions, std::move(segment.extrusion.junctions));
    }

    assert(!fuzzified_extrusion.empty());

    return fuzzified_extrusion;
}

} // namespace Slic3r::Feature::FuzzySkin::Feature::FuzzySkin