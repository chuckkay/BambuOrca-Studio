#ifndef BAMBUORCA_PIPELINE_HPP
#define BAMBUORCA_PIPELINE_HPP

#include <string>

namespace Slic3r {

class Print;
class PrintObject;
class DynamicPrintConfig;

// Values match OrcaSlicer 2.5.x SlicingPipelineStepPlugin so Python plugins
// can keep using orca.slicing.Step names. Steps that BambuOrca-Studio's pipeline
// does not have (curled-extrusion estimate, Z contouring, path simplify) are
// still named here but are never fired. See FORK_NOTES.md.
enum class SlicingPipelineStepPlugin {
    posSlice,
    posPerimeters,
    posEstimateCurledExtrusions,
    posPrepareInfill,
    posInfill,
    posIroning,
    posContouring,
    posSupportMaterial,
    posDetectOverhangsForLift,
    posSimplifyPath,
    psWipeTower,
    psSkirtBrim,
    psGCodePostProcess
};

// Returns true when a plugin actually ran, so the slice step can refresh the
// untyped-slice backup after a plugin mutates layer geometry.
bool bambuorca_fire_pipeline_step(Print &print, const PrintObject *object, SlicingPipelineStepPlugin step);

void bambuorca_fire_gcode_post_process(const std::string &gcode_path, const std::string &host,
                                       const std::string &output_name, const DynamicPrintConfig &config);

using BambuOrcaPipelineStepFn = bool (*)(Print &, const PrintObject *, SlicingPipelineStepPlugin);
using BambuOrcaGcodePostFn    = void (*)(const std::string &, const std::string &, const std::string &,
                                      const DynamicPrintConfig &);

void bambuorca_set_pipeline_step_hook(BambuOrcaPipelineStepFn fn);
void bambuorca_set_gcode_post_hook(BambuOrcaGcodePostFn fn);

} // namespace Slic3r

#endif
