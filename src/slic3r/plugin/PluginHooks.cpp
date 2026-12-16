#include "PluginHooks.hpp"

#include "PluginManager.hpp"
#include "PluginResolver.hpp"
#include "PythonInterpreter.hpp"
#include "pluginTypes/slicingPipeline/SlicingPipelinePluginCapability.hpp"

#include "bambuorca/pipeline/BambuOrcaPipeline.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Exception.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/LifecycleEvents.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r_version.h"

#include <boost/log/trivial.hpp>

#include <exception>
#include <memory>
#include <string>

namespace Slic3r::plugin_hooks {
namespace {

const char *step_name(SlicingPipelineStepPlugin step)
{
    switch (step) {
    case SlicingPipelineStepPlugin::posSlice: return "posSlice";
    case SlicingPipelineStepPlugin::posPerimeters: return "posPerimeters";
    case SlicingPipelineStepPlugin::posEstimateCurledExtrusions: return "posEstimateCurledExtrusions";
    case SlicingPipelineStepPlugin::posPrepareInfill: return "posPrepareInfill";
    case SlicingPipelineStepPlugin::posInfill: return "posInfill";
    case SlicingPipelineStepPlugin::posIroning: return "posIroning";
    case SlicingPipelineStepPlugin::posContouring: return "posContouring";
    case SlicingPipelineStepPlugin::posSupportMaterial: return "posSupportMaterial";
    case SlicingPipelineStepPlugin::posDetectOverhangsForLift: return "posDetectOverhangsForLift";
    case SlicingPipelineStepPlugin::posSimplifyPath: return "posSimplifyPath";
    case SlicingPipelineStepPlugin::psWipeTower: return "psWipeTower";
    case SlicingPipelineStepPlugin::psSkirtBrim: return "psSkirtBrim";
    case SlicingPipelineStepPlugin::psGCodePostProcess: return "psGCodePostProcess";
    }
    return "Unknown";
}

// Manifest resolver: turns the bare capability name a preset stores into the full
// "name;uuid;capability" reference the dispatchers consume (OrcaSlicer 2.5.4,
// ConfigBase::collect_plugin_manifest / update_plugin_manifest).
void install_capability_resolver()
{
    ConfigBase::set_resolve_capability_fn([](const std::string &cap_name, const std::string &cap_type) {
        const auto ref = PluginManager::instance().resolve_capability_ref(cap_name, plugin_capability_type_from_string(cap_type));
        return ref ? create_full_ref(*ref) : std::string();
    });
}

// OrcaSlicer 2.5.4: only the capabilities the process preset lists in
// Others > Slicing Pipeline Plugin run, in the order listed.
bool run_configured_pipeline_caps(Print *print, const PrintObject *object, SlicingPipelineStepPlugin step,
                                  const ConfigOptionStrings *caps, const ConfigOptionStrings *plugs,
                                  const std::string &gcode_path, const std::string &host, const std::string &output_name,
                                  const DynamicPrintConfig *full_config)
{
    if (caps == nullptr || caps->values.empty())
        return false;
    bool ran = false;
    const bool post = step == SlicingPipelineStepPlugin::psGCodePostProcess;
    execute_capabilities_from_refs<SlicingPipelinePluginCapability>(
        *caps, plugs, PluginCapabilityType::SlicingPipeline,
        [&](std::shared_ptr<SlicingPipelinePluginCapability> cap, const PluginCapabilityRef &ref) {
            ran = true;
            ExecutionResult result;
            try {
                // The GIL is taken per capability, so it is released between capabilities.
                PythonGILState gil;
                if (!gil)
                    throw std::runtime_error("Python interpreter is shutting down");
                if (print != nullptr && print->canceled())
                    throw CanceledException();
                SlicingPipelineContext ctx;
                ctx.orca_version = SLIC3R_VERSION;
                ctx.step         = step;
                ctx.print        = post ? nullptr : print;
                ctx.object       = post ? nullptr : object;
                ctx.gcode_path   = gcode_path;
                ctx.host         = host;
                ctx.output_name  = output_name;
                ctx.full_config  = full_config;
                result           = cap->execute(ctx);
            } catch (const CanceledException &) {
                throw;
            } catch (const std::exception &ex) {
                throw SlicingError(std::string(post ? "G-code plugin '" : "Slicing pipeline plugin '") + ref.capability_name +
                                   "' error: " + ex.what());
            }
            if (result.status == PluginResult::FatalError)
                throw SlicingError(std::string(post ? "G-code plugin '" : "Slicing pipeline plugin '") + ref.capability_name +
                                   "' error: " + result.message);
            if (!result.message.empty())
                BOOST_LOG_TRIVIAL(info) << "Slicing pipeline plugin '" << ref.capability_name << "' [" << step_name(step)
                                        << "]: " << result.message;
        });
    return ran;
}

void install_lifecycle_event_hook()
{
    set_lifecycle_hook_fn([](LifecycleEvent event, const LifecycleEventContext &ctx) {
        PluginManager::instance().dispatch_lifecycle_event(event, ctx);
    });
}

void install_slicing_pipeline_hook()
{
    bambuorca_set_pipeline_step_hook([](Print &print, const PrintObject *object, SlicingPipelineStepPlugin step) {
        const auto *caps = print.config().option<ConfigOptionStrings>("slicing_pipeline_plugin");
        // "plugins" is a dynamic-only manifest key, so it is read off the full config.
        const auto *plugs = print.full_print_config().option<ConfigOptionStrings>("plugins");
        return run_configured_pipeline_caps(&print, object, step, caps, plugs, {}, {}, {}, nullptr);
    });
    bambuorca_set_gcode_post_hook([](const std::string &gcode_path, const std::string &host,
                                     const std::string &output_name, const DynamicPrintConfig &config) {
        run_configured_pipeline_caps(nullptr, nullptr, SlicingPipelineStepPlugin::psGCodePostProcess,
                                     config.option<ConfigOptionStrings>("slicing_pipeline_plugin"),
                                     config.option<ConfigOptionStrings>("plugins"), gcode_path, host, output_name, &config);
    });
}

} // namespace

void install()
{
    install_capability_resolver();
    install_lifecycle_event_hook();
    install_slicing_pipeline_hook();
}

void uninstall()
{
    ConfigBase::set_resolve_capability_fn(nullptr);
    set_lifecycle_hook_fn(nullptr);
    bambuorca_set_pipeline_step_hook(nullptr);
    bambuorca_set_gcode_post_hook(nullptr);
}

} // namespace Slic3r::plugin_hooks
