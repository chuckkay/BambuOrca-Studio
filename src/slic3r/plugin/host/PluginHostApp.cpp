// BambuOrca-Studio host.app bindings.
// Orca Cloud sign-in, Orca printer-agent ids, and the Orca build-commit header
// are not part of BambuOrca-Studio. app_info reports the fork version and Bambu
// account state only. is_signed_in stays false (no Orca Cloud hub).

#include "PluginHostBindings.hpp"

#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"

#include "slic3r/plugin/BambuOrcaPidT.hpp"
#include <pybind11/pybind11.h>

#include <stdexcept>
#include <string>

namespace py = pybind11;

namespace Slic3r::host_bindings {
namespace {

void require_main_thread(const char *function_name)
{
    if (!wxIsMainThread())
        throw std::runtime_error(std::string(function_name) + " must run on the UI thread");
}

GUI::Plater *current_plater()
{
    GUI::Plater *plater = GUI::wxGetApp().plater();
    if (plater == nullptr)
        throw std::runtime_error("Plater is not available yet");
    return plater;
}

py::dict app_info()
{
    require_main_thread("app_info");
    GUI::GUI_App &app = GUI::wxGetApp();
    py::dict out;
    out["version"]            = SLIC3R_VERSION;
    out["build"]              = std::string("BambuOrca-Studio");
    out["mode"]               = app.is_editor() ? "editor" : "gcode viewer";
    out["language"]           = std::string(app.current_language_code_safe().utf8_str());
    out["app_config_version"] = std::string();
    out["stealth_mode"]       = false;
    // Orca Cloud hub is not linked.
    out["is_signed_in"]       = false;
    out["is_bambu_signed_in"] = app.is_user_login();
    out["network_plugin_version"] = std::string();
    out["network_plugin_error"]   = std::string();
    return out;
}

} // namespace

void register_app(py::module_ &host)
{
    py::class_<GUI::Plater, std::unique_ptr<GUI::Plater, py::nodelete>>(host, "Plater")
        .def("model", static_cast<Model &(GUI::Plater::*)()>(&GUI::Plater::model),
             py::return_value_policy::reference_internal)
        .def("is_project_dirty", &GUI::Plater::is_project_dirty)
        .def("project_path", [](GUI::Plater &plater) {
            require_main_thread("project_path");
            return std::string(plater.get_project_filename(".3mf").utf8_str());
        });

    host.def("plater", &current_plater, py::return_value_policy::reference);
    host.def("model", []() -> Model & { return current_plater()->model(); }, py::return_value_policy::reference);
    host.def("preset_bundle", []() -> PresetBundle & {
        PresetBundle *bundle = GUI::wxGetApp().preset_bundle;
        if (bundle == nullptr)
            throw std::runtime_error("Preset bundle is not available yet");
        return *bundle;
    }, py::return_value_policy::reference);
    host.def("app_info", &app_info,
             "Running BambuOrca-Studio: version, mode, language. is_signed_in is always false "
             "(Orca Cloud is disabled). is_bambu_signed_in reflects the Bambu account.");
}

} // namespace Slic3r::host_bindings
