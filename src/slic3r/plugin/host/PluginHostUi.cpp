// BambuOrca-Studio UI bindings.
// Native message boxes, plater notifications, and a wx progress dialog are
// available. Orca's HTML windows and dock panels are not ported; those calls
// raise RuntimeError so a plugin fails clearly instead of crashing.

#include "PluginHostUi.hpp"
#include "slic3r/GUI/I18N.hpp" // BAMBUORCA: _u8L / _L

#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"

#include "slic3r/plugin/BambuOrcaPidT.hpp"
#include <pybind11/pybind11.h>

#include <future>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>

#include <wx/msgdlg.h>
#include <wx/progdlg.h>

namespace py = pybind11;

namespace Slic3r {
namespace {

void run_on_ui(const std::function<void()> &fn)
{
    if (wxIsMainThread()) {
        fn();
        return;
    }
    if (wxTheApp == nullptr)
        throw std::runtime_error("UI is not running");
    std::promise<void> done;
    GUI::wxGetApp().CallAfter([&]() {
        try {
            fn();
            done.set_value();
        } catch (...) {
            done.set_exception(std::current_exception());
        }
    });
    done.get_future().get();
}

std::string ui_message(const std::string &text, const std::string &title, const std::string &buttons,
                       const std::string &icon)
{
    long style = wxOK;
    if (buttons == "ok_cancel")
        style = wxOK | wxCANCEL;
    else if (buttons == "yes_no")
        style = wxYES_NO;
    else if (buttons == "yes_no_cancel")
        style = wxYES_NO | wxCANCEL;
    if (icon == "warning")
        style |= wxICON_WARNING;
    else if (icon == "error")
        style |= wxICON_ERROR;
    else if (icon == "question")
        style |= wxICON_QUESTION;
    else
        style |= wxICON_INFORMATION;

    int answer = wxID_OK;
    run_on_ui([&]() {
        wxMessageDialog dialog(GUI::wxGetApp().plater(), wxString::FromUTF8(text), wxString::FromUTF8(title), style);
        answer = dialog.ShowModal();
    });
    switch (answer) {
    case wxID_YES: return "yes";
    case wxID_NO: return "no";
    case wxID_CANCEL: return "cancel";
    default: return "ok";
    }
}

struct ProgressSlot {
    wxProgressDialog *dialog = nullptr;
};

std::mutex g_progress_mutex;
int g_next_progress_id = 1;
std::map<int, ProgressSlot> g_progress;

int create_progress(const std::string &title, const std::string &message, int maximum)
{
    int id = 0;
    run_on_ui([&]() {
        auto *dialog = new wxProgressDialog(wxString::FromUTF8(title), wxString::FromUTF8(message), maximum,
                                            GUI::wxGetApp().plater(), wxPD_APP_MODAL | wxPD_AUTO_HIDE | wxPD_CAN_ABORT);
        std::lock_guard<std::mutex> lock(g_progress_mutex);
        id = g_next_progress_id++;
        g_progress[id].dialog = dialog;
    });
    return id;
}

void close_progress(int id)
{
    run_on_ui([&]() {
        std::lock_guard<std::mutex> lock(g_progress_mutex);
        auto it = g_progress.find(id);
        if (it == g_progress.end())
            return;
        if (it->second.dialog != nullptr)
            it->second.dialog->Destroy();
        g_progress.erase(it);
    });
}

[[noreturn]] void html_unavailable(const char *what)
{
    throw std::runtime_error(std::string(what) +
                             " is not available in BambuOrca-Studio (HTML plugin windows and dock panels "
                             "from OrcaSlicer are not ported). Use orca.host.ui.message or a slicing-pipeline plugin.");
}

} // namespace

void PluginHostUi::run_on_ui_thread(std::function<void()> fn) { run_on_ui(fn); }

void PluginHostUi::close_windows_for_plugin(const std::string &)
{
    if (wxTheApp == nullptr)
        return;
    run_on_ui([&]() {
        std::lock_guard<std::mutex> lock(g_progress_mutex);
        for (auto &entry : g_progress) {
            if (entry.second.dialog != nullptr)
                entry.second.dialog->Destroy();
        }
        g_progress.clear();
    });
}

void PluginHostUi::RegisterBindings(pybind11::module_ &host)
{
    auto ui = host.def_submodule(
        "ui",
        "Host UI for local plugins. message() and push_notification() work. "
        "HTML windows and dock panels from OrcaSlicer raise RuntimeError.");

    ui.def("message", &ui_message, py::arg("text"), py::arg("title") = "BambuOrca-Studio", py::arg("buttons") = "ok",
           py::arg("icon") = "info");

    ui.def("create_window", [](py::args, py::kwargs) { html_unavailable("create_window"); });
    ui.def("create_dock_panel", [](py::args, py::kwargs) { html_unavailable("create_dock_panel"); });

    ui.def("create_progress_dialog", [](const std::string &title, const std::string &message, int maximum) {
        const int id = create_progress(title, message, maximum);
        py::dict handle;
        handle["id"] = id;
        handle["close"] = py::cpp_function([id]() { close_progress(id); });
        return handle;
    }, py::arg("title"), py::arg("message"), py::arg("maximum") = 100);

    ui.def("push_notification", [](int level, const std::string &text) {
        run_on_ui([&]() {
            if (GUI::Plater *plater = GUI::wxGetApp().plater()) {
                auto notification_level = static_cast<GUI::NotificationManager::NotificationLevel>(level);
                plater->get_notification_manager()->push_notification(
                    GUI::NotificationType::CustomNotification, notification_level, text);
            }
        });
    }, py::arg("notification_level"), py::arg("text"));
}

} // namespace Slic3r
