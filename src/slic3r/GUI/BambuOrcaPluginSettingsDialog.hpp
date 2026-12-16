#pragma once
// BAMBUORCA: global plugin configuration (OrcaSlicer's Plugins dialog > Config tab), in native
// touch-sized controls: the capabilities of one plugin on the left, its configuration as JSON on
// the right, with Save and Restore defaults. A capability that ships its own settings page
// (has_config_ui / get_config_ui) gets that page instead of the JSON editor.

#include <wx/dialog.h>

#include <string>

class wxWindow;

namespace Slic3r { namespace GUI {

class BambuOrcaPluginSettingsDialog : public wxDialog
{
public:
    BambuOrcaPluginSettingsDialog(wxWindow* parent, const std::string& plugin_key);
};

}} // namespace Slic3r::GUI
