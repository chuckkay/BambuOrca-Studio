// I18N first: it defines _L/_u8L only when wx has not defined _() yet.
#include "slic3r/GUI/I18N.hpp"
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
#include <wx/app.h>
#include <wx/utils.h>
#include <wx/window.h>

#include <map>
#include <set>
#include <vector>

#if BAMBUORCA_PYTHON_PLUGINS
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/TextureLibrary.hpp"
#include "slic3r/plugin/OrcaCloudServiceAgent.hpp"
#include "slic3r/plugin/PluginManager.hpp"
#include "slic3r/plugin/host/PluginResourceTextures.hpp"
#include "slic3r/plugin/host/PluginHostUi.hpp"
#include "slic3r/plugin/host/PluginPages.hpp"
#include "slic3r/GUI/BambuOrcaPluginSettingsDialog.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#endif

namespace {
const char *const HUB_URL = "https://cloud.orcaslicer.com/app/plugins/plugin-hub";
const char *const APP_TITLE = "BambuOrca-Studio";
}

#if BAMBUORCA_PYTHON_PLUGINS
namespace {

// Lets queued GUI-thread work run while a modal wait is up. Plugin loads run on a worker that
// hands permission prompts and load-complete callbacks to the GUI thread with CallAfter; a wait
// that does not run them stalls the load until it times out.
void pump_pending_gui_work()
{
    if (wxTheApp != nullptr)
        wxTheApp->ProcessPendingEvents();
}

bool app_closing()
{
    return wxTheApp == nullptr || Slic3r::GUI::wxGetApp().is_closing();
}

// OrcaSlicer's GUI_App::init_plugin_gui_wiring, limited to what BambuOrca-Studio has: texture packs
// from Resource Texture plugins show in Texture Displacement's library. Runs once.
void wire_plugin_gui_once()
{
    static bool wired = false;
    if (wired)
        return;
    wired = true;

    Slic3r::PluginManager &manager = Slic3r::PluginManager::instance();
    manager.subscribe_on_load_callback([](const std::string &plugin_key) {
        if (app_closing())
            return;
        Slic3r::PluginResourceTextures::instance().on_plugin_register(plugin_key);
        Slic3r::GUI::bump_texture_library_generation();
    });
    manager.subscribe_on_unload_callback([](const std::string &plugin_key) {
        if (app_closing())
            return;
        Slic3r::PluginResourceTextures::instance().on_plugin_deregister(plugin_key);
        Slic3r::GUI::bump_texture_library_generation();
    });
    manager.subscribe_on_capability_load_callback([](const Slic3r::PluginCapabilityId &capability) {
        if (capability.type != Slic3r::PluginCapabilityType::ResourceTexture || app_closing())
            return;
        Slic3r::PluginResourceTextures::instance().on_cap_register(capability);
        Slic3r::GUI::bump_texture_library_generation();
    });
    manager.subscribe_on_capability_unload_callback([](const Slic3r::PluginCapabilityId &capability) {
        if (capability.type != Slic3r::PluginCapabilityType::ResourceTexture || app_closing())
            return;
        Slic3r::PluginResourceTextures::instance().on_cap_deregister(capability);
        Slic3r::GUI::bump_texture_library_generation();
    });
    Slic3r::PluginResourceTextures::instance().initial_sweep();
    Slic3r::GUI::bump_texture_library_generation();

    // OrcaSlicer 2.5.4: a plugin's HTML windows, dock panels and notification callbacks go with it.
    manager.subscribe_on_unload_callback(Slic3r::PluginHostUi::close_windows_for_plugin);
    // Plugin tabs (Pages capability) follow their plugin. Callbacks can come from a loader thread.
    manager.subscribe_on_load_callback([](const std::string &plugin_key) {
        if (app_closing())
            return;
        Slic3r::GUI::wxGetApp().CallAfter([plugin_key]() {
            if (!app_closing() && Slic3r::GUI::wxGetApp().mainframe != nullptr)
                Slic3r::PluginPages::instance().on_plugin_register(plugin_key);
        });
    });
    manager.subscribe_on_unload_callback([](const std::string &plugin_key) {
        if (app_closing())
            return;
        Slic3r::GUI::wxGetApp().CallAfter([plugin_key]() {
            if (!app_closing())
                Slic3r::PluginPages::instance().on_plugin_deregister(plugin_key);
        });
    });
    manager.subscribe_on_capability_load_callback([](const Slic3r::PluginCapabilityId &capability) {
        if (capability.type != Slic3r::PluginCapabilityType::Pages || app_closing())
            return;
        Slic3r::GUI::wxGetApp().CallAfter([capability]() {
            if (!app_closing() && Slic3r::GUI::wxGetApp().mainframe != nullptr)
                Slic3r::PluginPages::instance().on_cap_register(capability);
        });
    });
    manager.subscribe_on_capability_unload_callback([](const Slic3r::PluginCapabilityId &capability) {
        if (capability.type != Slic3r::PluginCapabilityType::Pages || app_closing())
            return;
        Slic3r::GUI::wxGetApp().CallAfter([capability]() {
            if (!app_closing())
                Slic3r::PluginPages::instance().on_cap_deregister(capability);
        });
    });
}

// Starts every installed plugin whose saved state is "on" (installing or turning a plugin on
// saves that; turning it off saves "off"). OrcaSlicer does this at startup; v1.0.1 never did,
// so plugins installed fine but nothing ever ran them.
void load_enabled_plugins()
{
    Slic3r::PluginManager &manager = Slic3r::PluginManager::instance();
    for (const std::string &plugin_key : manager.get_enabled_plugin_keys()) {
        if (!manager.is_plugin_loaded(plugin_key) && !manager.is_plugin_load_in_progress(plugin_key)) {
            BOOST_LOG_TRIVIAL(info) << "BambuOrca: auto-loading plugin " << plugin_key;
            manager.load_plugin(plugin_key, false);
        }
    }
}

std::string plugin_display_name(const std::string &plugin_key)
{
    Slic3r::PluginDescriptor descriptor;
    if (Slic3r::PluginManager::instance().try_get_plugin_descriptor(plugin_key, descriptor) && !descriptor.name.empty())
        return descriptor.name;
    return plugin_key;
}

// "Script: Foo, Bar; Slicing Pipeline: Baz" for a loaded plugin.
std::string capability_summary(const std::string &plugin_key)
{
    std::map<std::string, std::vector<std::string>> by_type;
    for (const auto &capability :
         Slic3r::PluginManager::instance().get_plugin_capabilities(plugin_key, Slic3r::PluginCapabilityType::Unknown, false)) {
        if (capability)
            by_type[Slic3r::plugin_capability_type_display_name(capability->type())].push_back(capability->name());
    }
    std::string out;
    for (const auto &entry : by_type) {
        if (!out.empty())
            out += "; ";
        out += entry.first + ": ";
        for (size_t i = 0; i < entry.second.size(); ++i)
            out += (i ? ", " : "") + entry.second[i];
    }
    return out;
}

void report_script_result(const std::string &title, const Slic3r::ScriptCompletion &completion)
{
    if (completion.cancelled || app_closing())
        return;
    const Slic3r::ExecutionResult &result = completion.result;
    const bool failed = !completion.error.empty() || result.status == Slic3r::PluginResult::RecoverableError ||
                        result.status == Slic3r::PluginResult::FatalError;
    if (failed) {
        const std::string why = !completion.error.empty() ? completion.error :
                                (result.message.empty() ? std::string("The plugin reported an error.") : result.message);
        wxMessageBox(wxString::FromUTF8(title + " did not finish:\n\n" + why), APP_TITLE, wxOK | wxICON_WARNING);
        return;
    }
    std::string text = title + ": ";
    if (result.status == Slic3r::PluginResult::Skipped)
        text += result.message.empty() ? "skipped." : "skipped - " + result.message;
    else
        text += result.message.empty() ? "finished." : result.message;
    Slic3r::GUI::Plater *plater = Slic3r::GUI::wxGetApp().plater();
    if (plater != nullptr && plater->get_notification_manager() != nullptr)
        plater->get_notification_manager()->push_notification(text);
    else
        wxMessageBox(wxString::FromUTF8(text), APP_TITLE, wxOK | wxICON_INFORMATION);
}

// Starts a Script capability off the GUI thread (OrcaSlicer's speed-dial action does the same);
// the outcome arrives later as a notification, or a message box on error.
void run_script(const std::string &plugin_key, const std::string &capability)
{
    const std::string title = plugin_display_name(plugin_key) == capability ? capability :
                              plugin_display_name(plugin_key) + " - " + capability;
    BOOST_LOG_TRIVIAL(info) << "BambuOrca: running plugin script " << plugin_key << " / " << capability;
    const Slic3r::PluginManager::ScriptLaunchResult launch = Slic3r::PluginManager::instance().launch_script_capability(
        plugin_key, capability, [title](const Slic3r::ScriptCompletion &completion) { report_script_result(title, completion); });
    if (!launch.launched_async)
        report_script_result(title, launch.outcome);
}

// Script capabilities (plugin_key, capability name) that are loaded and turned on.
std::vector<std::pair<std::string, std::string>> runnable_scripts(const std::string &plugin_key)
{
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto &capability :
         Slic3r::PluginManager::instance().get_plugin_capabilities(plugin_key, Slic3r::PluginCapabilityType::Script, true)) {
        if (capability)
            out.emplace_back(capability->audit_plugin_key(), capability->name());
    }
    return out;
}

} // namespace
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
        // Orca Cloud: hand the client to the plugin manager and restore a stored sign-in
        // (Credential Manager read only, no network) so installed cloud plugins under
        // _subscribed/<user> are found by the scan below. Tokens refresh on first use.
        auto agent = Slic3r::OrcaCloudServiceAgent::instance();
        Slic3r::PluginManager::instance().set_cloud_agent(agent);
        if (agent->load_stored_session())
            Slic3r::PluginManager::instance().set_cloud_user(agent->get_user_id());
        wire_plugin_gui_once();
        // Scan synchronously (as OrcaSlicer does) so the saved on/off state is known, then start
        // every plugin that is on. Presets are already loaded here, which plugin code may read.
        Slic3r::PluginManager::instance().discover_plugins(/*async=*/false, /*clear=*/true);
        load_enabled_plugins();
        BOOST_LOG_TRIVIAL(info) << "BambuOrca: Python plugins scanned and enabled ones started (Orca Cloud "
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

