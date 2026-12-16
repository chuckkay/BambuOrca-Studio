// BambuOrca-Studio host.app bindings: OrcaSlicer 2.5.4's orca.host plater/model/preset_bundle,
// app_info, gl_info and selected_printer, on Bambu Studio's app.
// - is_signed_in is the Orca Cloud sign-in (Plugins dialog), is_bambu_signed_in the Bambu account.
// - network_plugin_version is the Bambu network plugin's version; Bambu Studio has no load-error
//   record, so network_plugin_error is always empty.
// - Every machine in Bambu Studio's device list is a Bambu printer ("bbl" agent).
// - build is the fork name and version (Bambu Studio has no build-commit header).

#include "PluginHostBindings.hpp"

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r_version.h"
#include "slic3r/GUI/DeviceManager.hpp"
#include "slic3r/GUI/DeviceCore/DevManager.h"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/OpenGLManager.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/Utils/NetworkAgent.hpp"
#if BAMBUORCA_PYTHON_PLUGINS
#include "slic3r/plugin/OrcaCloudServiceAgent.hpp"
#endif

#include "slic3r/plugin/BambuOrcaPidT.hpp"
#include <pybind11/pybind11.h>

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/optional/optional.hpp>

#include <wx/app.h>
#include <wx/thread.h>

#include <memory>
#include <stdexcept>
#include <string>

#ifndef BAMBUORCA_FORK_VERSION
#define BAMBUORCA_FORK_VERSION ""
#endif

namespace py = pybind11;

