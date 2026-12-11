// BambuOrca-Studio: Orca Cloud hub login and catalog download are not linked.
// Every cloud entry point fails with a local-side-load message. Local install,
// discovery, and load go through PluginManager and never call this service.

#include "CloudPluginService.hpp"

#include "PluginDescriptor.hpp"

#include <boost/log/trivial.hpp>

namespace Slic3r {

namespace {
constexpr const char *kCloudDisabled =
    "Orca Cloud hub is disabled in BambuOrca-Studio. Side-load a local .py plugin instead.";
}

void CloudPluginService::set_cloud_agent(std::shared_ptr<OrcaCloudServiceAgent> agent)
{
    m_orca_agent = std::move(agent);
    BOOST_LOG_TRIVIAL(info) << "BambuOrca: ignoring Orca Cloud plugin agent (local side-load only)";
}

std::shared_ptr<OrcaCloudServiceAgent> CloudPluginService::get_cloud_agent() const { return nullptr; }

bool CloudPluginService::can_fetch_cloud_plugins() const { return false; }

bool CloudPluginService::fetch_manifests_into_descriptors(std::vector<PluginDescriptor> &,
                                                          std::vector<std::string> &,
                                                          std::vector<std::string> &) const
{
    return false;
}

bool CloudPluginService::request_cloud_subscribe(const std::string &, std::string &error) const
{
    error = kCloudDisabled;
    return false;
}

bool CloudPluginService::request_cloud_unsubscribe(const PluginDescriptor &, std::string &error) const
{
    error = kCloudDisabled;
    return false;
}

bool CloudPluginService::download_cloud_plugin(PluginDescriptor &, const std::string &, CloudPluginDownload &,
                                               std::string &error) const
{
    error = kCloudDisabled;
    return false;
}

bool CloudPluginService::fetch_plugin_changelog(const PluginDescriptor &, std::vector<PluginChangelog> &,
                                                std::string &error) const
{
    error = kCloudDisabled;
    return false;
}

bool CloudPluginService::fetch_plugin_changelog(const std::vector<PluginDescriptor> &,
                                                std::unordered_map<std::string, std::vector<PluginChangelog>> &,
                                                std::string &error) const
{
    error = kCloudDisabled;
    return false;
}

} // namespace Slic3r