void show_run_plugin_dialog(wxWindow *parent)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const auto scripts = runnable_scripts("");
    if (scripts.empty()) {
        wxMessageDialog ask(parent,
                            "No plugin with a Run button is turned on.\n\n"
                            "Open Plugins to install one or turn one on. Plugins that change slicing run by "
                            "themselves when you slice, and texture packs show in Texture Displacement.",
                            APP_TITLE, wxYES_NO | wxICON_INFORMATION);
        ask.SetYesNoLabels("Open Plugins", "Close");
        if (ask.ShowModal() == wxID_YES)
            show_plugins_dialog(parent);
        return;
    }
    std::vector<wxString> labels;
    for (const auto &script : scripts) {
        const std::string plugin = plugin_display_name(script.first);
        labels.push_back(wxString::FromUTF8(plugin == script.second ? plugin : plugin + " - " + script.second));
    }
    const int choice = pick_with_big_buttons(parent, "Run a plugin", "Tap the plugin to run:", labels);
    if (choice >= 0)
        run_script(scripts[size_t(choice)].first, scripts[size_t(choice)].second);
#else
    wxMessageBox("Python plugins are not compiled into this build.", APP_TITLE, wxOK | wxICON_INFORMATION, parent);
#endif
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

namespace bambuorca {
// One big button per choice (touch friendly). Returns the tapped index, or -1 for Close.
int pick_with_big_buttons(wxWindow *parent, const wxString &title, const wxString &prompt, const std::vector<wxString> &labels)
{
    wxDialog dlg(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER);
    auto *root = new wxBoxSizer(wxVERTICAL);
    auto *text = new wxStaticText(&dlg, wxID_ANY, prompt);
    wxFont tf = text->GetFont();
    tf.SetPointSize(tf.GetPointSize() + 2);
    text->SetFont(tf);
    root->Add(text, 0, wxALL, dlg.FromDIP(10));
    int chosen = -1;
    for (size_t i = 0; i < labels.size(); ++i) {
        wxButton *b = big_button(&dlg, labels[i], "");
        b->SetMinSize(wxSize(dlg.FromDIP(420), dlg.FromDIP(56)));
        b->Bind(wxEVT_BUTTON, [&dlg, &chosen, i](wxCommandEvent &) {
            chosen = int(i);
            dlg.EndModal(wxID_OK);
        });
        root->Add(b, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(8));
    }
    wxButton *close = big_button(&dlg, "Close", "");
    close->Bind(wxEVT_BUTTON, [&dlg](wxCommandEvent &) { dlg.EndModal(wxID_CANCEL); });
    root->Add(close, 0, wxALIGN_RIGHT | wxALL, dlg.FromDIP(10));
    dlg.SetSizerAndFit(root);
    dlg.CentreOnParent();
    return dlg.ShowModal() == wxID_OK ? chosen : -1;
}
} // namespace bambuorca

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
    auto *run     = big_button(this, "Run plugin", "Runs the selected plugin (turns it on first if needed)");
    auto *install = big_button(this, "Install local file...", "Installs a .py or .whl plugin file from this PC and turns it on");
    auto *load    = big_button(this, "Turn on", "Starts the selected plugin now and every time BambuOrca-Studio opens");
    auto *unload  = big_button(this, "Turn off", "Stops the selected plugin and keeps it off");
    auto *remove  = big_button(this, "Remove", "Deletes the selected plugin from this PC");
    auto *rescan  = big_button(this, "Rescan", "");
    auto *settings = big_button(this, "Settings...", "Shows and edits the selected plugin's saved settings");
    auto *close   = big_button(this, "Close", "");
    for (wxButton *b : {run, install, load, unload, remove, rescan, settings})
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
    run->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_run, this);
    install->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_install, this);
    load->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_load, this);
    settings->Bind(wxEVT_BUTTON, &BambuOrcaPluginsDialog::on_settings, this);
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
#if BAMBUORCA_PYTHON_PLUGINS
            // A plugin load on the worker may ask for a permission on this thread (CallAfter).
            pump_pending_gui_work();
