#include "BambuOrcaPluginPicker.hpp"

#include "GUI_App.hpp"
#include "I18N.hpp"

#include <wx/button.h>
#include <wx/scrolwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

namespace Slic3r { namespace GUI {

BambuOrcaPluginPicker::BambuOrcaPluginPicker(wxWindow* parent, const wxString& title, const wxString& prompt,
                                             std::vector<Entry> entries)
    : wxDialog(parent, wxID_ANY, title, wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
    , m_entries(std::move(entries))
{
    SetBackgroundColour(*wxWHITE);
    const int gap = FromDIP(10);
    auto* top = new wxBoxSizer(wxVERTICAL);

    auto* text = new wxStaticText(this, wxID_ANY, prompt);
    text->SetFont(wxGetApp().bold_font());
    top->Add(text, 0, wxALL, gap);

    auto* scroll = new wxScrolledWindow(this, wxID_ANY);
    scroll->SetScrollRate(0, FromDIP(20));
    auto* list = new wxBoxSizer(wxVERTICAL);
    for (size_t i = 0; i < m_entries.size(); ++i) {
        wxString label = m_entries[i].label;
        if (!m_entries[i].detail.empty())
            label += "\n" + m_entries[i].detail;
        auto* btn = new wxButton(scroll, wxID_ANY, label, wxDefaultPosition, FromDIP(wxSize(460, 64)));
        btn->SetMinSize(FromDIP(wxSize(460, 64)));
        btn->SetFont(wxGetApp().normal_font());
        btn->Bind(wxEVT_BUTTON, [this, i](wxCommandEvent&) {
            m_selection = int(i);
            EndModal(wxID_OK);
        });
        list->Add(btn, 0, wxEXPAND | wxBOTTOM, gap);
    }
    scroll->SetSizer(list);
    scroll->SetMinSize(wxSize(FromDIP(480), std::min(FromDIP(420), int(m_entries.size()) * FromDIP(74) + gap)));
    top->Add(scroll, 1, wxEXPAND | wxLEFT | wxRIGHT, gap);

    auto* cancel = new wxButton(this, wxID_CANCEL, _L("Cancel"), wxDefaultPosition, FromDIP(wxSize(160, 48)));
    cancel->SetMinSize(FromDIP(wxSize(160, 48)));
    cancel->SetFont(wxGetApp().normal_font());
    top->Add(cancel, 0, wxALIGN_RIGHT | wxALL, gap);

    SetSizerAndFit(top);
    wxGetApp().UpdateDlgDarkUI(this);
    CenterOnParent();
}

}} // namespace Slic3r::GUI
