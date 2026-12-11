#include "PluginHooks.hpp"

#include "PluginManager.hpp"
#include "PythonInterpreter.hpp"
#include "pluginTypes/slicingPipeline/SlicingPipelinePluginCapability.hpp"

#include "bambuorca/pipeline/BambuOrcaPipeline.hpp"
#include "libslic3r/Exception.hpp"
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

// Every loaded, enabled slicing-pipeline capability runs. BambuOrca does not
// use Orca's preset "plugins" picker or the Orca Cloud catalog.
bool run_loaded_pipeline_caps(Print &print, const PrintObject *object, SlicingPipelineStepPlugin step,
                              const std::string &gcode_path, const std::string &host, const std::string &output_name,
                              const DynamicPrintConfig *full_config)
{
    const auto capabilities = PluginManager::instance().get_plugin_capabilities(
        "", PluginCapabilityType::SlicingPipeline, /*only_enabled=*/true);
    bool ran = false;
    for (const std::shared_ptr<PluginCapabilityInterface> &base : capabilities) {
        auto cap = std::dynamic_pointer_cast<SlicingPipelinePluginCapability>(base);
        if (!cap)
            continue;
        ran = true;
        ExecutionResult result;
        try {
            PythonGILState gil;
            if (!gil)
                throw std::runtime_error("Python interpreter is shutting down");
            if (print.canceled())
                throw CanceledException();
            SlicingPipelineContext ctx;
            ctx.orca_version = SLIC3R_VERSION;
            ctx.step         = step;
            ctx.print        = (step == SlicingPipelineStepPlugin::psGCodePostProcess) ? nullptr : &print;
            ctx.object       = (step == SlicingPipelineStepPlugin::psGCodePostProcess) ? nullptr : object;
            ctx.gcode_path   = gcode_path;
            ctx.host         = host;
            ctx.output_name  = output_name;
            ctx.full_config  = full_config;
            result           = cap->execute(ctx);
        } catch (const CanceledException &) {
            throw;
        } catch (const std::exception &ex) {
            throw SlicingError(std::string("Slicing pipeline plugin '") + cap->get_name() + "' error: " + ex.what());
        }
        if (result.status == PluginResult::FatalError)
            throw SlicingError(std::string("Slicing pipeline plugin '") + cap->get_name() + "' error: " + result.message);
        if (!result.message.empty())
            BOOST_LOG_TRIVIAL(info) << "Slicing pipeline plugin '" << cap->get_name() << "' [" << step_name(step)
                                    << "]: " << result.message;
    }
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
        return run_loaded_pipeline_caps(print, object, step, {}, {}, {}, nullptr);
    });
    bambuorca_set_gcode_post_hook([](const std::string &gcode_path, const std::string &host,
                                     const std::string &output_name, const DynamicPrintConfig &config) {
        // G-code post-process has no live Print. Pass a dummy canceled Print by
        // running capabilities with a null print pointer inside the helper via
        // a stack Print is not available here, so call the capability loop with
        // a local flag through the same function using a static no-op Print is
        // avoided: invoke capabilities directly.
        const auto capabilities = PluginManager::instance().get_plugin_capabilities(
            "", PluginCapabilityType::SlicingPipeline, /*only_enabled=*/true);
        for (const std::shared_ptr<PluginCapabilityInterface> &base : capabilities) {
            auto cap = std::dynamic_pointer_cast<SlicingPipelinePluginCapability>(base);
            if (!cap)
                continue;
            try {
                PythonGILState gil;
                if (!gil)
                    throw std::runtime_error("Python interpreter is shutting down");
                SlicingPipelineContext ctx;
                ctx.orca_version = SLIC3R_VERSION;
                ctx.step         = SlicingPipelineStepPlugin::psGCodePostProcess;
                ctx.gcode_path   = gcode_path;
                ctx.host         = host;
                ctx.output_name  = output_name;
                ctx.full_config  = &config;
                ExecutionResult result = cap->execute(ctx);
                if (result.status == PluginResult::FatalError)
                    throw SlicingError(std::string("G-code plugin '") + cap->get_name() + "' error: " + result.message);
                if (!result.message.empty())
                    BOOST_LOG_TRIVIAL(info) << "G-code plugin '" << cap->get_name() << "': " << result.message;
            } catch (const SlicingError &) {
                throw;
            } catch (const std::exception &ex) {
                throw SlicingError(std::string("G-code plugin error: ") + ex.what());
            }
        }
    });
}

} // namespace

void install()
{
    install_lifecycle_event_hook();
    install_slicing_pipeline_hook();
}

void uninstall()
{
    set_lifecycle_hook_fn(nullptr);
    bambuorca_set_pipeline_step_hook(nullptr);
    bambuorca_set_gcode_post_hook(nullptr);
}

} // namespace Slic3r::plugin_hooks
