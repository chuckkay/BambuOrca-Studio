#include "BambuOrcaPluginsDialog.hpp"

#include <boost/filesystem/path.hpp>
#include <boost/log/trivial.hpp>

#include <atomic>
#include <chrono>
#include <exception>
#include <mutex>
#include <thread>

#include <wx/button.h>
#include <wx/clntdata.h>
#include <wx/filedlg.h>
#include <wx/listbox.h>
#include <wx/msgdlg.h>
#include <wx/progdlg.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#if BAMBUORCA_PYTHON_PLUGINS
#include "slic3r/plugin/OrcaCloudServiceAgent.hpp"
#include "slic3r/plugin/PluginManager.hpp"
#endif

namespace {
const char *const HUB_URL = "https://cloud.orcaslicer.com/app/plugins/plugin-hub";
const char *const APP_TITLE = "BambuOrca-Studio";
}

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
        // Orca Cloud: hand the client to the plugin manager and restore a stored sign-in
        // (Credential Manager read only, no network) so installed cloud plugins under
        // _subscribed/<user> are found by the scan below. Tokens refresh on first use.
        auto agent = Slic3r::OrcaCloudServiceAgent::instance();
        Slic3r::PluginManager::instance().set_cloud_agent(agent);
        if (agent->load_stored_session())
            Slic3r::PluginManager::instance().set_cloud_user(agent->get_user_id());
        Slic3r::PluginManager::instance().discover_plugins(/*async=*/true, /*clear=*/false);
        BOOST_LOG_TRIVIAL(info) << "BambuOrca: Python plugins scanning (Orca Cloud "
                                << (agent->is_user_login() ? "signed in" : "not signed in") << ")";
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

namespace {
// Big, touch-friendly button with a plain label.
wxButton *big_button(wxWindow *parent, const wxString &label, const wxString &tip)
{
    auto *b = new wxButton(parent, wxID_ANY, label);
    b->SetMinSize(wxSize(-1, parent->FromDIP(48)));
    wxFont f = b->GetFont();
    f.SetPointSize(f.GetPointSize() + 2);
    b->SetFont(f);
    if (!tip.empty())
        b->SetToolTip(tip);
    return b;
}
} // namespace

