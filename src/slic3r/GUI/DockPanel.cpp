#include "DockPanel.hpp"

#include "GUI_App.hpp"
#include "Plater.hpp"
#include "Widgets/WebHosting.hpp"

#include <string>
#include "slic3r/GUI/WebPanel.hpp"
#include <wx/weakref.h>

#include <algorithm>
#include <utility>
#include <wx/webview.h>
#include <wx/button.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include "I18N.hpp"
#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI {

std::string plugin_pane_name(const std::string& plugin_key, const std::string& title)
{
    std::string name = "plugin:" + plugin_key + ":" + title;
    std::replace_if(name.begin(), name.end(), [](char c) { return c == '|' || c == ';' || c == '=' || c == '\\'; }, '_');
    return name;
}

DockPanel::DockPanel(wxWindow*          parent,
                     const std::string& html,
                     MessageHandler     on_message,
                     CloseHandler       on_close,
                     CloseHandler       on_destroyed,
                     const wxString&    title)
    : WebPanel(parent, web_hosting::orca_bridge_script())
    , m_html(html)
    , m_on_message(std::move(on_message))
    , m_on_close(std::move(on_close))
    , m_on_destroyed(std::move(on_destroyed))
{
    // A link asking for a new window has nowhere to open from a docked panel.
    browser()->Bind(wxEVT_WEBVIEW_NEWWINDOW, [](wxWebViewEvent& event) { event.Veto(); });
    build_header(title);
}

void DockPanel::build_header(const wxString& title)
{
    auto* header = new wxPanel(this, wxID_ANY);
    header->SetBackgroundColour(wxGetApp().get_window_default_clr());
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* label = new wxStaticText(header, wxID_ANY, title.empty() ? _L("Plugin panel") : title);
    wxFont font = label->GetFont();
    font.SetPointSize(font.GetPointSize() + 2);
    font.SetWeight(wxFONTWEIGHT_BOLD);
    label->SetFont(font);
    label->SetForegroundColour(wxGetApp().get_label_clr_default());
    row->Add(label, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, FromDIP(10));

    const wxSize big(FromDIP(104), FromDIP(40));
    m_float_btn = new wxButton(header, wxID_ANY, _L("Pop out"), wxDefaultPosition, big);
    m_float_btn->SetToolTip(_L("Move this panel into its own window, or dock it next to the plate again"));
    auto* close_btn = new wxButton(header, wxID_ANY, _L("Close"), wxDefaultPosition, big);
    row->Add(m_float_btn, 0, wxALIGN_CENTER_VERTICAL | wxALL, FromDIP(4));
    row->Add(close_btn, 0, wxALIGN_CENTER_VERTICAL | wxTOP | wxBOTTOM | wxRIGHT, FromDIP(4));
    header->SetSizer(row);

    m_float_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        if (Plater* plater = wxGetApp().plater()) {
            plater->float_dock_pane(this, !plater->is_dock_pane_floating(this));
            update_float_button();
        }
    });
    close_btn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { request_close(); });

    if (wxSizer* sizer = GetSizer())
        sizer->Insert(0, header, 0, wxEXPAND);
    wxGetApp().UpdateDarkUIWin(header);
}

void DockPanel::update_float_button()
{
    if (m_float_btn == nullptr)
        return;
    Plater* plater = wxGetApp().plater();
    m_float_btn->SetLabel(plater != nullptr && plater->is_dock_pane_floating(this) ? _L("Dock") : _L("Pop out"));
}

DockPanel::~DockPanel()
{
    if (m_on_destroyed)
        m_on_destroyed();
}

bool DockPanel::on_page_message(const std::string& kind, const nlohmann::json& data)
{
    if (kind == "message") {
        if (m_on_message)
            m_on_message(data);
        return true;
    }
    if (kind == "close") {
        request_close();
        return true;
    }
    return false;
}

void DockPanel::push_message(const nlohmann::json& data)
{
    if (!m_closing)
        post_to_page(data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

void DockPanel::fire_close()
{
    if (m_closing)
        return;
    m_closing = true;
    if (m_on_close) {
        CloseHandler on_close = std::move(m_on_close);
        m_on_close            = nullptr;
        on_close();
    }
}

void DockPanel::request_close()
{
    if (m_closing)
        return;
    fire_close();
    // A page-requested close arrives inside the web view's script callback, so destroy later; another
    // close path may have destroyed the panel by then.
    wxWeakRef<DockPanel> self(this);
    CallAfter([self]() {
        if (self)
            self->remove_pane();
    });
}

void DockPanel::destroy_silently()
{
    m_closing  = true;
    m_on_close = nullptr;
    remove_pane();
}

void DockPanel::remove_pane()
{
    if (Plater* plater = wxGetApp().plater())
        plater->remove_dock_pane(this);
    else
        Destroy();
}

}} // namespace Slic3r::GUI
