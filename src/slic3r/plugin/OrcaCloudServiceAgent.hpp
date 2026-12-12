#pragma once

// BAMBUORCA: slim Orca Cloud account client, used only to sign in to Orca Cloud and
// read / install the user's Plugin Hub plugins. It is separate from Bambu Cloud
// (NetworkAgent) and never touches the Bambu Lab login, printers or presets.
//
// Sign-in: Supabase GoTrue OAuth with PKCE at auth.orcaslicer.com (Google, GitHub or
// Apple) in the default web browser. The browser comes back to a one-shot loopback
// listener on http://localhost:41172/callback (41173 / 41174 when busy), the same
// redirect OrcaSlicer 2.5.3 uses. Only the refresh token and the user's id / names are
// stored: Windows Credential Manager on Windows, wxSecretStore elsewhere.
//
// The plugin methods and their manifest parsing are copied from OrcaSlicer v2.5.3
// src/slic3r/Utils/OrcaCloudServiceAgent.cpp so CloudPluginService.cpp works unchanged.

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Slic3r {

struct PluginDescriptor;
struct PluginChangelog;

struct PluginDownloadData
{
    std::string plugin_id;
    std::string download_link;
    std::string requested_os;
    std::string returned_os;
};

struct PluginDownloadNotFound
{
    std::string id;
    std::string reason;
};

enum class OrcaLoginProvider { Google, GitHub, Apple };

class OrcaCloudServiceAgent
{
public:
    // One shared client for the app. Created on first use.
    static std::shared_ptr<OrcaCloudServiceAgent> instance();

    OrcaCloudServiceAgent();
    ~OrcaCloudServiceAgent();
    OrcaCloudServiceAgent(const OrcaCloudServiceAgent&)            = delete;
    OrcaCloudServiceAgent& operator=(const OrcaCloudServiceAgent&) = delete;

    // Reads the stored sign-in (no network). After this, get_user_id() returns the stored
    // user so installed cloud plugins can be found at startup. Returns true when one was found.
    bool load_stored_session();

    // Blocking browser sign-in. Opens the default browser and waits for the loopback
    // callback until timeout, or until *cancel becomes true. Run it off the GUI thread
    // (wxLaunchDefaultBrowser is marshalled to the GUI thread by the caller-supplied opener).
    // open_url is called once with the authorize URL; it must open it in the browser.
    bool sign_in_with_browser(OrcaLoginProvider provider,
                              const std::function<void(const std::string&)>& open_url,
                              const std::atomic_bool* cancel,
                              std::chrono::seconds timeout,
                              std::string& error);

    // Revokes the session on the server (best effort) and removes the stored token.
    void sign_out();

    bool        is_user_login();
    std::string get_user_id();
    std::string get_user_name();     // Orca Cloud username
    std::string get_user_nickname(); // display name
    std::string get_cloud_base_url() const { return m_cloud_base_url; }
    std::string get_plugin_hub_url() const { return m_cloud_base_url + "/app/plugins/plugin-hub"; }
    std::string get_plugin_url(const std::string& sharing_token) const;

    // Refreshes the access token when it is missing or expires within 15 minutes.
    // Returns false when no valid session could be obtained.
    bool ensure_token_fresh(const std::string& reason);

    // Plugin API (OrcaSlicer v2.5.3). Return 0 on success, an HTTP code or -1 on failure.
    int fetch_subscribed_manifests_into_descriptors(std::vector<PluginDescriptor>& descriptors,
                                                    std::vector<std::string>& not_found,
                                                    std::vector<std::string>& unauthorized);
    int fetch_mine_manifests_into_descriptors(std::vector<PluginDescriptor>& descriptors);
    int subscribe_plugin(const std::string& plugin_uuid);
    int unsubscribe_plugins(const std::vector<std::string>& plugin_uuids);
    int get_plugin_download_url(const std::string& uuid,
                                const std::string& requested_version,
                                std::vector<PluginDownloadData>& data,
                                std::vector<PluginDownloadNotFound>& not_found,
                                std::vector<std::string>& unauthorized);
    int fetch_plugin_changelogs(const std::vector<std::string>& uuids,
                                std::unordered_map<std::string, std::vector<PluginChangelog>>& changelog);

private:
    struct Session
    {
        std::string access_token;
        std::string refresh_token;
        std::string user_id;
        std::string user_name;
        std::string user_nickname;
        std::chrono::system_clock::time_point expires_at{};
    };

    enum class RefreshOutcome { Success, AuthRejected, Transient };

    RefreshOutcome refresh_with_token(const std::string& refresh_token, const std::string& reason);
    bool           apply_token_response(const std::string& body);
    void           persist_session();
    void           clear_session();

    // Requests against api.orcaslicer.com with the Bearer token. One retry after a 401.
    int http_request(const std::string& method, const std::string& path, const std::string& body,
                     std::string* response_body, unsigned int* http_code);
    int http_get(const std::string& path, std::string* response_body, unsigned int* http_code)
    { return http_request("GET", path, {}, response_body, http_code); }
    int http_post(const std::string& path, const std::string& body, std::string* response_body, unsigned int* http_code)
    { return http_request("POST", path, body, response_body, http_code); }
    int http_delete(const std::string& path, std::string* response_body, unsigned int* http_code)
    { return http_request("DELETE", path, {}, response_body, http_code); }
    // POST to auth.orcaslicer.com (token / logout). Sends the publishable apikey.
    bool http_post_auth(const std::string& url, const std::string& body, const std::string& bearer,
                        std::string* response_body, unsigned int* http_code);

    std::string m_api_base_url;
    std::string m_auth_base_url;
    std::string m_cloud_base_url;
    std::string m_pub_key;

    std::mutex m_session_mutex; // guards m_session
    std::mutex m_refresh_mutex; // one refresh at a time (Supabase rotates refresh tokens)
    Session    m_session;
};

} // namespace Slic3r
