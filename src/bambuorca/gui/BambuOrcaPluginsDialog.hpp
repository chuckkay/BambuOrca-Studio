#ifndef BAMBUORCA_PLUGINS_DIALOG_HPP
#define BAMBUORCA_PLUGINS_DIALOG_HPP

#include <wx/dialog.h>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include <wx/string.h>

class wxButton;
class wxListBox;
class wxStaticText;

namespace bambuorca {

// Start the embedded interpreter and scan bambuorca_plugins. Safe to call
// when the interpreter was not built in; it logs and returns. When an Orca Cloud
// sign-in is stored, its installed cloud plugins are scanned too (no network here).
void initialize_local_plugins();
void shutdown_local_plugins();

void show_plugins_dialog(wxWindow *parent);

// "Run plugin..." menu: one big button per Script feature of the plugins that are on.
void show_run_plugin_dialog(wxWindow *parent);

// One big button per label; returns the tapped index or -1.
int pick_with_big_buttons(wxWindow *parent, const wxString &title, const wxString &prompt, const std::vector<wxString> &labels);

} // namespace bambuorca

// Plugins manager: local .py side-loads plus Orca Cloud Plugin Hub plugins
// (sign in with Google / GitHub / Apple, sync subscriptions, install / update / unsubscribe).
class BambuOrcaPluginsDialog : public wxDialog
{
public:
    explicit BambuOrcaPluginsDialog(wxWindow *parent);

private:
    // rescan: re-read plugin folders (drops cloud-only rows), then re-sync when signed in.
    void reload(bool rescan);
    void refresh_list();
    void update_account_ui();
    // Runs work on a worker thread behind a modal "please wait" box. Returns false when the
    // user pressed Cancel (only offered when can_cancel).
    bool run_with_wait(const wxString &message, bool can_cancel, const std::function<void(const std::atomic_bool &)> &work);
    bool sync_cloud(bool quiet);
    std::string selected_key() const;

    void on_sign_in(int provider);
    void on_sign_out(wxCommandEvent &);
    void on_sync(wxCommandEvent &);
    void on_cloud_install(wxCommandEvent &);
    void on_unsubscribe(wxCommandEvent &);
    void on_install(wxCommandEvent &);
    void on_load(wxCommandEvent &);
    void on_run(wxCommandEvent &);
    // Loads the plugin behind a wait box that keeps permission prompts working; true when it is on.
    bool turn_on(const std::string &key, bool show_errors);
    void on_settings(wxCommandEvent &);
    void on_unload(wxCommandEvent &);
    void on_remove(wxCommandEvent &);

    wxListBox    *m_list = nullptr;
    wxStaticText *m_status = nullptr;
    wxStaticText *m_account = nullptr;
    wxButton     *m_google = nullptr;
    wxButton     *m_github = nullptr;
    wxButton     *m_apple = nullptr;
    wxButton     *m_sign_out = nullptr;
    wxButton     *m_sync = nullptr;
    wxButton     *m_cloud_install = nullptr;
    wxButton     *m_unsubscribe = nullptr;
};

#endif