namespace Slic3r::host_bindings {
namespace {

GUI::GUI_App& current_app()
{
    if (wxTheApp == nullptr)
        throw std::runtime_error("BambuOrca-Studio is not initialized");
    return GUI::wxGetApp();
}

GUI::Plater* current_plater()
{
    GUI::Plater* plater = current_app().plater();
    if (plater == nullptr)
        throw std::runtime_error("Plater is not available");
    return plater;
}

PresetBundle* current_preset_bundle()
{
    PresetBundle* preset_bundle = current_app().preset_bundle;
    if (preset_bundle == nullptr)
        throw std::runtime_error("Preset bundle is not available");
    return preset_bundle;
}

// The plater and the device list are only safe to touch from the UI thread, and the 3MF export
// renders thumbnails, which needs the UI thread's GL context.
void require_main_thread(const char* function_name)
{
    if (!wxIsMainThread())
        throw std::runtime_error(std::string(function_name) + "() must be called from the UI thread");
}

void export_3mf_copy(GUI::Plater& plater, const std::string& path)
{
    require_main_thread("export_3mf_copy");
    if (!boost::iends_with(path, ".3mf"))
        throw py::value_error("export_3mf_copy() needs a path ending in .3mf");
    // The thumbnails are rendered by the 3D view, which may not exist yet while plugins load.
    if (!GUI::OpenGLManager::get_gl_info().is_detected())
        throw std::runtime_error("export_3mf_copy() needs the 3D view, which is not ready yet");
    // The file is written from C++, so raise the audit event Python's open(path, "w") raises: the
    // plugin gets the same deny list, permissions and prompt as for writing the file itself.
    if (PySys_Audit("open", "ssi", path.c_str(), "w", 0) < 0)
        throw py::error_already_set();
    if (!plater.export_3mf_copy(GUI::into_path(GUI::from_u8(path))))
        throw std::runtime_error("Failed to write " + path);
}

py::object gl_info()
{
    const GUI::OpenGLManager::GLInfo& info = GUI::OpenGLManager::get_gl_info();
    if (!info.is_detected())
        return py::none();
    py::dict out;
    out["vendor"]       = info.get_vendor();
    out["renderer"]     = info.get_renderer();
    out["version"]      = info.get_version();
    out["glsl_version"] = info.get_glsl_version();
    // Bambu Studio creates its wxGLContext without core-profile attributes (compatibility profile).
    out["core_profile"] = false;
    return std::move(out);
}

py::dict app_info()
{
    GUI::GUI_App& app = current_app();
    // The app config has no lock of its own; the UI thread is where it is written.
    require_main_thread("app_info");
    py::dict out;
    out["version"]  = SLIC3R_VERSION;
    out["build"]    = std::string("BambuOrca-Studio ") + BAMBUORCA_FORK_VERSION;
    out["mode"]     = app.is_editor() ? "editor" : "gcode viewer";
    out["language"] = GUI::into_u8(app.current_language_code_safe());
    out["app_config_version"] = std::string();
    out["stealth_mode"]       = false;
#if BAMBUORCA_PYTHON_PLUGINS
    out["is_signed_in"]       = OrcaCloudServiceAgent::instance()->is_user_login();
#else
    out["is_signed_in"]       = false;
#endif
    out["is_bambu_signed_in"] = app.is_user_login();
    out["network_plugin_version"] = app.getAgent() != nullptr ? NetworkAgent::get_version() : std::string();
    out["network_plugin_error"]   = std::string();
    return out;
}

py::object selected_printer()
{
    GUI::GUI_App& app = current_app();
    require_main_thread("selected_printer");
    DeviceManager* devices = app.getDeviceManager();
    MachineObject* machine = devices != nullptr ? devices->get_selected_machine() : nullptr;
    if (machine == nullptr)
        return py::none();
    // Agent, model, link and firmware only: no name, serial, address or access code.
    py::dict out;
    out["agent"]      = std::string("bbl");
    out["model_id"]   = machine->printer_type;
    out["connection"] = machine->connection_type();
    out["online"]     = machine->is_online();
    out["connected"]  = machine->is_connected();
    out["firmware"]   = machine->get_ota_version();
    return std::move(out);
}

} // namespace

void register_app(py::module_& host)
{
    py::class_<GUI::Plater, std::unique_ptr<GUI::Plater, py::nodelete>>(host, "Plater")
        .def("model", static_cast<Model& (GUI::Plater::*)()>(&GUI::Plater::model), py::return_value_policy::reference_internal)
        .def("is_project_dirty", &GUI::Plater::is_project_dirty)
        .def("is_presets_dirty", &GUI::Plater::is_presets_dirty)
        .def("inside_snapshot_capture", &GUI::Plater::inside_snapshot_capture)
        // Path the project was last opened from or saved to; empty while it has never been saved.
        .def("project_path", [](GUI::Plater& plater) {
            require_main_thread("project_path");
            return GUI::into_u8(plater.get_project_filename(".3mf"));
        })
        .def("export_3mf_copy", &export_3mf_copy, py::arg("path"),
             "Write the current project, unsaved changes included, to path as a 3MF copy. The project's "
             "file name and saved state are not changed, and the signed-in account is not written as the designer.");

    host.def("plater", &current_plater, py::return_value_policy::reference);
    host.def("model", []() -> Model& {
        return current_plater()->model();
    }, py::return_value_policy::reference);
    host.def("preset_bundle", &current_preset_bundle, py::return_value_policy::reference);
    host.def("app_info", &app_info,
             "The running app: version, build, mode, language, app_config_version (always empty here), stealth_mode, "
             "is_signed_in (Orca Cloud), is_bambu_signed_in (Bambu Cloud), network_plugin_version (empty when the Bambu "
             "network plugin is not loaded) and network_plugin_error (always empty in BambuOrca-Studio).");
    host.def("gl_info", &gl_info,
             "OpenGL vendor, renderer, version, glsl_version and core_profile of the 3D view; None before it has been created.");
    host.def("selected_printer", &selected_printer,
             "Agent, model_id, connection ('lan' or 'cloud'), online, connected and firmware of the printer selected in the "
             "device list; None when none is selected. Print hosts configured in the printer preset (OctoPrint and the like) "
             "are not in the device list.");
}

} // namespace Slic3r::host_bindings