#endif
            wxMilliSleep(50);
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
        const bool loaded = manager.is_plugin_loaded(row.plugin_key);
        if (loaded)
            state += ", ON";
        else if (row.enabled && row.has_local_package())
            state += ", on (starting)";
        else if (row.has_local_package())
            state += ", off";
        if (loaded) {
            const std::string caps = capability_summary(row.plugin_key);
            if (!caps.empty())
                state += " - " + caps;
        }
        if (row.has_error())
            state += ", error: " + row.normalized_error();
        const std::string version = row.installed_version.empty() ? row.version : row.installed_version;
        const wxString line = wxString::FromUTF8(row.name.empty() ? row.plugin_key : row.name) + "   " +
                              wxString::FromUTF8(version) + "   [" + wxString::FromUTF8(state) + "]";
        m_list->Append(line, new wxStringClientData(wxString::FromUTF8(row.plugin_key)));
    }
    m_status->SetLabel(wxString::Format("%zu plugin(s): %zu from Orca Cloud, %zu local. Tap a plugin, then Run plugin.\n"
                                        "Plugins that change slicing run by themselves when you slice; texture packs show "
                                        "in Texture Displacement.",
                                        rows.size(), cloud_count, rows.size() - cloud_count));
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
    load_enabled_plugins();
    refresh_list();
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
    if (!ok) {
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Install failed." : error), APP_TITLE, wxOK | wxICON_ERROR);
        reload(true);
        return;
    }
    reload(true);
    // The installed package is rediscovered from _subscribed/<user>; find it by key or cloud UUID.
    const std::string uuid = row.cloud_uuid();
    std::string installed_key;
    for (const auto &d : Slic3r::PluginManager::instance().get_plugin_descriptors(true))
        if ((d.plugin_key == key || (!uuid.empty() && d.cloud_uuid() == uuid)) && d.has_local_package()) {
            installed_key = d.plugin_key;
            break;
        }
    if (!installed_key.empty())
        turn_on(installed_key, true);
    refresh_list();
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
    wxFileDialog dialog(this, "Install a local Python plugin", "", "", "Python plugin (*.py;*.whl)|*.py;*.whl",
                        wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK)
        return;
    std::string error;
    Slic3r::PluginDescriptor installed;
    const bool ok = Slic3r::PluginManager::instance().install_plugin(
        boost::filesystem::path(dialog.GetPath().ToUTF8().data()), installed, error);
    if (!ok) {
        wxMessageBox(wxString::FromUTF8(error.empty() ? "Install failed." : error), APP_TITLE, wxOK | wxICON_ERROR);
        reload(true);
        return;
    }
    reload(true);
    if (!installed.plugin_key.empty())
        turn_on(installed.plugin_key, true);
    refresh_list();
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
    turn_on(key, true);
    refresh_list();
