#include "BambuOrcaPluginsDialog.hpp"

#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>

#include <chrono>

#include <wx/button.h>
#include <wx/clntdata.h>
#include <wx/filedlg.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#if BAMBUORCA_PYTHON_PLUGINS
#include "slic3r/plugin/PluginManager.hpp"
#endif

namespace bambuorca {

void initialize_local_plugins()
{
#if BAMBUORCA_PYTHON_PLUGINS
    try {
        if (!Slic3r::PluginManager::instance().initialize()) {
            BOOST_LOG_TRIVIAL(error) << "BambuOrca: Python plugin interpreter failed to start. "
                                        "Local plugins stay unavailable; the rest of the slicer is unaffected.";
            return;
        }
        Slic3r::PluginManager::instance().discover_plugins(/*async=*/true, /*clear=*/false);
        BOOST_LOG_TRIVIAL(info) << "BambuOrca: local Python plugins scanning "
                                << "(Orca Cloud hub disabled)";
    } catch (const std::exception &ex) {
        BOOST_LOG_TRIVIAL(error) << "BambuOrca: plugin init failed: " << ex.what();
    }
#else
    BOOST_LOG_TRIVIAL(info) << "BambuOrca: this build has BAMBUORCA_PYTHON_PLUGINS=OFF";
#endif
}

void shutdown_local_plugins()
{
#if BAMBUORCA_PYTHON_PLUGINS
    try {
        Slic3r::PluginManager::instance().shutdown();
    } catch (const std::exception &ex) {
        BOOST_LOG_TRIVIAL(error) << "BambuOrca: plugin shutdown failed: " << ex.what();
    }
#endif
}

void show_plugins_dialog(wxWindow *parent)
{
    BambuOrcaPluginsDialog dialog(parent);
    dialog.ShowModal();
}

} // namespace bambuorca

BambuOrcaPluginsDialog::BambuOrcaPluginsDialog(wxWindow *parent)
    : wxDialog(parent, wxID_ANY, "BambuOrca-Studio plugins", wxDefaultPosition, wxSize(640, 420))
{
    auto *root = new wxBoxSizer(wxVERTICAL);
    root->Add(new wxStaticText(this, wxID_ANY,
                               "Local Python plugins only. Orca Cloud hub login is disabled.\n"
                               "Download a .py plugin from the community hub below, then install the file here."),
              0, wxALL, 8);
    // Orca's community plugin hub: download a .py plugin there in the browser,
    // then use "Install local file..." below.
    auto *hub = new wxButton(this, wxID_ANY, "Browse Community Plugins (Orca Cloud Plugin Hub)");
    hub->SetToolTip("Opens https://cloud.orcaslicer.com/app/plugins/plugin-hub in your web browser");
    hub->Bind(wxEVT_BUTTON, [](wxCommandEvent &) {
        wxLaunchDefaultBrowser("https://cloud.orcaslicer.com/app/plugins/plugin-hub");
    });
    root->Add(hub, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);
    m_status = new wxStaticText(this, wxID_ANY, "");
    root->Add(m_status, 0, wxLEFT | wxRIGHT | wxBOTTOM, 8);
    m_list = new wxListBox(this, wxID_ANY);
    root->Add(m_list, 1, wxEXPAND | wxLEFT | wxRIGHT, 8);

    auto *buttons = new wxBoxSizer(wxHORIZONTAL);
    auto *install = new wxButton(this, wxID_ANY, "Install local file...");
    auto *load = new wxButton(this, wxID_ANY, "Load");
    auto *unload = new wxButton(this, wxID_ANY, "Unload");
    auto *remove = new wxButton(this, wxID_ANY, "Remove");
    auto *rescan = new wxButton(this, wxID_ANY, "Rescan");
    auto *close = new wxButton(this, wxID_CLOSE, "Close");
    buttons->Add(install, 0, wxRIGHT, 6);
    buttons->Add(load, 0, wxRIGHT, 6);
    buttons->Add(unload, 0, wxRIGHT, 6);
    buttons->Add(remove, 0, wxRIGHT, 6);
    buttons->Add(rescan, 0, wxRIGHT, 6);
    buttons->AddStretchSpacer(1);
    buttons->Add(close, 0);
    root->Add(buttons, 0, wxEXPAND | wxALL, 8);
    SetSizer(root);

    install->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_install, this);
    load->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_load, this);
    unload->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_unload, this);
    remove->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_remove, this);
    rescan->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { reload(); });
    close->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { EndModal(wxID_CLOSE); });
    reload();
}

