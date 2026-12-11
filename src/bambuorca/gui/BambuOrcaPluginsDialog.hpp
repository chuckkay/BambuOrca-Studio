#ifndef BAMBUORCA_PLUGINS_DIALOG_HPP
#define BAMBUORCA_PLUGINS_DIALOG_HPP

#include <wx/dialog.h>

class wxListBox;
class wxStaticText;

namespace bambuorca {

// Start the embedded interpreter and scan bambuorca_plugins. Safe to call
// when the interpreter was not built in; it logs and returns.
void initialize_local_plugins();
void shutdown_local_plugins();

void show_plugins_dialog(wxWindow *parent);

} // namespace bambuorca

// Local side-load manager. Orca Cloud hub login is not offered.
class BambuOrcaPluginsDialog : public wxDialog
{
public:
    explicit BambuOrcaPluginsDialog(wxWindow *parent);

private:
    void reload();
    void on_install(wxCommandEvent &);
    void on_load(wxCommandEvent &);
    void on_unload(wxCommandEvent &);
    void on_remove(wxCommandEvent &);

    wxListBox   *m_list = nullptr;
    wxStaticText *m_status = nullptr;
};

#endif
