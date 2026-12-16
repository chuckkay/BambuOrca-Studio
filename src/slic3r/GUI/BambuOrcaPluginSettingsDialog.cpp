#include "BambuOrcaPluginSettingsDialog.hpp"

#include "GUI_App.hpp"
#include "I18N.hpp"
#include "MsgDialog.hpp"
#include "WebDialog.hpp"

#include "slic3r/plugin/PluginConfig.hpp"
#include "slic3r/plugin/PluginManager.hpp"
#include "slic3r/plugin/PythonInterpreter.hpp"
#include "slic3r/plugin/PythonPluginInterface.hpp"

#include <boost/log/trivial.hpp>

#include <wx/button.h>
#include <wx/listbox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include <memory>
#include <vector>

#include <nlohmann/json.hpp>

namespace Slic3r { namespace GUI {

namespace {

wxButton* settings_button(wxWindow* parent, const wxString& label, int width_dip = 170)
{
    auto* b = new wxButton(parent, wxID_ANY, label, wxDefaultPosition, parent->FromDIP(wxSize(width_dip, 48)));
    b->SetMinSize(parent->FromDIP(wxSize(width_dip, 48)));
    return b;
}

std::string json_for_script(const nlohmann::json& j)
{
    std::string s = j.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    // Keep "</script" out of inline scripts.
    std::string out;
    for (char c : s)
        out += c == '<' ? std::string("\\u003c") : std::string(1, c);
    return out;
}

// OrcaSlicer's custom configuration page bridge (resources/web/dialog/js/plugin-config-ui.js),
// placed in the top-level page: the page is its own parent, so parent.postMessage lands on it.
std::string custom_config_document(const std::string& html, const nlohmann::json& config)
{
    const std::string bridge = R"JS(<script>
(function () {
  var handlers = [];
  var current = __BO_CONFIG__;
  var context = { scope: 'global', readOnly: false };
  function toHost(msg) {
    try {
      window.wx.postMessage(JSON.stringify({ channel: 'orca', kind: 'message', data: msg }));
    } catch (e) {}
  }
  window.orca = {
    getConfig: function () { return current; },
    saveConfig: function (cfg) { toHost({ __orca: 'save', config: cfg }); },
    restoreDefaults: function () { toHost({ __orca: 'restore' }); },
    getContext: function () { return context; },
    postMessage: function (d) { toHost(d); },
    onConfig: function (cb) {
      if (typeof cb !== 'function') return;
      handlers.push(cb);
      try { cb(current); } catch (e) {}
    },
    onTheme: function () {},
    onMessage: function () {}
  };
  window.__orcaDispatch = function (payload) {
    var data = payload ? payload.data : null;
    if (data && data.__orca === 'config') {
      current = data.config || {};
      handlers.forEach(function (h) { try { h(current); } catch (e) {} });
    }
  };
  window.addEventListener('message', function (event) {
    var d = event.data;
    if (!d || typeof d !== 'object') return;
    if (d.__orca === 'save' || d.__orca === 'restore') toHost(d);
  });
})();
</script>)JS";
    std::string b = bridge;
    const std::string marker = "__BO_CONFIG__";
    b.replace(b.find(marker), marker.size(), json_for_script(config));
    return "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">" +
           b + "</head><body>" + html + "</body></html>";
}

} // namespace

BambuOrcaPluginSettingsDialog::BambuOrcaPluginSettingsDialog(wxWindow* parent, const std::string& plugin_key)
    : wxDialog(parent, wxID_ANY, _L("Plugin settings"), wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
{
    SetBackgroundColour(*wxWHITE);
    const int gap = FromDIP(8);

    std::vector<PluginCapabilityId> ids;
    for (const auto& cap : PluginManager::instance().get_plugin_capabilities(plugin_key, PluginCapabilityType::Unknown, /*only_enabled=*/false))
        if (cap && !cap->identity().name.empty())
            ids.push_back(cap->identity());

    auto* root = new wxBoxSizer(wxVERTICAL);
    if (ids.empty()) {
        root->Add(new wxStaticText(this, wxID_ANY, _L("This plugin has nothing to configure, or it is not loaded.\nTurn it on first.")),
                  0, wxALL, gap * 2);
        auto* close = settings_button(this, _L("Close"));
        close->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CLOSE); });
        root->Add(close, 0, wxALIGN_RIGHT | wxALL, gap);
        SetSizerAndFit(root);
        CenterOnParent();
        return;
    }

    auto* body = new wxBoxSizer(wxHORIZONTAL);
    auto* list = new wxListBox(this, wxID_ANY);
    wxFont lf = list->GetFont();
    lf.SetPointSize(lf.GetPointSize() + 3);
    list->SetFont(lf);
    for (const PluginCapabilityId& id : ids)
        list->Append(from_u8(id.name) + "  (" + from_u8(PluginConfig::capability_type_label(id.type)) + ")");
    list->SetMinSize(FromDIP(wxSize(300, 420)));
    body->Add(list, 0, wxEXPAND | wxALL, gap);

    auto* right = new wxBoxSizer(wxVERTICAL);
    auto* hint = new wxStaticText(this, wxID_ANY, _L("Settings saved here (JSON). A process can override them under Process > Others > Plugin Configuration."));
    hint->Wrap(FromDIP(520));
    right->Add(hint, 0, wxALL, gap);
    auto* text = new wxTextCtrl(this, wxID_ANY, "", wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE);
    text->SetFont(wxFont(wxFontInfo(12).Family(wxFONTFAMILY_TELETYPE)));
    text->SetMinSize(FromDIP(wxSize(540, 360)));
    right->Add(text, 1, wxEXPAND | wxALL, gap);
    auto* status = new wxStaticText(this, wxID_ANY, "");
    right->Add(status, 0, wxLEFT | wxRIGHT, gap);

    auto* row = new wxBoxSizer(wxHORIZONTAL);
    auto* custom  = settings_button(this, _L("Open settings page"), 220);
    auto* save    = settings_button(this, _L("Save"));
    auto* restore = settings_button(this, _L("Restore defaults"), 200);
    auto* close   = settings_button(this, _L("Close"), 140);
    row->Add(custom, 0, wxRIGHT, gap);
    row->AddStretchSpacer(1);
    row->Add(save, 0, wxRIGHT, gap);
    row->Add(restore, 0, wxRIGHT, gap);
    row->Add(close, 0);
    right->Add(row, 0, wxEXPAND | wxALL, gap);
    body->Add(right, 1, wxEXPAND);
    root->Add(body, 1, wxEXPAND);
    SetSizerAndFit(root);

    auto current = std::make_shared<int>(0);
    auto load = [ids, current, text, custom, status]() {
        const PluginCapabilityId& id = ids[size_t(*current)];
        const nlohmann::json resp = PluginConfig::get_config_response(id);
        text->SetValue(from_u8(resp.value("config", nlohmann::json::object()).dump(2)));
        const auto cap = PluginManager::instance().get_plugin_capability(id, false);
        custom->Show(cap && cap->config_ui_available());
        status->SetLabel("");
        if (custom->GetParent())
            custom->GetParent()->Layout();
    };

    list->Bind(wxEVT_LISTBOX, [current, load](wxCommandEvent& e) {
        if (e.GetSelection() != wxNOT_FOUND) {
            *current = e.GetSelection();
            load();
        }
    });
    save->Bind(wxEVT_BUTTON, [this, ids, current, text, status](wxCommandEvent&) {
        const PluginCapabilityId& id = ids[size_t(*current)];
        const nlohmann::json resp = PluginConfig::save_config_response(id, into_u8(text->GetValue()));
        if (resp.value("ok", false))
            status->SetLabel(_L("Saved."));
        else
            MessageDialog(this, from_u8(resp.value("error", std::string("The settings were not saved."))), _L("Plugin settings"),
                          wxOK | wxICON_WARNING).ShowModal();
    });
    restore->Bind(wxEVT_BUTTON, [this, ids, current, load](wxCommandEvent&) {
        const PluginCapabilityId& id = ids[size_t(*current)];
        if (wxMessageBox(_L("Restore the plugin's default settings?"), _L("Restore defaults"),
                         wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, this) != wxYES)
            return;
        const nlohmann::json resp = PluginConfig::restore_config_response(id);
        load();
        if (!resp.value("ok", false) && !resp.value("error", std::string()).empty())
            MessageDialog(this, from_u8(resp.value("error", std::string())), _L("Plugin settings"), wxOK | wxICON_WARNING).ShowModal();
    });
    custom->Bind(wxEVT_BUTTON, [this, ids, current, load](wxCommandEvent&) {
        const PluginCapabilityId id = ids[size_t(*current)];
        const auto cap = PluginManager::instance().get_plugin_capability(id, false);
        if (!cap || !cap->config_ui_available())
            return;
        std::string html;
        try {
            PythonGILState gil;
            html = cap->get_config_ui();
        } catch (const std::exception& ex) {
            MessageDialog(this, _L("The plugin's settings page failed to load: ") + from_u8(ex.what()), _L("Plugin settings"),
                          wxOK | wxICON_WARNING).ShowModal();
            return;
        }
        const nlohmann::json config = PluginConfig::get_config_response(id).value("config", nlohmann::json::object());
        WebDialog* dlg = nullptr;
        dlg = new WebDialog(this, _L("Plugin settings"), custom_config_document(html, config), FromDIP(wxSize(820, 660)),
            [dlg_holder = &dlg, id, this](const nlohmann::json& data) {
                if (!data.is_object())
                    return;
                const std::string kind = data.value("__orca", std::string());
                if (kind != "save" && kind != "restore")
                    return;
                const nlohmann::json value = data.contains("config") ? data.at("config") : nlohmann::json::object();
                // Leave the webview callback stack before touching files or Python.
                this->CallAfter([dlg_holder, id, kind, value, this]() {
                    WebDialog* d = *dlg_holder;
                    nlohmann::json resp = kind == "save" ? PluginConfig::save_config_response(id, value)
                                                         : PluginConfig::restore_config_response(id);
                    if (!resp.value("ok", false)) {
                        MessageDialog(this, from_u8(resp.value("error", std::string("The settings were not saved."))),
                                      _L("Plugin settings"), wxOK | wxICON_WARNING).ShowModal();
                        return;
                    }
                    if (d != nullptr && d->is_open()) {
                        nlohmann::json cfg = PluginConfig::get_config_response(id).value("config", nlohmann::json::object());
                        d->push_message({{"__orca", "config"}, {"config", cfg}});
                    }
                });
            },
            nullptr, nullptr, nullptr);
        dlg->ShowModal();
        dlg->Destroy();
        dlg = nullptr;
        load();
    });
    close->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EndModal(wxID_CLOSE); });

    list->SetSelection(0);
    load();
    wxGetApp().UpdateDlgDarkUI(this);
    CenterOnParent();
}

}} // namespace Slic3r::GUI