BambuOrcaPluginsDialog::BambuOrcaPluginsDialog(wxWindow *parent)
    : wxDialog(parent, wxID_ANY, "BambuOrca-Studio plugins", wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
    auto *root = new wxBoxSizer(wxVERTICAL);
    const int gap = FromDIP(6);

    // ---- Orca Cloud account (separate from the Bambu Lab login) ----
    auto *cloud_box = new wxStaticBoxSizer(wxVERTICAL, this, "Orca Cloud account (for the Plugin Hub only)");
    m_account = new wxStaticText(this, wxID_ANY, "");
    wxFont af = m_account->GetFont();
    af.SetPointSize(af.GetPointSize() + 2);
    af.MakeBold();
    m_account->SetFont(af);
    cloud_box->Add(m_account, 0, wxALL, gap);

    auto *sign_row = new wxBoxSizer(wxHORIZONTAL);
    m_google   = big_button(this, "Sign in with Google", "Opens Orca Cloud sign-in in your web browser");
    m_github   = big_button(this, "Sign in with GitHub", "Opens Orca Cloud sign-in in your web browser");
    m_apple    = big_button(this, "Sign in with Apple", "Opens Orca Cloud sign-in in your web browser");
    m_sign_out = big_button(this, "Sign out of Orca Cloud", "Forgets the Orca Cloud sign-in on this PC");
    for (wxButton *b : {m_google, m_github, m_apple, m_sign_out})
        sign_row->Add(b, 1, wxRIGHT, gap);
    cloud_box->Add(sign_row, 0, wxEXPAND | wxALL, gap);

    auto *hub_row = new wxBoxSizer(wxHORIZONTAL);
    auto *hub = big_button(this, "Browse Community Plugins (Orca Cloud Plugin Hub)",
                           "Opens https://cloud.orcaslicer.com/app/plugins/plugin-hub in your web browser");
    m_sync = big_button(this, "Sync subscribed plugins", "Gets the plugins you subscribed to on the Plugin Hub");
    hub_row->Add(hub, 1, wxRIGHT, gap);
    hub_row->Add(m_sync, 1, wxRIGHT, gap);
    cloud_box->Add(hub_row, 0, wxEXPAND | wxALL, gap);
    cloud_box->Add(new wxStaticText(this, wxID_ANY,
                                    "Subscribe to plugins on the Plugin Hub website (signed in to the same account), "
                                    "then tap Sync subscribed plugins."),
                   0, wxALL, gap);
    root->Add(cloud_box, 0, wxEXPAND | wxALL, FromDIP(8));

    m_status = new wxStaticText(this, wxID_ANY, "");
    root->Add(m_status, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(8));
    m_list = new wxListBox(this, wxID_ANY);
    wxFont lf = m_list->GetFont();
    lf.SetPointSize(lf.GetPointSize() + 3);
    m_list->SetFont(lf);
    m_list->SetMinSize(wxSize(FromDIP(760), FromDIP(260)));
    root->Add(m_list, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(8));

    auto *cloud_row = new wxBoxSizer(wxHORIZONTAL);
    m_cloud_install = big_button(this, "Install / Update cloud plugin", "Downloads the selected Plugin Hub plugin");
    m_unsubscribe   = big_button(this, "Unsubscribe", "Unsubscribes from the selected Plugin Hub plugin");
    cloud_row->Add(m_cloud_install, 1, wxRIGHT, gap);
    cloud_row->Add(m_unsubscribe, 1, wxRIGHT, gap);
    root->Add(cloud_row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(8));

    auto *buttons = new wxBoxSizer(wxHORIZONTAL);
    auto *install = big_button(this, "Install local file...", "Installs a .py plugin file from this PC");
    auto *load    = big_button(this, "Load", "");
    auto *unload  = big_button(this, "Unload", "");
    auto *remove  = big_button(this, "Remove", "Deletes the selected plugin from this PC");
    auto *rescan  = big_button(this, "Rescan", "");
    auto *close   = big_button(this, "Close", "");
    for (wxButton *b : {install, load, unload, remove, rescan})
        buttons->Add(b, 0, wxRIGHT, gap);
    buttons->AddStretchSpacer(1);
    buttons->Add(close, 0);
    root->Add(buttons, 0, wxEXPAND | wxALL, FromDIP(8));
    SetSizerAndFit(root);

    hub->Bind(wxEVT_BUTTON, [](wxCommandEvent &) { wxLaunchDefaultBrowser(HUB_URL); });
    m_google->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { on_sign_in(0); });
    m_github->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { on_sign_in(1); });
    m_apple->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { on_sign_in(2); });
    m_sign_out->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_sign_out, this);
    m_sync->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_sync, this);
    m_cloud_install->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_cloud_install, this);
    m_unsubscribe->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_unsubscribe, this);
    install->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_install, this);
    load->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_load, this);
    unload->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_unload, this);
    remove->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_remove, this);
    rescan->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { reload(true); });
    close->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { EndModal(wxID_CLOSE); });

    update_account_ui();
    reload(true);
    CentreOnParent();
}

bool BambuOrcaPluginsDialog::run_with_wait(const wxString &message, bool can_cancel,
                                           const std::function<void(const std::atomic_bool &)> &work)
{
    std::atomic_bool done{false};
    std::atomic_bool cancel{false};
    std::thread worker([&]() {
        try {
            work(cancel);
        } catch (const std::exception &ex) {
            BOOST_LOG_TRIVIAL(error) << "BambuOrca plugins: background task failed: " << ex.what();
        } catch (...) {
            BOOST_LOG_TRIVIAL(error) << "BambuOrca plugins: background task failed";
        }
        done = true;
    });
    {
        wxProgressDialog wait(APP_TITLE, message, 100, this,
                              wxPD_APP_MODAL | wxPD_AUTO_HIDE | (can_cancel ? wxPD_CAN_ABORT : 0));
        while (!done) {
            if (!cancel && !wait.Pulse())
                cancel = true;
            wxMilliSleep(100);
        }
    }
    worker.join();
    return !cancel;
}

