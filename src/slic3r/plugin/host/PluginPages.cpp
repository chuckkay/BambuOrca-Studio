#include "slic3r/GUI/I18N.hpp" // BAMBUORCA: _L/_u8L before any wx header
#include "PluginPages.hpp"
#include "slic3r/plugin/BambuOrcaPidT.hpp"

#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/Notebook.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/plugin/PluginManager.hpp"

#include <algorithm>
#include <boost/log/trivial.hpp>
#include <exception>
#include <nlohmann/json.hpp>
#include <wx/app.h>
#include <wx/sizer.h>

namespace Slic3r {
namespace {

// OrcaSlicer 2.5.4's plugin-page bridge, unchanged: window.orca.postMessage / onMessage.
constexpr char PLUGIN_PAGE_BRIDGE_JS[] = R"JS(
(function () {
  if (window.top !== window.self) return;
  if (window.orca) return;
  var handlers = [];
  function deliver(payload, attempts) {
    try {
      if (window.wx && typeof window.wx.postMessage === 'function') {
        window.wx.postMessage(payload);
        return;
      }
    } catch (e) { /* retry while the native handler is being registered */ }
    if (attempts < 100)
      window.setTimeout(function () { deliver(payload, attempts + 1); }, 25);
  }
  function send(data) {
    deliver(JSON.stringify({
      channel: 'orca', kind: 'message', data: (data === undefined ? null : data)
    }), 0);
  }
  window.orca = {
    postMessage: function (data) { send(data); },
    onMessage: function (callback) {
      if (typeof callback === 'function') handlers.push(callback);
    }
  };
  window.__orcaDispatch = function (payload) {
    var data = payload ? payload.data : null;
    for (var i = 0; i < handlers.length; i++) {
      try { handlers[i](data); } catch (e) {}
    }
  };
})();
)JS";

} // namespace

PluginPage::PluginPage(wxWindow* parent, std::shared_ptr<PagesPluginCapability> capability)
    : GUI::WebPanel(parent, PLUGIN_PAGE_BRIDGE_JS)
    , m_cap(std::move(capability))
    , m_lifetime(std::make_shared<std::atomic<PluginPage*>>(this))
{
    browser()->Bind(wxEVT_WEBVIEW_NEWWINDOW, &PluginPage::on_new_window, this);

    const std::shared_ptr<std::atomic<PluginPage*>> lifetime = m_lifetime;
    m_cap->set_message_sender([lifetime](const std::string& message) {
        if (wxTheApp == nullptr)
            return;

        GUI::wxGetApp().CallAfter([lifetime, message] {
            if (PluginPage* page = lifetime->load(std::memory_order_acquire))
                page->push_message(message);
        });
    });
}

PluginPage::~PluginPage()
{
    detach_capability();
    if (m_lifetime)
        m_lifetime->store(nullptr, std::memory_order_release);
}

void PluginPage::detach_capability()
{
    if (m_lifetime)
        m_lifetime->store(nullptr, std::memory_order_release);
    if (m_cap)
        m_cap->clear_message_sender();
    m_cap.reset();
}

std::optional<std::string> PluginPage::page_html()
{
    if (m_cap == nullptr)
        return std::nullopt;

    try {
        return m_cap->get_ui();
    } catch (const std::exception& error) {
        BOOST_LOG_TRIVIAL(error) << "Failed to load plugin page '" << m_cap->name() << "': " << error.what();
    } catch (...) {
        BOOST_LOG_TRIVIAL(error) << "Failed to load plugin page '" << m_cap->name() << "'";
    }
    detach_capability();
    return std::nullopt;
}

void PluginPage::on_new_window(wxWebViewEvent& event)
{
    const wxString url = event.GetURL();
    if (!url.empty())
        browser()->LoadURL(url);
    event.Veto();
}

