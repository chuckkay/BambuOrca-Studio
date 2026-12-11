#include "BambuOrcaPipeline.hpp"

#include "PrintConfig.hpp"

namespace Slic3r {
namespace {
BambuOrcaPipelineStepFn g_step_hook = nullptr;
BambuOrcaGcodePostFn    g_gcode_hook = nullptr;
}

void bambuorca_set_pipeline_step_hook(BambuOrcaPipelineStepFn fn) { g_step_hook = fn; }
void bambuorca_set_gcode_post_hook(BambuOrcaGcodePostFn fn) { g_gcode_hook = fn; }

bool bambuorca_fire_pipeline_step(Print &print, const PrintObject *object, SlicingPipelineStepPlugin step)
{
    if (g_step_hook == nullptr)
        return false;
    return g_step_hook(print, object, step);
}

void bambuorca_fire_gcode_post_process(const std::string &gcode_path, const std::string &host,
                                       const std::string &output_name, const DynamicPrintConfig &config)
{
    if (g_gcode_hook != nullptr)
        g_gcode_hook(gcode_path, host, output_name, config);
}

} // namespace Slic3r