void BambuOrcaPluginsDialog::update_account_ui()
{
#if BAMBUORCA_PYTHON_PLUGINS
    auto agent = Slic3r::OrcaCloudServiceAgent::instance();
    const bool signed_in = agent->is_user_login();
    if (signed_in) {
        std::string who = agent->get_user_nickname();
        if (who.empty())
            who = agent->get_user_name();
        m_account->SetLabel("Signed in to Orca Cloud as " + wxString::FromUTF8(who.empty() ? agent->get_user_id() : who));
    } else {
        m_account->SetLabel("Not signed in to Orca Cloud. Sign in to install Plugin Hub plugins here.");
    }
    m_google->Show(!signed_in);
    m_github->Show(!signed_in);
    m_apple->Show(!signed_in);
    m_sign_out->Show(signed_in);
    m_sync->Enable(signed_in);
    m_cloud_install->Enable(signed_in);
    m_unsubscribe->Enable(signed_in);
#else
    m_account->SetLabel("This build has no plugin engine, so Orca Cloud plugins are unavailable.");
    for (wxButton *b : {m_google, m_github, m_apple, m_sign_out, m_sync, m_cloud_install, m_unsubscribe})
        b->Enable(false);
#endif
    Layout();
}

void BambuOrcaPluginsDialog::reload(bool rescan)
{
#if !BAMBUORCA_PYTHON_PLUGINS
    (void) rescan;
    m_list->Clear();
    m_status->SetLabel("This build was configured without the embedded Python interpreter.\n"
                       "Build dependencies (dep_python3) and reconfigure with -DBAMBUORCA_PYTHON_PLUGINS=ON.");
#else
    if (!Slic3r::PluginManager::instance().initialize()) {
        m_list->Clear();
        m_status->SetLabel("The embedded Python interpreter did not start. Plugins are unavailable.");
        return;
    }
    if (rescan) {
        Slic3r::PluginManager::instance().rescan_plugins();
        // A rescan clears cloud-only rows; fetch them again when signed in.
        if (Slic3r::OrcaCloudServiceAgent::instance()->is_user_login())
            sync_cloud(/*quiet=*/true);
    }
    refresh_list();
#endif
}

void BambuOrcaPluginsDialog::refresh_list()
{
#if BAMBUORCA_PYTHON_PLUGINS
    m_list->Clear();
    Slic3r::PluginManager &manager = Slic3r::PluginManager::instance();
    const auto rows = manager.get_plugin_descriptors(true);
    size_t cloud_count = 0;
    for (const Slic3r::PluginDescriptor &row : rows) {
        std::string state;
        if (row.is_cloud_plugin()) {
            ++cloud_count;
            if (row.cloud->orphaned)
                state = "Cloud - no longer subscribed";
            else if (!row.has_local_package())
                state = "Cloud - not installed (tap Install)";
            else if (row.has_update_available())
                state = "Cloud - update " + row.latest_available_version() + " available";
            else if (row.is_unauthorized())
                state = "Cloud - not authorized for updates";
            else
                state = "Cloud - installed";
        } else {
            state = "Local file";
        }
        if (manager.is_plugin_loaded(row.plugin_key))
            state += ", loaded";
        if (row.has_error())
            state += ", error: " + row.normalized_error();
        const std::string version = row.installed_version.empty() ? row.version : row.installed_version;
        const wxString line = wxString::FromUTF8(row.name.empty() ? row.plugin_key : row.name) + "   " +
                              wxString::FromUTF8(version) + "   [" + wxString::FromUTF8(state) + "]";
        m_list->Append(line, new wxStringClientData(wxString::FromUTF8(row.plugin_key)));
    }
    m_status->SetLabel(wxString::Format("%zu plugin(s): %zu from Orca Cloud, %zu local.", rows.size(), cloud_count,
                                        rows.size() - cloud_count));
#endif
}

std::string BambuOrcaPluginsDialog::selected_key() const
{
    const int sel = m_list->GetSelection();
    if (sel == wxNOT_FOUND)
        return {};
    auto *data = dynamic_cast<wxStringClientData *>(m_list->GetClientObject(sel));
    return data == nullptr ? std::string() : std::string(data->GetData().ToUTF8().data());
}