bool PluginPage::on_page_message(const std::string& kind, const nlohmann::json& data)
{
    if (kind != "message")
        return false;
    if (!m_cap)
        return true;

    try {
        m_cap->on_message(data.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    } catch (const std::exception& error) {
        BOOST_LOG_TRIVIAL(error) << "Plugin page message handler failed for '" << m_cap->name() << "': " << error.what();
    } catch (...) {
        BOOST_LOG_TRIVIAL(error) << "Plugin page message handler failed for '" << m_cap->name() << "'";
    }
    return true;
}

void PluginPage::push_message(const std::string& message)
{
    post_to_page(nlohmann::json::accept(message)
                     ? message
                     : nlohmann::json(message).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
}

PluginPageHost::PluginPageHost(wxWindow* parent, std::shared_ptr<PagesPluginCapability> capability)
    : wxPanel(parent, wxID_ANY)
    , m_cap(std::move(capability))
{
    SetBackgroundColour(GUI::wxGetApp().get_window_default_clr());
    SetSizer(new wxBoxSizer(wxVERTICAL));
    Bind(wxEVT_SHOW, [this](wxShowEvent& event) {
        if (event.IsShown())
            CallAfter([this]() { build(); });
        event.Skip();
    });
}

void PluginPageHost::build()
{
    if (m_page != nullptr || !m_cap)
        return;
    m_page = new PluginPage(this, m_cap);
    GetSizer()->Add(m_page, 1, wxEXPAND);
    Layout();
}

PluginPages::~PluginPages()
{
    shutdown();
}

PluginPages& PluginPages::instance()
{
    static PluginPages pages;
    return pages;
}

void PluginPages::initialize(Notebook* parent)
{
    shutdown();
    m_parent = parent;
    if (m_parent == nullptr)
        return;

    for (const auto& capability : PluginManager::instance().get_plugin_capabilities("", PluginCapabilityType::Pages)) {
        if (capability)
            create_page(capability->identity());
    }
}

void PluginPages::shutdown()
{
    for (const PluginCapabilityId& id : std::vector<PluginCapabilityId>(m_order))
        remove_page(id);
    m_parent = nullptr;
}

std::shared_ptr<PagesPluginCapability> PluginPages::get_pages_cap(const PluginCapabilityId& id, bool is_enabled) const
{
    auto capability = PluginManager::instance().get_plugin_capability(id, /*only_enabled=*/false);
    if (!capability || capability->is_enabled() != is_enabled || capability->type() != PluginCapabilityType::Pages)
        return nullptr;

    return std::dynamic_pointer_cast<PagesPluginCapability>(capability);
}

bool PluginPages::create_page(const PluginCapabilityId& id)
{
    if (m_parent == nullptr || m_pages.find(id) != m_pages.end())
        return false;

    auto capability = get_pages_cap(id, true);
    if (!capability)
        return false;

    const std::string title = capability->name().empty() ? id.name : capability->name();

    auto* host = new PluginPageHost(m_parent, std::move(capability));
    // After every built-in tab, so Bambu Studio's fixed tab positions (tp3DEditor, tpMonitor...) hold.
    m_parent->AddPage(host, wxString::FromUTF8(title), "", "", false);
    m_pages.emplace(id, host);
    m_order.push_back(id);
    return true;
}

void PluginPages::on_cap_register(const PluginCapabilityId& id)
{
    if (m_parent != nullptr)
        create_page(id);
}

void PluginPages::on_cap_deregister(const PluginCapabilityId& id)
{
    remove_page(id);
}

void PluginPages::on_plugin_register(const std::string& plugin_key)
{
    for (const auto& capability : PluginManager::instance().get_plugin_capabilities(plugin_key, PluginCapabilityType::Pages)) {
        if (capability)
            on_cap_register(capability->identity());
    }
}

void PluginPages::on_plugin_deregister(const std::string& plugin_key)
{
    for (const PluginCapabilityId& id : std::vector<PluginCapabilityId>(m_order))
        if (id.plugin_key == plugin_key)
            remove_page(id);
}

void PluginPages::remove_page(const PluginCapabilityId& id)
{
    auto it = m_pages.find(id);
    if (it == m_pages.end())
        return;

    PluginPageHost* host = it->second;
    if (PluginPage* built = host->get())
        built->detach_capability();

    m_pages.erase(it);
    m_order.erase(std::remove(m_order.begin(), m_order.end(), id), m_order.end());

    const int idx = m_parent != nullptr ? m_parent->FindPage(host) : wxNOT_FOUND;
    if (idx != wxNOT_FOUND) {
        if (m_parent->GetSelection() == idx)
            m_parent->SetSelection(0);
        m_parent->RemovePage(idx);
    }
    host->Destroy();
}

void PluginPages::select_page(const PluginCapabilityId& id)
{
    auto it = m_pages.find(id);
    if (m_parent == nullptr || it == m_pages.end())
        return;
    const int idx = m_parent->FindPage(it->second);
    if (idx != wxNOT_FOUND) {
        m_parent->SetSelection(idx);
        it->second->build();
    }
}

void PluginPages::on_tab_selected()
{
    if (m_parent == nullptr)
        return;
    wxWindow* current = m_parent->GetCurrentPage();
    for (auto& [id, host] : m_pages)
        if (host == current)
            host->build();
}

} // namespace Slic3r