void BambuOrcaPluginsDialog::reload()
{
    m_list->Clear();
#if !BAMBUORCA_PYTHON_PLUGINS
    m_status->SetLabel("This build was configured without the embedded Python interpreter.\n"
                       "Build dependencies (dep_python3) and reconfigure with -DBAMBUORCA_PYTHON_PLUGINS=ON.");
    return;
#else
    if (!Slic3r::PluginManager::instance().initialize()) {
        m_status->SetLabel("The embedded Python interpreter did not start. Local plugins are unavailable.");
        return;
    }
    Slic3r::PluginManager &manager = Slic3r::PluginManager::instance();
    manager.rescan_plugins();
    const auto rows = manager.get_plugin_descriptors(true);
    for (const Slic3r::PluginDescriptor &row : rows) {
        const wxString line = wxString::FromUTF8(row.name.empty() ? row.plugin_key : row.name) + "  " +
                              wxString::FromUTF8(row.version) +
                              (manager.is_plugin_loaded(row.plugin_key) ? "  [loaded]" : "  [installed]");
        m_list->Append(line, new wxStringClientData(wxString::FromUTF8(row.plugin_key)));
    }
    m_status->SetLabel(wxString::Format("%zu local plugin(s). Cloud install is disabled.", rows.size()));
#endif
}

void BambuOrcaPluginsDialog::on_install(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    wxFileDialog dialog(this, "Install a local Python plugin", "", "", "Python plugin (*.py)|*.py",
                        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK)
        return;
    std::string error;
    const bool ok = Slic3r::PluginManager::instance().install_plugin(
        boost::filesystem::path(dialog.GetPath().ToUTF8().data()), error);
    if (!ok)
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Install failed." : error), "BambuOrca-Studio", wxOK | wxICON_ERROR);
    reload();
#else
    wxMessageBox("Python plugins are not compiled into this build.", "BambuOrca-Studio", wxOK | wxICON_INFORMATION);
#endif
}

void BambuOrcaPluginsDialog::on_load(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const int sel = m_list->GetSelection();
    if (sel == wxNOT_FOUND)
        return;
    auto *data = dynamic_cast<wxStringClientData *>(m_list->GetClientObject(sel));
    if (data == nullptr)
        return;
    Slic3r::PluginManager::instance().load_plugin(data->GetData().ToStdString());
    std::string error;
    Slic3r::PluginManager::instance().wait_for_plugin_load(data->GetData().ToStdString(), std::chrono::seconds(30), error);
    if (!error.empty())
        wxMessageBox(wxString::FromUTF8(error), "BambuOrca-Studio", wxOK | wxICON_WARNING);
    reload();
#endif
}

void BambuOrcaPluginsDialog::on_unload(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const int sel = m_list->GetSelection();
    if (sel == wxNOT_FOUND)
        return;
    auto *data = dynamic_cast<wxStringClientData *>(m_list->GetClientObject(sel));
    if (data == nullptr)
        return;
    Slic3r::PluginManager::instance().unload_plugin(data->GetData().ToStdString());
    reload();
#endif
}

void BambuOrcaPluginsDialog::on_remove(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const int sel = m_list->GetSelection();
    if (sel == wxNOT_FOUND)
        return;
    auto *data = dynamic_cast<wxStringClientData *>(m_list->GetClientObject(sel));
    if (data == nullptr)
        return;
    std::string error;
    if (!Slic3r::PluginManager::instance().delete_plugin(data->GetData().ToStdString(), error))
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Remove failed." : error), "BambuOrca-Studio", wxOK | wxICON_ERROR);
    reload();
#endif
}
