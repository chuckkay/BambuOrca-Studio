#pragma once

// BAMBUORCA: OrcaSlicer 2.5.4 plugin pages (Pages capability), adapted to Bambu Studio's Notebook:
// each enabled Pages capability gets its own tab after the built-in tabs. PluginPage is Orca's page
// class unchanged (a WebPanel with the window.orca bridge); PluginPages builds each page the first
// time its tab is shown, and adds or removes tabs as plugins load and unload.

#include <slic3r/GUI/WebPanel.hpp>
#include <slic3r/plugin/PythonPluginInterface.hpp>
#include <slic3r/plugin/pluginTypes/pages/PagesPluginCapability.hpp>

#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <wx/panel.h>
#include <wx/string.h>
#include <wx/webview.h>

class wxWebViewEvent;
class wxWindow;

class Notebook;

namespace Slic3r {

class PluginPage : public GUI::WebPanel
{
public:
    PluginPage(wxWindow* parent, std::shared_ptr<PagesPluginCapability> capability);
    ~PluginPage() override;

    PluginPage() = delete;

    void detach_capability();
    void push_message(const std::string& message);

protected:
    std::optional<std::string> page_html() override;
    bool on_page_message(const std::string& kind, const nlohmann::json& data) override;

private:
    void on_new_window(wxWebViewEvent& event);

    std::shared_ptr<PagesPluginCapability> m_cap;
    std::shared_ptr<std::atomic<PluginPage*>> m_lifetime;
};

// The tab's page: an empty panel that builds its PluginPage the first time it is shown.
class PluginPageHost : public wxPanel
{
public:
    PluginPageHost(wxWindow* parent, std::shared_ptr<PagesPluginCapability> capability);
    PluginPage* get() const { return m_page; }
    void build();

private:
    std::shared_ptr<PagesPluginCapability> m_cap;
    PluginPage*                            m_page{nullptr};
};

class PluginPages
{
public:
    PluginPages() = default;
    ~PluginPages();

    PluginPages(const PluginPages&)            = delete;
    PluginPages& operator=(const PluginPages&) = delete;

    // The one instance, owned for the app's lifetime; MainFrame initializes it with its tab book.
    static PluginPages& instance();

    void initialize(Notebook* parent);
    void shutdown();

    void on_cap_register(const PluginCapabilityId& id);
    void on_cap_deregister(const PluginCapabilityId& id);
    void on_plugin_register(const std::string& plugin_key);
    void on_plugin_deregister(const std::string& plugin_key);

    void select_page(const PluginCapabilityId& id);
    // Builds the page behind the currently selected tab if it is a plugin page.
    void on_tab_selected();

private:
    std::shared_ptr<PagesPluginCapability> get_pages_cap(const PluginCapabilityId& id, bool is_enabled) const;
    bool create_page(const PluginCapabilityId& id);
    void remove_page(const PluginCapabilityId& id);

    std::map<PluginCapabilityId, PluginPageHost*> m_pages;
    std::vector<PluginCapabilityId>               m_order;
    Notebook*                                     m_parent{nullptr};
};

} // namespace Slic3r
