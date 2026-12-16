#pragma once
// BAMBUORCA: touch-friendly picker for plugin capabilities (OrcaSlicer 2.5.4 PluginPickerDialog's
// capability path). One big button per capability; tap to pick, or Cancel.

#include <wx/dialog.h>
#include <wx/string.h>

#include <string>
#include <vector>

namespace Slic3r { namespace GUI {

class BambuOrcaPluginPicker : public wxDialog
{
public:
    struct Entry {
        std::string name;    // capability name stored in the preset
        wxString    label;   // big button text
        wxString    detail;  // second line (plugin name)
    };

    BambuOrcaPluginPicker(wxWindow* parent, const wxString& title, const wxString& prompt, std::vector<Entry> entries);

    // Index into the entries, or -1 when cancelled.
    int selection() const { return m_selection; }
    const Entry* selected() const { return m_selection >= 0 ? &m_entries[size_t(m_selection)] : nullptr; }

private:
    std::vector<Entry> m_entries;
    int                m_selection { -1 };
};

}} // namespace Slic3r::GUI