#endif
}

bool BambuOrcaPluginsDialog::turn_on(const std::string &key, bool show_errors)
{
#if BAMBUORCA_PYTHON_PLUGINS
    Slic3r::PluginManager &manager = Slic3r::PluginManager::instance();
    if (manager.is_plugin_loaded(key))
        return true;
    std::string error;
    bool        loaded = false;
    // The load runs on a worker; this wait keeps the window responsive so a permission prompt from
    // the plugin can appear (v1.0.1 blocked the GUI thread here, so such loads timed out).
    run_with_wait("Turning on " + wxString::FromUTF8(plugin_display_name(key)) + "...\n"
                  "The first start can take a minute while it installs what it needs.",
                  false, [&](const std::atomic_bool &) {
                      manager.load_plugin(key);
                      loaded = manager.wait_for_plugin_load(key, std::chrono::minutes(5), error) && manager.is_plugin_loaded(key);
                  });
    if (!loaded && show_errors)
        wxMessageBox(wxString::FromUTF8(plugin_display_name(key) + " did not turn on:\n\n" +
                                        (error.empty() ? std::string("Unknown error. See the log for details.") : error)),
                     APP_TITLE, wxOK | wxICON_WARNING);
    return loaded;
#else
    (void) key;
    (void) show_errors;
    return false;
#endif
}