bool BambuOrcaPluginsDialog::sync_cloud(bool quiet)
{
#if BAMBUORCA_PYTHON_PLUGINS
    auto agent = Slic3r::OrcaCloudServiceAgent::instance();
    if (!agent->is_user_login())
        return false;
    bool        ok = false;
    std::string error;
    std::vector<std::string> not_found, unauthorized;
    run_with_wait("Getting your Plugin Hub plugins from Orca Cloud...", false, [&](const std::atomic_bool &) {
        if (!agent->ensure_token_fresh("plugins_dialog_sync") && !agent->is_user_login()) {
            error = "Your Orca Cloud sign-in expired. Please sign in again.";
            return;
        }
        Slic3r::PluginManager::instance().set_cloud_user(agent->get_user_id());
        Slic3r::PluginManager::instance().fetch_plugins_from_cloud(&not_found, &unauthorized);
        ok = true;
    });
    update_account_ui();
    if (!ok && !quiet)
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Could not reach Orca Cloud." : error), APP_TITLE, wxOK | wxICON_WARNING);
    return ok;
#else
    (void) quiet;
    return false;
#endif
}

void BambuOrcaPluginsDialog::on_sign_in(int provider)
{
#if BAMBUORCA_PYTHON_PLUGINS
    auto agent = Slic3r::OrcaCloudServiceAgent::instance();
    const Slic3r::OrcaLoginProvider p = provider == 1 ? Slic3r::OrcaLoginProvider::GitHub :
                                        provider == 2 ? Slic3r::OrcaLoginProvider::Apple :
                                                        Slic3r::OrcaLoginProvider::Google;
    std::mutex  url_mutex;
    std::string url_to_open;
    bool        ok = false;
    std::string error;
    // The worker hands the authorize URL back; the GUI thread opens the browser.
    std::atomic_bool url_ready{false};
    std::atomic_bool done{false};
    std::atomic_bool cancel{false};
    std::thread worker([&]() {
        try {
            ok = agent->sign_in_with_browser(
                p,
                [&](const std::string &url) {
                    std::lock_guard<std::mutex> lock(url_mutex);
                    url_to_open = url;
                    url_ready   = true;
                },
                &cancel, std::chrono::seconds(300), error);
        } catch (const std::exception &ex) {
            error = ex.what();
        }
        done = true;
    });
    {
        wxProgressDialog wait(APP_TITLE,
                              "Finish signing in to Orca Cloud in your web browser.\nThis window closes by itself when you are done.",
                              100, this, wxPD_APP_MODAL | wxPD_AUTO_HIDE | wxPD_CAN_ABORT);
        while (!done) {
            if (url_ready.exchange(false)) {
                std::string url;
                {
                    std::lock_guard<std::mutex> lock(url_mutex);
                    url = url_to_open;
                }
                wxLaunchDefaultBrowser(wxString::FromUTF8(url));
            }
            if (!cancel && !wait.Pulse())
                cancel = true;
            wxMilliSleep(100);
        }
    }
    worker.join();
    update_account_ui();
    if (!ok) {
        if (!cancel)
            wxMessageBox(wxString::FromUTF8(error.empty() ? "Orca Cloud sign-in failed." : error), APP_TITLE, wxOK | wxICON_WARNING);
        return;
    }
    Slic3r::PluginManager::instance().set_cloud_user(agent->get_user_id());
    reload(true); // scans this user's installed cloud plugins, then syncs
#else
    (void) provider;
#endif
}

void BambuOrcaPluginsDialog::on_sign_out(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    wxMessageDialog ask(this, "Sign out of Orca Cloud on this PC?\nInstalled cloud plugins stay on disk but are not loaded.",
                        APP_TITLE, wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION);
    ask.SetYesNoLabels("Sign out", "Keep signed in");
    if (ask.ShowModal() != wxID_YES)
        return;
    Slic3r::PluginManager &manager = Slic3r::PluginManager::instance();
    manager.unload_cloud_plugins();
    manager.clear_cloud_plugin_metadata();
    run_with_wait("Signing out of Orca Cloud...", false,
                  [](const std::atomic_bool &) { Slic3r::OrcaCloudServiceAgent::instance()->sign_out(); });
    manager.set_cloud_user("");
    update_account_ui();
    reload(true);
#endif
}