void BambuOrcaPluginsDialog::on_run(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    if (key.empty()) {
        wxMessageBox("Tap a plugin in the list first.", APP_TITLE, wxOK | wxICON_INFORMATION);
        return;
    }
    Slic3r::PluginDescriptor row;
    if (!Slic3r::PluginManager::instance().try_get_plugin_descriptor(key, row) || !row.has_local_package()) {
        wxMessageBox("This plugin is not installed yet. Tap Install / Update cloud plugin first.", APP_TITLE,
                     wxOK | wxICON_INFORMATION);
        return;
    }
    if (!turn_on(key, true)) {
        refresh_list();
        return;
    }
    refresh_list();
    const auto scripts = runnable_scripts(key);
    if (scripts.empty()) {
        std::set<Slic3r::PluginCapabilityType> types;
        for (const auto &capability :
             Slic3r::PluginManager::instance().get_plugin_capabilities(key, Slic3r::PluginCapabilityType::Unknown, false))
            if (capability)
                types.insert(capability->type());
        std::string text = plugin_display_name(key) + " is on, but it has nothing to run by hand.\n";
        if (types.count(Slic3r::PluginCapabilityType::SlicingPipeline))
            text += "\n- It changes slicing: it runs by itself every time you slice.";
        if (types.count(Slic3r::PluginCapabilityType::ResourceTexture))
            text += "\n- It adds texture packs: open Texture Displacement to use them.";
        if (types.count(Slic3r::PluginCapabilityType::Pages))
            text += "\n- It adds web pages (tabs). BambuOrca-Studio does not have OrcaSlicer's plugin pages yet, so these do not show.";
        if (types.count(Slic3r::PluginCapabilityType::PrinterConnection))
            text += "\n- It adds a printer connection. BambuOrca-Studio uses Bambu Lab's own printer connection, so this does not show.";
        if (types.empty())
            text += "\nIt did not register any features.";
        wxMessageBox(wxString::FromUTF8(text), APP_TITLE, wxOK | wxICON_INFORMATION);
        return;
    }
    size_t index = 0;
    if (scripts.size() > 1) {
        std::vector<wxString> labels;
        for (const auto &script : scripts)
            labels.push_back(wxString::FromUTF8(script.second));
        const int choice = bambuorca::pick_with_big_buttons(this, "Run plugin", "Tap what to run:", labels);
        if (choice < 0)
            return;
        index = size_t(choice);
    }
    run_script(scripts[index].first, scripts[index].second);
#endif
}

void BambuOrcaPluginsDialog::on_settings(wxCommandEvent &)
{
#if BAMBUORCA_PYTHON_PLUGINS
    const std::string key = selected_key();
    if (key.empty()) {
        wxMessageBox("Tap a plugin in the list first.", "Plugin settings", wxOK | wxICON_INFORMATION, this);
        return;
    }
    Slic3r::GUI::BambuOrcaPluginSettingsDialog dlg(this, key);
    dlg.ShowModal();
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