void BambuOrcaPluginsDialog::on_sync(wxCommandEvent &)
{
    if (sync_cloud(false))
        refresh_list();
}

void BambuOrcaPluginsDialog::on_cloud_install(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    Slic3r::PluginDescriptor row;
    bool found = false;
    for (const auto &d : Slic3r::PluginManager::instance().get_plugin_descriptors(true))
        if (d.plugin_key == key) { row = d; found = true; break; }
    if (!found || !row.is_cloud_plugin()) {
        wxMessageBox("Pick an Orca Cloud plugin in the list first.", APP_TITLE, wxOK | wxICON_INFORMATION);
        return;
    }
    const bool installed = row.has_local_package();
    if (installed && !row.has_update_available()) {
        wxMessageBox("This plugin is already installed and up to date.", APP_TITLE, wxOK | wxICON_INFORMATION);
        return;
    }
    bool        ok = false;
    std::string error;
    run_with_wait(installed ? "Updating the plugin from Orca Cloud..." : "Installing the plugin from Orca Cloud...", false,
                  [&](const std::atomic_bool &) {
                      Slic3r::PluginManager &m = Slic3r::PluginManager::instance();
                      ok = installed ? m.update_cloud_plugin(key, error) : m.download_and_install_cloud_plugin(key, "", error);
                  });
    if (!ok)
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Install failed." : error), APP_TITLE, wxOK | wxICON_ERROR);
    reload(true);
#endif
}

void BambuOrcaPluginsDialog::on_unsubscribe(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    bool is_cloud = false;
    for (const auto &d : Slic3r::PluginManager::instance().get_plugin_descriptors(true))
        if (d.plugin_key == key) { is_cloud = d.is_cloud_plugin(); break; }
    if (!is_cloud) {
        wxMessageBox("Pick an Orca Cloud plugin in the list first.", APP_TITLE, wxOK | wxICON_INFORMATION);
        return;
    }
    wxMessageDialog ask(this, "Unsubscribe from this plugin and remove it from this PC?", APP_TITLE,
                        wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION);
    ask.SetYesNoLabels("Unsubscribe", "Keep it");
    if (ask.ShowModal() != wxID_YES)
        return;
    bool        ok = false;
    std::string error;
    run_with_wait("Unsubscribing on Orca Cloud...", false, [&](const std::atomic_bool &) {
        ok = Slic3r::PluginManager::instance().delete_and_unsubscribe_cloud_plugin(key, error);
    });
    if (!ok)
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Unsubscribe failed." : error), APP_TITLE, wxOK | wxICON_ERROR);
    reload(true);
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
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Install failed." : error), APP_TITLE, wxOK | wxICON_ERROR);
    reload(true);
#else
    wxMessageBox("Python plugins are not compiled into this build.", APP_TITLE, wxOK | wxICON_INFORMATION);
#endif
}

void BambuOrcaPluginsDialog::on_load(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    if (key.empty())
        return;
    Slic3r::PluginManager::instance().load_plugin(key);
    std::string error;
    Slic3r::PluginManager::instance().wait_for_plugin_load(key, std::chrono::seconds(30), error);
    if (!error.empty())
        wxMessageBox(wxString::FromUTF8(error), APP_TITLE, wxOK | wxICON_WARNING);
    refresh_list();
#endif
}

void BambuOrcaPluginsDialog::on_unload(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    if (key.empty())
        return;
    Slic3r::PluginManager::instance().unload_plugin(key);
    refresh_list();
#endif
}

void BambuOrcaPluginsDialog::on_remove(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    if (key.empty())
        return;
    std::string error;
    if (!Slic3r::PluginManager::instance().delete_plugin(key, error))
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Remove failed." : error), APP_TITLE, wxOK | wxICON_ERROR);
    reload(true);
#endif
}
