#include "OrcaCloudServiceAgent.hpp"

// boost/asio must come before <windows.h> so winsock2.h wins over winsock.h.
#include <boost/asio.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/beast/core/detail/base64.hpp>
#include <boost/log/trivial.hpp>

#include <nlohmann/json.hpp>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <random>
#include <sstream>
#include <thread>
#include <utility>
#ifndef _WIN32
#include <cerrno>
#include <sys/select.h>
#endif

#include <wx/defs.h>
#if !defined(_WIN32) && wxUSE_SECRETSTORE
#include <wx/secretstore.h>
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>
// CredReadW / CredWriteW / CredDeleteW / CredFree live in Advapi32 (a default MSVC library;
// named here so the link never depends on CMAKE_CXX_STANDARD_LIBRARIES).
#ifdef _MSC_VER
#pragma comment(lib, "Advapi32.lib")
#endif
#endif

#include "slic3r/Utils/Http.hpp"
#include "slic3r/plugin/PluginDescriptor.hpp"

#ifndef BAMBUORCA_FORK_VERSION
#define BAMBUORCA_FORK_VERSION "0.0.0"
#endif

namespace Slic3r {

using json = nlohmann::json;

namespace {

// Orca Cloud endpoints and publishable (public) key, as shipped in OrcaSlicer v2.5.3.
constexpr const char* ORCA_DEFAULT_API_URL   = "https://api.orcaslicer.com";
constexpr const char* ORCA_DEFAULT_AUTH_URL  = "https://auth.orcaslicer.com";
constexpr const char* ORCA_DEFAULT_CLOUD_URL = "https://cloud.orcaslicer.com";
constexpr const char* ORCA_DEFAULT_PUB_KEY   = "sb_publishable_lvVe_whOi80SU9BPSxM1kA_tbt9AbR_";

constexpr const char* ORCA_SUBSCRIBED_PLUGINS  = "/api/v1/plugins/subscriptions";
constexpr const char* ORCA_UNSUBSCRIBE_PLUGINS = "/api/v1/plugins/subscriptions";
constexpr const char* ORCA_PLUGINS_MINE        = "/api/v1/plugins/mine";
constexpr const char* ORCA_PLUGINS_BASE        = "/api/v1/plugins";
constexpr const char* ORCA_PLUGIN_DOWNLOAD_URL = "/api/v1/plugins/download";

constexpr int         LOOPBACK_PORT = 41172; // then 41173, 41174
constexpr const char* LOOPBACK_PATH = "/callback";
constexpr const char* TOKEN_PATH    = "/auth/v1/token";
constexpr const char* LOGOUT_PATH   = "/auth/v1/logout";
constexpr const char* AUTHORIZE_PATH = "/auth/v1/authorize";

constexpr std::chrono::seconds TOKEN_REFRESH_SKEW{900}; // 15 minutes, as Orca

// Stored sign-in. Own name so it never collides with OrcaSlicer's "OrcaSlicer/Auth".
constexpr const wchar_t* ORCA_CRED_TARGET_W = L"BambuOrca-Studio/OrcaCloud";
constexpr const char*    SECRET_SERVICE = "BambuOrca-Studio/OrcaCloud";
constexpr const char*    SECRET_USER    = "orca_refresh_token";

// Return a JSON field only when it is present as a string. Missing or non-string values normalize to empty.
std::string get_json_string_field(const json& j, const std::string& key)
{
    if (j.is_object() && j.contains(key) && j[key].is_string())
        return j[key].get<std::string>();
    return "";
}

long long get_json_int64_field(const json& j, const std::string& key)
{
    if (!j.is_object() || !j.contains(key))
        return 0;
    const auto& value = j[key];
    if (value.is_number_integer())
        return value.get<long long>();
    if (value.is_number_unsigned())
        return static_cast<long long>(value.get<unsigned long long>());
    return 0;
}

// Orca: display_name -> nickname -> full_name -> name -> username.
std::string resolve_display_name(const std::string& display_name, const std::string& nickname, const std::string& full_name,
                                 const std::string& name, const std::string& username)
{
    if (!display_name.empty()) return display_name;
    if (!nickname.empty()) return nickname;
    if (!full_name.empty()) return full_name;
    if (!name.empty()) return name;
    return username;
}

std::string base64url_encode(const unsigned char* data, size_t len)
{
    std::string out;
    out.resize(boost::beast::detail::base64::encoded_size(len));
    out.resize(boost::beast::detail::base64::encode(&out[0], data, len));
    std::replace(out.begin(), out.end(), '+', '-');
    std::replace(out.begin(), out.end(), '/', '_');
    out.erase(std::remove(out.begin(), out.end(), '='), out.end());
    return out;
}

bool base64url_decode(const std::string& input, std::string& out)
{
    std::string normalized = input;
    while (normalized.size() % 4 != 0)
        normalized.push_back('=');
    std::replace(normalized.begin(), normalized.end(), '-', '+');
    std::replace(normalized.begin(), normalized.end(), '_', '/');
    out.resize(boost::beast::detail::base64::decoded_size(normalized.size()));
    auto res = boost::beast::detail::base64::decode(&out[0], normalized.data(), normalized.size());
    out.resize(res.first);
    return res.second == normalized.size() || res.first > 0;
}

std::vector<unsigned char> random_bytes(size_t len)
{
    std::vector<unsigned char> bytes(len);
    if (RAND_bytes(bytes.data(), static_cast<int>(len)) != 1) {
        std::random_device rd;
        for (auto& b : bytes)
            b = static_cast<unsigned char>(rd() & 0xFF);
    }
    return bytes;
}

std::string generate_code_verifier()
{
    const auto bytes = random_bytes(32);
    return base64url_encode(bytes.data(), bytes.size());
}

std::string generate_state_token()
{
    const auto bytes = random_bytes(16);
    std::ostringstream ss;
    for (auto b : bytes)
        ss << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(b);
    return ss.str();
}

std::string sha256_base64url(const std::string& input)
{
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(input.data()), input.size(), hash);
    return base64url_encode(hash, sizeof(hash));
}

// libslic3r/Platform.cpp of OrcaSlicer v2.5.3 (Bambu Studio's Platform.cpp lacks these).
std::string platform_os_type()
{
#if defined(_WIN32)
    return "win";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__) || defined(__LINUX__)
    return "linux";
#else
    return "unknown";
#endif
}

std::string platform_architecture()
{
#if defined(__aarch64__) || defined(__arm64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(__x86_64) || defined(__amd64__) || defined(__amd64) || defined(_M_X64) || defined(_M_AMD64)
    return "x86_64";
#elif defined(__i386__) || defined(__i386) || defined(i386) || defined(_M_IX86)
    return "i386";
#else
    return "unknown";
#endif
}

std::string url_get_param(const std::string& target, const std::string& key)
{
    const auto q = target.find('?');
    if (q == std::string::npos)
        return {};
    std::string query = target.substr(q + 1);
    const auto hash = query.find('#');
    if (hash != std::string::npos)
        query.resize(hash);
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos)
            amp = query.size();
        const std::string pair = query.substr(pos, amp - pos);
        const auto eq = pair.find('=');
        const std::string k = eq == std::string::npos ? pair : pair.substr(0, eq);
        if (k == key) {
            std::string v = eq == std::string::npos ? std::string() : pair.substr(eq + 1);
            std::replace(v.begin(), v.end(), '+', ' ');
            return Http::url_decode(v);
        }
        pos = amp + 1;
    }
    return {};
}

// ---- Stored sign-in: Windows Credential Manager, wxSecretStore elsewhere --------------------

bool secret_save(const std::string& secret)
{
#ifdef _WIN32
    if (secret.size() > static_cast<size_t>(CRED_MAX_CREDENTIAL_BLOB_SIZE)) {
        BOOST_LOG_TRIVIAL(warning) << "OrcaCloud: stored sign-in too large for Credential Manager";
        return false;
    }
    CREDENTIALW cred{};
    cred.Type               = CRED_TYPE_GENERIC;
    cred.TargetName         = const_cast<LPWSTR>(ORCA_CRED_TARGET_W);
    cred.CredentialBlobSize = static_cast<DWORD>(secret.size());
    cred.CredentialBlob     = reinterpret_cast<LPBYTE>(const_cast<char*>(secret.data()));
    cred.Persist            = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName           = const_cast<LPWSTR>(L"orca_refresh_token");
    if (!::CredWriteW(&cred, 0)) {
        BOOST_LOG_TRIVIAL(warning) << "OrcaCloud: CredWriteW failed, error " << ::GetLastError();
        return false;
    }
    return true;
#elif wxUSE_SECRETSTORE
    wxSecretStore store = wxSecretStore::GetDefault();
    if (!store.IsOk())
        return false;
    return store.Save(SECRET_SERVICE, SECRET_USER, wxSecretValue(secret.size(), secret.data()));
#else
    (void) secret;
    BOOST_LOG_TRIVIAL(info) << "OrcaCloud: no secret store in this build; sign-in lasts until exit";
    return false;
#endif
}

bool secret_load(std::string& out)
{
    out.clear();
#ifdef _WIN32
    PCREDENTIALW cred = nullptr;
    if (!::CredReadW(ORCA_CRED_TARGET_W, CRED_TYPE_GENERIC, 0, &cred) || cred == nullptr)
        return false;
    if (cred->CredentialBlob != nullptr && cred->CredentialBlobSize > 0)
        out.assign(reinterpret_cast<const char*>(cred->CredentialBlob), cred->CredentialBlobSize);
    ::CredFree(cred);
    return !out.empty();
#elif wxUSE_SECRETSTORE
    wxSecretStore store = wxSecretStore::GetDefault();
    if (!store.IsOk())
        return false;
    wxString      user;
    wxSecretValue value;
    if (!store.Load(SECRET_SERVICE, user, value) || !value.IsOk())
        return false;
    out.assign(static_cast<const char*>(value.GetData()), value.GetSize());
    return !out.empty();
#else
    return false;
#endif
}

void secret_delete()
{
#ifdef _WIN32
    ::CredDeleteW(ORCA_CRED_TARGET_W, CRED_TYPE_GENERIC, 0);
#elif wxUSE_SECRETSTORE
    wxSecretStore store = wxSecretStore::GetDefault();
    if (store.IsOk())
        store.Delete(SECRET_SERVICE);
#endif
}

// Expiry from the JWT "exp" claim, used when the token response has no expires_at.
bool decode_jwt_expiry(const std::string& token, std::chrono::system_clock::time_point& out)
{
    const auto first = token.find('.');
    const auto second = first == std::string::npos ? std::string::npos : token.find('.', first + 1);
    if (second == std::string::npos)
        return false;
    std::string payload;
    if (!base64url_decode(token.substr(first + 1, second - first - 1), payload))
        return false;
    const json j = json::parse(payload, nullptr, false);
    if (j.is_discarded() || !j.contains("exp") || !j["exp"].is_number())
        return false;
    out = std::chrono::system_clock::time_point(std::chrono::seconds(j["exp"].get<long long>()));
    return true;
}

// ---- One-shot loopback listener for the OAuth redirect -------------------------------------

struct CallbackResult
{
    std::string code;
    std::string state;
    std::string error;
};

const char* const CALLBACK_PAGE_OK =
    "<!doctype html><html><head><meta charset=\"utf-8\"><title>BambuOrca-Studio</title></head>"
    "<body style=\"font-family:sans-serif;font-size:22px;text-align:center;margin-top:80px\">"
    "<h2>Signed in to Orca Cloud</h2><p>You can close this tab and go back to BambuOrca-Studio.</p></body></html>";
const char* const CALLBACK_PAGE_FAIL =
    "<!doctype html><html><head><meta charset=\"utf-8\"><title>BambuOrca-Studio</title></head>"
    "<body style=\"font-family:sans-serif;font-size:22px;text-align:center;margin-top:80px\">"
    "<h2>Orca Cloud sign-in did not finish</h2><p>Close this tab and try again in BambuOrca-Studio.</p></body></html>";

void write_http_response(boost::asio::ip::tcp::socket& socket, int status, const std::string& body)
{
    const char* reason = status == 200 ? "OK" : "Not Found";
    std::ostringstream os;
    os << "HTTP/1.1 " << status << ' ' << reason << "\r\n"
       << "Content-Type: text/html; charset=utf-8\r\n"
       << "Cache-Control: no-store\r\n"
       << "Connection: close\r\n"
       << "Content-Length: " << body.size() << "\r\n\r\n"
       << body;
    boost::system::error_code ec;
    boost::asio::write(socket, boost::asio::buffer(os.str()), ec);
    socket.shutdown(boost::asio::ip::tcp::socket::shutdown_both, ec);
    socket.close(ec);
}

class LoopbackListener
{
public:
    LoopbackListener() : m_acceptor(m_io) {}

    // Binds 127.0.0.1 on 41172, 41173 or 41174. Returns the port, or 0.
    int open()
    {
        using boost::asio::ip::tcp;
        for (int port = LOOPBACK_PORT; port < LOOPBACK_PORT + 3; ++port) {
            boost::system::error_code ec;
            tcp::endpoint endpoint(boost::asio::ip::address_v4::loopback(), static_cast<unsigned short>(port));
            m_acceptor.open(endpoint.protocol(), ec);
            if (ec) continue;
#ifndef _WIN32
            // POSIX: lets a second sign-in rebind while the last one's socket sits in TIME_WAIT.
            // Not on Windows, where SO_REUSEADDR would let another process share the port.
            m_acceptor.set_option(tcp::acceptor::reuse_address(true), ec);
#endif
            m_acceptor.bind(endpoint, ec);
            if (!ec) m_acceptor.listen(4, ec);
            if (!ec)
                return port;
            m_acceptor.close(ec);
        }
        return 0;
    }

    // Waits for GET /callback. Other requests (favicon etc.) get a 404 and waiting goes on.
    bool wait(const std::atomic_bool* cancel, std::chrono::steady_clock::time_point deadline, CallbackResult& out)
    {
        using boost::asio::ip::tcp;
        while (std::chrono::steady_clock::now() < deadline) {
            if (cancel != nullptr && cancel->load())
                return false;
            // select() with a 150 ms timeout keeps Cancel / timeout responsive and works the
            // same on Winsock and POSIX (no non-blocking acceptor needed).
            {
                fd_set  read_set;
                timeval tv{};
                tv.tv_sec  = 0;
                tv.tv_usec = 150000;
                FD_ZERO(&read_set);
#ifdef _WIN32
                const SOCKET fd = m_acceptor.native_handle();
                FD_SET(fd, &read_set);
                // Winsock ignores nfds; passing 0 is the portable Windows form.
                const int pr = ::select(0, &read_set, nullptr, nullptr, &tv);
#else
                const int fd = m_acceptor.native_handle();
                FD_SET(fd, &read_set);
                const int pr = ::select(fd + 1, &read_set, nullptr, nullptr, &tv);
#endif
                if (pr == 0)
                    continue; // nothing yet
                if (pr < 0) {
#ifndef _WIN32
                    if (errno == EINTR)
                        continue;
#endif
                    return false;
                }
            }
            tcp::socket socket(m_io);
            boost::system::error_code ec;
            m_acceptor.accept(socket, ec);
            if (ec)
                continue;
            std::string request;
            if (!read_request(socket, request))
                continue;
            // "GET /callback?code=...&orca_state=... HTTP/1.1"
            const auto line_end = request.find("\r\n");
            const std::string line = request.substr(0, line_end);
            const auto sp1 = line.find(' ');
            const auto sp2 = sp1 == std::string::npos ? std::string::npos : line.find(' ', sp1 + 1);
            if (sp2 == std::string::npos) {
                write_http_response(socket, 404, "");
                continue;
            }
            const std::string target = line.substr(sp1 + 1, sp2 - sp1 - 1);
            const std::string path   = target.substr(0, target.find('?'));
            if (path != LOOPBACK_PATH) {
                write_http_response(socket, 404, "");
                continue;
            }
            out.code  = url_get_param(target, "code");
            out.state = url_get_param(target, "orca_state");
            if (out.state.empty())
                out.state = url_get_param(target, "state");
            out.error = url_get_param(target, "error_description");
            if (out.error.empty())
                out.error = url_get_param(target, "error");
            write_http_response(socket, 200, out.code.empty() ? CALLBACK_PAGE_FAIL : CALLBACK_PAGE_OK);
            if (out.code.empty() && out.error.empty())
                out.error = "The browser came back without a sign-in code.";
            return true;
        }
        return false;
    }

    ~LoopbackListener()
    {
        boost::system::error_code ec;
        m_acceptor.close(ec);
    }

private:
    static bool read_request(boost::asio::ip::tcp::socket& socket, std::string& request)
    {
        // Small, bounded read: the browser sends a short GET.
        char buf[2048];
        const auto started = std::chrono::steady_clock::now();
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < 16384) {
            if (std::chrono::steady_clock::now() - started > std::chrono::seconds(5))
                return false;
            boost::system::error_code ec;
            const size_t n = socket.read_some(boost::asio::buffer(buf), ec);
            if (ec)
                return !request.empty();
            request.append(buf, n);
        }
        return true;
    }

    boost::asio::io_context        m_io;
    boost::asio::ip::tcp::acceptor m_acceptor;
};

const char* provider_id(OrcaLoginProvider provider)
{
    switch (provider) {
    case OrcaLoginProvider::GitHub: return "github";
    case OrcaLoginProvider::Apple: return "apple";
    case OrcaLoginProvider::Google:
    default: return "google";
    }
}

std::string percent_encode(const std::string& s)
{
    static const char* const hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

} // namespace

// =============================================================================================
// Session
// =============================================================================================

std::shared_ptr<OrcaCloudServiceAgent> OrcaCloudServiceAgent::instance()
{
    static std::shared_ptr<OrcaCloudServiceAgent> agent = std::make_shared<OrcaCloudServiceAgent>();
    return agent;
}

OrcaCloudServiceAgent::OrcaCloudServiceAgent()
    : m_api_base_url(ORCA_DEFAULT_API_URL)
    , m_auth_base_url(ORCA_DEFAULT_AUTH_URL)
    , m_cloud_base_url(ORCA_DEFAULT_CLOUD_URL)
    , m_pub_key(ORCA_DEFAULT_PUB_KEY)
{
    // Developer override only, same idea as Orca's orca_*_url app settings.
    if (const char* v = std::getenv("BAMBUORCA_ORCA_API_URL")) if (*v) m_api_base_url = v;
    if (const char* v = std::getenv("BAMBUORCA_ORCA_AUTH_URL")) if (*v) m_auth_base_url = v;
    if (const char* v = std::getenv("BAMBUORCA_ORCA_CLOUD_URL")) if (*v) m_cloud_base_url = v;
}

OrcaCloudServiceAgent::~OrcaCloudServiceAgent() = default;

bool OrcaCloudServiceAgent::load_stored_session()
{
    std::string secret;
    if (!secret_load(secret))
        return false;
    const json j = json::parse(secret, nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        BOOST_LOG_TRIVIAL(warning) << "OrcaCloud: stored sign-in unreadable; removing it";
        secret_delete();
        return false;
    }
    Session s;
    s.refresh_token = get_json_string_field(j, "refresh_token");
    s.user_id       = get_json_string_field(j, "user_id");
    s.user_name     = get_json_string_field(j, "username");
    s.user_nickname = get_json_string_field(j, "nickname");
    if (s.refresh_token.empty() || s.user_id.empty())
        return false;
    std::lock_guard<std::mutex> lock(m_session_mutex);
    m_session = std::move(s); // no access token yet: the first request refreshes it
    BOOST_LOG_TRIVIAL(info) << "OrcaCloud: stored sign-in found for user " << m_session.user_id;
    return true;
}

void OrcaCloudServiceAgent::persist_session()
{
    json j;
    {
        std::lock_guard<std::mutex> lock(m_session_mutex);
        if (m_session.refresh_token.empty())
            return;
        j["refresh_token"] = m_session.refresh_token;
        j["user_id"]       = m_session.user_id;
        j["username"]      = m_session.user_name.substr(0, 200);
        j["nickname"]      = m_session.user_nickname.substr(0, 200);
    }
    secret_save(j.dump());
}

void OrcaCloudServiceAgent::clear_session()
{
    {
        std::lock_guard<std::mutex> lock(m_session_mutex);
        m_session = Session{};
    }
    secret_delete();
}

bool OrcaCloudServiceAgent::is_user_login()
{
    std::lock_guard<std::mutex> lock(m_session_mutex);
    return !m_session.user_id.empty() && !m_session.refresh_token.empty();
}

std::string OrcaCloudServiceAgent::get_user_id()
{
    std::lock_guard<std::mutex> lock(m_session_mutex);
    return m_session.user_id;
}

std::string OrcaCloudServiceAgent::get_user_name()
{
    std::lock_guard<std::mutex> lock(m_session_mutex);
    return m_session.user_name;
}

std::string OrcaCloudServiceAgent::get_user_nickname()
{
    std::lock_guard<std::mutex> lock(m_session_mutex);
    return m_session.user_nickname;
}

// GoTrue token response: {access_token, refresh_token, expires_in, expires_at, user{id, user_metadata}}.
bool OrcaCloudServiceAgent::apply_token_response(const std::string& body)
{
    const json j = json::parse(body, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return false;
    Session s;
    s.access_token  = get_json_string_field(j, "access_token");
    s.refresh_token = get_json_string_field(j, "refresh_token");
    if (s.access_token.empty() || s.refresh_token.empty())
        return false;
    if (j.contains("user") && j["user"].is_object()) {
        const auto& user = j["user"];
        s.user_id = get_json_string_field(user, "id");
        if (user.contains("user_metadata") && user["user_metadata"].is_object()) {
            const auto& meta = user["user_metadata"];
            s.user_name      = get_json_string_field(meta, "username");
            s.user_nickname  = resolve_display_name(get_json_string_field(meta, "display_name"), get_json_string_field(meta, "nickname"),
                                                    get_json_string_field(meta, "full_name"), get_json_string_field(meta, "name"),
                                                    s.user_name);
        }
        if (s.user_nickname.empty())
            s.user_nickname = get_json_string_field(user, "email");
    }
    if (s.user_id.empty())
        return false;
    if (const long long at = get_json_int64_field(j, "expires_at"); at > 0)
        s.expires_at = std::chrono::system_clock::time_point(std::chrono::seconds(at));
    else if (const long long in = get_json_int64_field(j, "expires_in"); in > 0)
        s.expires_at = std::chrono::system_clock::now() + std::chrono::seconds(in);
    else
        decode_jwt_expiry(s.access_token, s.expires_at);
    {
        std::lock_guard<std::mutex> lock(m_session_mutex);
        // Keep names from the stored sign-in if this response did not carry metadata.
        if (s.user_name.empty() && s.user_id == m_session.user_id) s.user_name = m_session.user_name;
        if (s.user_nickname.empty() && s.user_id == m_session.user_id) s.user_nickname = m_session.user_nickname;
        m_session = std::move(s);
    }
    persist_session();
    return true;
}

bool OrcaCloudServiceAgent::sign_in_with_browser(OrcaLoginProvider provider,
                                                 const std::function<void(const std::string&)>& open_url,
                                                 const std::atomic_bool* cancel,
                                                 std::chrono::seconds timeout,
                                                 std::string& error)
{
    error.clear();
    LoopbackListener listener;
    const int port = listener.open();
    if (port == 0) {
        error = "Ports 41172-41174 on this PC are busy, so the browser cannot return the sign-in. Close OrcaSlicer and try again.";
        return false;
    }

    const std::string verifier  = generate_code_verifier();
    const std::string challenge = sha256_base64url(verifier);
    const std::string state     = generate_state_token();
    // Same redirect shape as cloud.orcaslicer.com/orcaslicer-login builds for OrcaSlicer.
    const std::string redirect  = "http://localhost:" + std::to_string(port) + LOOPBACK_PATH + "?orca_state=" + state;
    const std::string url = m_auth_base_url + AUTHORIZE_PATH + "?provider=" + provider_id(provider) +
                            "&code_challenge=" + percent_encode(challenge) + "&code_challenge_method=S256" +
                            "&redirect_to=" + percent_encode(redirect);

    BOOST_LOG_TRIVIAL(info) << "OrcaCloud: browser sign-in with " << provider_id(provider) << " on port " << port;
    open_url(url);

    CallbackResult cb;
    if (!listener.wait(cancel, std::chrono::steady_clock::now() + timeout, cb)) {
        error = (cancel != nullptr && cancel->load()) ? "Sign-in cancelled." : "Timed out waiting for the browser sign-in.";
        return false;
    }
    if (cb.code.empty()) {
        error = cb.error.empty() ? "Sign-in failed." : cb.error;
        return false;
    }
    if (cb.state != state) {
        BOOST_LOG_TRIVIAL(warning) << "[auth] event=code_exchange result=failure reason=state_mismatch";
        error = "Sign-in reply did not match this request. Please try again.";
        return false;
    }

    json body;
    body["auth_code"]     = cb.code;
    body["code_verifier"] = verifier;
    std::string response;
    unsigned    http_code = 0;
    const bool  ok = http_post_auth(m_auth_base_url + TOKEN_PATH + "?grant_type=pkce", body.dump(), {}, &response, &http_code);
    if (!ok || http_code >= 400 || !apply_token_response(response)) {
        BOOST_LOG_TRIVIAL(error) << "[auth] event=code_exchange result=failure http_code=" << http_code;
        error = "Orca Cloud did not accept the sign-in (HTTP " + std::to_string(http_code) + ").";
        return false;
    }
    BOOST_LOG_TRIVIAL(info) << "[auth] event=code_exchange result=success user=" << get_user_id();
    return true;
}

void OrcaCloudServiceAgent::sign_out()
{
    std::string token, refresh;
    {
        std::lock_guard<std::mutex> lock(m_session_mutex);
        token   = m_session.access_token;
        refresh = m_session.refresh_token;
    }
    if (!token.empty()) {
        json req = json::object();
        if (!refresh.empty())
            req["refresh_token"] = refresh;
        std::string  response;
        unsigned int http_code = 0;
        if (!http_post_auth(m_auth_base_url + LOGOUT_PATH + "?scope=local", req.dump(), token, &response, &http_code) || http_code >= 400)
            BOOST_LOG_TRIVIAL(warning) << "OrcaCloud: logout request failed, http_code=" << http_code;
    }
    clear_session();
}

OrcaCloudServiceAgent::RefreshOutcome OrcaCloudServiceAgent::refresh_with_token(const std::string& refresh_token, const std::string& reason)
{
    const std::string body = json{{"refresh_token", refresh_token}}.dump();
    std::string  response;
    unsigned int http_code = 0;
    http_post_auth(m_auth_base_url + TOKEN_PATH + "?grant_type=refresh_token", body, {}, &response, &http_code);
    if (http_code >= 200 && http_code < 300 && apply_token_response(response)) {
        BOOST_LOG_TRIVIAL(info) << "[auth] event=refresh_ok reason=" << reason;
        return RefreshOutcome::Success;
    }
    BOOST_LOG_TRIVIAL(warning) << "[auth] event=refresh_rejected http_code=" << http_code << " reason=" << reason;
    // Orca: 400/401/403 from the token endpoint means the refresh token is dead; anything
    // else (no connection, 5xx, 429) is transient and keeps the session.
    if (http_code == 400 || http_code == 401 || http_code == 403)
        return RefreshOutcome::AuthRejected;
    return RefreshOutcome::Transient;
}

bool OrcaCloudServiceAgent::ensure_token_fresh(const std::string& reason)
{
    std::lock_guard<std::mutex> refresh_lock(m_refresh_mutex);
    std::string refresh;
    {
        std::lock_guard<std::mutex> lock(m_session_mutex);
        if (m_session.refresh_token.empty())
            return false;
        const bool expiring = m_session.access_token.empty() ||
                              m_session.expires_at - TOKEN_REFRESH_SKEW <= std::chrono::system_clock::now();
        if (!expiring)
            return true;
        refresh = m_session.refresh_token;
    }
    const RefreshOutcome outcome = refresh_with_token(refresh, reason);
    if (outcome == RefreshOutcome::AuthRejected) {
        BOOST_LOG_TRIVIAL(warning) << "OrcaCloud: sign-in expired; signing out";
        clear_session();
    }
    return outcome == RefreshOutcome::Success;
}

// =============================================================================================
// HTTP
// =============================================================================================

bool OrcaCloudServiceAgent::http_post_auth(const std::string& url, const std::string& body, const std::string& bearer,
                                           std::string* response_body, unsigned int* http_code)
{
    bool         success = false;
    unsigned int status  = 0;
    std::string  resp;
    try {
        Http http = Http::post(url);
        http.header("apikey", m_pub_key)
            .header("Content-Type", "application/json")
            .header("Accept", "application/json")
            .header("User-Agent", std::string("BambuOrca-Studio/") + BAMBUORCA_FORK_VERSION);
        if (!bearer.empty())
            http.header("Authorization", "Bearer " + bearer);
        http.set_post_body(body)
            .timeout_connect(15)
            .timeout_max(30)
            .on_complete([&](std::string b, unsigned s) { success = true; status = s; resp = std::move(b); })
            .on_error([&](std::string b, std::string err, unsigned s) {
                success = false;
                status  = s; // 0 = no response
                resp    = std::move(b);
                BOOST_LOG_TRIVIAL(error) << "OrcaCloud: auth request error - " << err;
            })
            .perform_sync();
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << "OrcaCloud: auth request exception - " << e.what();
    }
    if (response_body) *response_body = resp;
    if (http_code) *http_code = status;
    return success;
}

int OrcaCloudServiceAgent::http_request(const std::string& method, const std::string& path, const std::string& body,
                                        std::string* response_body, unsigned int* http_code)
{
    const std::string url = m_api_base_url + path;
    BOOST_LOG_TRIVIAL(trace) << "OrcaCloud: " << method << ' ' << url;
    if (!ensure_token_fresh(method + "_" + path))
        BOOST_LOG_TRIVIAL(warning) << "OrcaCloud: ensure_token_fresh returned false";

    auto perform = [&](bool& ok, unsigned int& status, std::string& resp) {
        ok     = false;
        status = 0;
        resp.clear();
        try {
            Http http = method == "POST" ? Http::post(url) : method == "DELETE" ? Http::del(url) : Http::get(url);
            std::string token;
            {
                std::lock_guard<std::mutex> lock(m_session_mutex);
                token = m_session.access_token;
            }
            http.header("apikey", m_pub_key)
                .header("Accept", "application/json")
                .header("User-Agent", std::string("BambuOrca-Studio/") + BAMBUORCA_FORK_VERSION);
            if (!token.empty())
                http.header("Authorization", "Bearer " + token);
            if (method == "POST") {
                http.header("Content-Type", "application/json");
                http.set_post_body(body);
            }
            http.timeout_connect(15)
                .timeout_max(30)
                .on_complete([&](std::string b, unsigned s) { ok = true; status = s; resp = std::move(b); })
                .on_error([&](std::string b, std::string err, unsigned s) {
                    ok     = false;
                    status = s;
                    resp   = std::move(b);
                    BOOST_LOG_TRIVIAL(error) << "OrcaCloud: HTTP error - " << err;
                })
                .perform_sync();
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(error) << "OrcaCloud: http exception - " << e.what();
        }
    };

    bool         ok     = false;
    unsigned int status = 0;
    std::string  resp;
    perform(ok, status, resp);
    if (status == 401) {
        // Token rejected: force one refresh and retry once.
        {
            std::lock_guard<std::mutex> lock(m_session_mutex);
            m_session.access_token.clear();
        }
        if (ensure_token_fresh("retry_after_401_" + path))
            perform(ok, status, resp);
    }
    if (response_body) *response_body = resp;
    if (http_code) *http_code = status;
    // Mirrors Orca: 0 when the request completed (inspect http_code), non-zero on transport error.
    return (ok || status >= 400) ? 0 : -1;
}

// =============================================================================================
// Plugin API - copied from OrcaSlicer v2.5.3 OrcaCloudServiceAgent.cpp
// =============================================================================================

// Parse the cloud manifest "type" field (single string or array of strings) into a list of raw
// display labels, kept verbatim and NOT mapped to PluginCapabilityType: they are a purely cosmetic
// "compatibility" taxonomy (e.g. "printer-agent") shown like tags, and may not reflect the plugin's
// real capabilities (which are known only once the plugin is loaded). Prefers "type_label", then
// "type"; skips empty labels and de-duplicates.
static std::vector<std::string> parse_cloud_display_types(const nlohmann::json& item)
{
    std::vector<std::string> labels;
    auto add = [&labels](std::string label) {
        if (!label.empty() && std::find(labels.begin(), labels.end(), label) == labels.end())
            labels.push_back(std::move(label));
    };
    for (const char* key : {"type_label", "type"}) {
        if (!item.contains(key))
            continue;
        const auto& field = item[key];
        if (field.is_array()) {
            for (const auto& el : field)
                if (el.is_string())
                    add(el.get<std::string>());
        } else if (field.is_string()) {
            add(field.get<std::string>());
        }
        if (!labels.empty())
            break; // "type_label" wins if present; else fall back to "type"
    }
    return labels;
}

// True when a cloud main_image is a still/animated image the WebView <img> can render
// (PNG/JPEG/GIF/WebP...). Other media (e.g. video) is skipped so no thumbnail is shown.
static bool cloud_media_is_image(const nlohmann::json& main_image)
{
    auto lowered = [](std::string value) {
        std::transform(value.begin(), value.end(), value.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        return value;
    };
    if (lowered(get_json_string_field(main_image, "mime_type")).rfind("image/", 0) == 0)
        return true;
    return lowered(get_json_string_field(main_image, "media_type")) == "image";
}

// creator_display_name degrades to the creator's username and then to their raw user id when the
// cloud cannot resolve a profile, so a bare id is dropped rather than shown: the author then falls
// back to the one the plugin's own manifest declares (see apply_plugin_metadata_fallbacks).
static std::string parse_cloud_author(const nlohmann::json& item)
{
    std::string author = get_json_string_field(item, "creator_display_name");
    if (author.empty() || is_uuid(author))
        author = get_json_string_field(item, "creator_username");
    return is_uuid(author) ? std::string() : author;
}

int OrcaCloudServiceAgent::fetch_subscribed_manifests_into_descriptors(std::vector<PluginDescriptor>& descriptors,
                                                            std::vector<std::string>& not_found,
                                                            std::vector<std::string>& unauthorized)
{
    std::string response_body;
    unsigned int http_code = 0;

    const std::string path = std::string(ORCA_SUBSCRIBED_PLUGINS) + "?include=changelog";
    int result = http_get(path, &response_body, &http_code);

    if (result != 0 || http_code != 200) {
        BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: http_code=" << http_code;
        return result != 0 ? result : http_code;
    }

    try {
        BOOST_LOG_TRIVIAL(info) << response_body;
        auto root = json::parse(response_body);

        if (root.contains("not_found") && root["not_found"].is_array()) {
            for (const auto& item : root["not_found"])
                not_found.push_back(item.get<std::string>());
        }
        if (root.contains("unauthorised") && root["unauthorised"].is_array()) {
            for (const auto& item : root["unauthorised"])
                unauthorized.push_back(item.get<std::string>());
        }

        if (!root.contains("data") || !root["data"].is_array()) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": invalid response format, missing data array";
            return -1;
        }

        for (const auto& item : root["data"]) {
            PluginDescriptor descriptor;
            std::string uuid = get_json_string_field(item, "uuid");
            if (uuid.empty())
                uuid = get_json_string_field(item, "id");

            descriptor.name        = sanitize_plugin_name(get_json_string_field(item, "name"));
            descriptor.plugin_key  = uuid;
            // Cloud API "description" is intentionally not parsed: descriptions come only from the
            // plugin's Python header once installed. Cloud-only rows show a "View on OrcaCloud" link.
            descriptor.author      = parse_cloud_author(item);
            descriptor.version    = get_json_string_field(item, "version");
            descriptor.latest_version = descriptor.version;
            // Cloud "type" is cosmetic (see parse_cloud_display_types); real capability_types are
            // populated only when the plugin is actually loaded. Leave them empty here.
            descriptor.display_types = parse_cloud_display_types(item);
            descriptor.entry_package = get_json_string_field(item, "entry_package");
            descriptor.sharing_token = get_json_string_field(item, "sharing_token");
            // main_image.access_url is pre-signed, so the WebView <img> can load it without the
            // Bearer token (content_url, an API path, would 401). Images only; display-only.
            if (item.contains("main_image") && item["main_image"].is_object() && cloud_media_is_image(item["main_image"]))
                descriptor.thumbnail_url = get_json_string_field(item["main_image"], "access_url");
            if (item.contains("changelog") && item["changelog"].is_array()) {
                for (const auto& changelog_item : item["changelog"]) {
                    if (!changelog_item.is_object())
                        continue;

                    PluginChangelog entry;
                    entry.changelog_id = get_json_string_field(changelog_item, "id");
                    entry.plugin_uuid  = get_json_string_field(changelog_item, "plugin_id");
                    if (entry.plugin_uuid.empty())
                        entry.plugin_uuid = uuid;
                    entry.version      = get_json_string_field(changelog_item, "version");
                    entry.changelog    = get_json_string_field(changelog_item, "changelog");
                    entry.created_time = get_json_int64_field(changelog_item, "created_time");

                    descriptor.changelog.push_back(std::move(entry));
                }
                sort_plugin_changelog(descriptor.changelog);
            }

            descriptor.cloud = std::make_optional<CloudPluginState>({
                uuid,
                false,
                false,
                false,
                false
            });

            descriptors.push_back(std::move(descriptor));
        }

        BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": loaded " << descriptors.size() << " manifests";
    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": JSON parse error: " << e.what();
        return -1;
    }

    return 0;
}

int OrcaCloudServiceAgent::fetch_mine_manifests_into_descriptors(std::vector<PluginDescriptor>& descriptors)
{
    constexpr int PAGE_LIMIT = 100;
    constexpr int MAX_PAGES  = 1000; // safety backstop against a server that never stops paginating

    int current_offset = 0;
    int page_count     = 0;

    while (true) {
        if (++page_count > MAX_PAGES) {
            BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << ": reached max page count (" << MAX_PAGES
                                       << "), stopping pagination";
            break;
        }

        const std::string path = std::string(ORCA_PLUGINS_MINE) + "?limit=" + std::to_string(PAGE_LIMIT) +
                                 "&offset=" + std::to_string(current_offset) + "&include=changelog";

        std::string response_body;
        unsigned int http_code = 0;

        int result = http_get(path, &response_body, &http_code);

        if (result != 0 || http_code != 200) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: http_code=" << http_code;
            return result != 0 ? result : http_code;
        }

        try {
            auto root = json::parse(response_body);

            if (!root.contains("data") || !root["data"].is_array()) {
                BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": invalid response format, missing data array";
                return -1;
            }

            const auto& data = root["data"];
            for (const auto& item : data) {
                PluginDescriptor descriptor;
                std::string uuid = get_json_string_field(item, "uuid");
                if (uuid.empty())
                    uuid = get_json_string_field(item, "id");

                descriptor.name        = sanitize_plugin_name(get_json_string_field(item, "name"));
                descriptor.plugin_key  = uuid;
                // Cloud API "description" is intentionally not parsed: descriptions come only from the
                // plugin's Python header once installed. Cloud-only rows show a "View on OrcaCloud" link.
                descriptor.author      = parse_cloud_author(item);
                descriptor.version    = get_json_string_field(item, "version");
                descriptor.latest_version = descriptor.version;
                // Cloud "type" is cosmetic (see parse_cloud_display_types); real capability_types are
                // populated only when the plugin is actually loaded. Leave them empty here.
                descriptor.display_types = parse_cloud_display_types(item);
                descriptor.entry_package = get_json_string_field(item, "entry_package");
                descriptor.sharing_token = get_json_string_field(item, "sharing_token");
                // main_image.access_url is pre-signed, so the WebView <img> can load it without the
                // Bearer token (content_url, an API path, would 401). Images only; display-only.
                if (item.contains("main_image") && item["main_image"].is_object() && cloud_media_is_image(item["main_image"]))
                    descriptor.thumbnail_url = get_json_string_field(item["main_image"], "access_url");
                if (item.contains("changelog") && item["changelog"].is_array()) {
                    for (const auto& changelog_item : item["changelog"]) {
                        if (!changelog_item.is_object())
                            continue;

                        PluginChangelog entry;
                        entry.changelog_id = get_json_string_field(changelog_item, "id");
                        entry.plugin_uuid  = get_json_string_field(changelog_item, "plugin_id");
                        if (entry.plugin_uuid.empty())
                            entry.plugin_uuid = uuid;
                        entry.version      = get_json_string_field(changelog_item, "version");
                        entry.changelog    = get_json_string_field(changelog_item, "changelog");
                        entry.created_time = get_json_int64_field(changelog_item, "created_time");

                        descriptor.changelog.push_back(std::move(entry));
                    }
                    sort_plugin_changelog(descriptor.changelog);
                }

                descriptor.cloud = std::make_optional<CloudPluginState>({
                    uuid,
                    false,
                    false,
                    false,
                    true
                });

                descriptors.push_back(std::move(descriptor));
            }

            // A short (or empty) page means there is nothing left to page through. This is the
            // primary guard against a server that keeps echoing a non-null next_offset forever.
            if (data.size() < static_cast<size_t>(PAGE_LIMIT))
                break;

            // Honor an explicit end-of-pagination signal from the server.
            if (!root.contains("next_offset") || root["next_offset"].is_null())
                break;

            // Require the offset to strictly advance; otherwise a stuck/regressing offset
            // would loop forever.
            const int next_offset = root["next_offset"].get<int>();
            if (next_offset <= current_offset) {
                BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << ": next_offset (" << next_offset
                                           << ") did not advance past " << current_offset << ", stopping pagination";
                break;
            }
            current_offset = next_offset;
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": JSON parse error: " << e.what();
            return -1;
        }
    }

    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": loaded " << descriptors.size() << " manifests";
    return 0;
}

int OrcaCloudServiceAgent::get_plugin_download_url(const std::string& uuid,
                                                   const std::string& requested_version,
                                                   std::vector<PluginDownloadData>& data,
                                                   std::vector<PluginDownloadNotFound>& not_found,
                                                   std::vector<std::string>& unauthorized)
{
    data.clear();
    not_found.clear();
    unauthorized.clear();

    if (uuid.empty())
        return -1;

    std::string response_body;
    unsigned int http_code = 0;

    auto api_os_type = []() {
        std::string os = platform_os_type();
        if (os == "unknown")
            return std::string{};
        if (os == "macos")
            return std::string("macosx");
        return os;
    };

    auto api_architecture = []() {
        const std::string arch = platform_architecture();
        if (arch == "unknown")
            return std::string{};
        return arch;
    };

    const std::string os   = api_os_type();
    const std::string arch = api_architecture();
    std::string path       = ORCA_PLUGIN_DOWNLOAD_URL;
    if (!os.empty())
        path += "?os=" + Http::url_encode(os);
    if (!os.empty() && !arch.empty())
        path += "&arch=" + Http::url_encode(arch);

    json request_item;
    request_item["plugin_id"] = uuid;
    if (!requested_version.empty())
        request_item["version"] = requested_version;

    json request_body;
    request_body["data"] = json::array({request_item});

    int result = http_post(path, request_body.dump(), &response_body, &http_code);
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": " << response_body;
    BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": " << "Status: " << http_code;

    if (result != 0 || http_code != 200) {
        if (http_code == 404)
            BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << " 404, plugin package for " << os << "-" << arch << " not available.";
        else
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: url=" << path << ", http_code=" << http_code;
        return result != 0 ? result : http_code;
    }

    try {
        auto root = json::parse(response_body);

        if (!root.contains("data") || !root["data"].is_array()) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": invalid response format, missing data array";
            return -1;
        }

        for (const auto& item : root["data"]) {
            if (!item.is_object())
                continue;

            PluginDownloadData row;
            row.plugin_id     = get_json_string_field(item, "plugin_id");
            row.download_link = get_json_string_field(item, "download_link");
            row.requested_os  = get_json_string_field(item, "requested_os");
            row.returned_os   = get_json_string_field(item, "returned_os");

            if (!row.requested_os.empty() || !row.returned_os.empty())
                BOOST_LOG_TRIVIAL(info) << __FUNCTION__ << ": artifact fallback requested_os=" << row.requested_os
                                        << ", returned_os=" << row.returned_os;

            data.push_back(std::move(row));
        }

        if (root.contains("not_found") && root["not_found"].is_array()) {
            for (const auto& item : root["not_found"]) {
                if (!item.is_object())
                    continue;

                PluginDownloadNotFound row;
                row.id     = get_json_string_field(item, "id");
                row.reason = get_json_string_field(item, "reason");
                not_found.push_back(std::move(row));
            }
        }

        if (root.contains("unauthorised") && root["unauthorised"].is_array()) {
            for (const auto& item : root["unauthorised"]) {
                if (item.is_string())
                    unauthorized.push_back(item.get<std::string>());
            }
        }

        return 0;

    } catch (const std::exception& e) {
        BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": JSON parse error: " << e.what();
        return -1;
    }

    return -1;
}

std::string OrcaCloudServiceAgent::get_plugin_url(const std::string& sharing_token) const
{ return m_cloud_base_url + "/p/" + Http::url_encode(sharing_token); }

int OrcaCloudServiceAgent::subscribe_plugin(const std::string& plugin_uuid)
{
    if (plugin_uuid.empty())
        return -1;

    const std::string request_body = json{{"plugin_id", plugin_uuid}}.dump();
    std::string response_body;
    unsigned int http_code = 0;

    const int result = http_post(ORCA_SUBSCRIBED_PLUGINS, request_body, &response_body, &http_code);
    // Treat an existing subscription as success: the requested cloud state already exists.
    if (http_code == 409)
        return 0;
    if (result != 0 || (http_code != 200 && http_code != 201)) {
        BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: http_code=" << http_code << ", response=" << response_body;
        return http_code != 0 ? static_cast<int>(http_code) : result;
    }

    return 0;
}

int OrcaCloudServiceAgent::unsubscribe_plugins(const std::vector<std::string>& plugin_uuids)
{
    if (plugin_uuids.empty())
        return 0;

    std::string response_body;
    unsigned int http_code = 0;

    std::string query;
    for (const std::string& plugin_uuid : plugin_uuids) {
        if (plugin_uuid.empty()) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: empty plugin UUID";
            return -1;
        }

        if (!query.empty())
            query += ",";
        query += Http::url_encode(plugin_uuid);
    }

    const std::string path = std::string(ORCA_UNSUBSCRIBE_PLUGINS) + "?ids=" + query;
    int result             = http_delete(path, &response_body, &http_code);

    if (result != 0 || (http_code != 200 && http_code != 204)) {
        BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: http_code=" << http_code << ", response=" << response_body;
        return http_code != 0 ? static_cast<int>(http_code) : result;
    }

    if (!response_body.empty()) {
        try {
            auto root = json::parse(response_body);
            if (root.contains("not_found") && root["not_found"].is_array() && !root["not_found"].empty()) {
                std::string missing;
                for (const auto& item : root["not_found"]) {
                    if (!item.is_string())
                        continue;
                    if (!missing.empty())
                        missing += ",";
                    missing += item.get<std::string>();
                }
                if (!missing.empty())
                    BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << ": plugin UUIDs not found: " << missing;
            }
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(warning) << __FUNCTION__ << ": response parse error: " << e.what();
        }
    }

    return 0;
}

int OrcaCloudServiceAgent::fetch_plugin_changelogs(const std::vector<std::string>& uuids,
                                                   std::unordered_map<std::string, std::vector<PluginChangelog>>& changelog)
{
    changelog.clear();

    if (uuids.empty())
        return 0;

    int first_error = 0;

    for (const std::string& uuid : uuids) {
        if (uuid.empty()) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: empty plugin UUID";
            if (first_error == 0)
                first_error = -1;
            continue;
        }

        const std::string path = std::string(ORCA_PLUGINS_BASE) + "/" + Http::url_encode(uuid) + "/changelog?limit=100";
        std::string response_body;
        unsigned int http_code = 0;

        const int result = http_get(path, &response_body, &http_code);

        if (result != 0 || http_code != 200) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << " failed: plugin_uuid=" << uuid << ", http_code=" << http_code
                                     << ", response=" << response_body;
            if (first_error == 0)
                first_error = http_code != 0 ? static_cast<int>(http_code) : result;
            continue;
        }

        try {
            auto root = json::parse(response_body);

            if (!root.contains("data") || !root["data"].is_array()) {
                BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": invalid response format, missing data array for plugin_uuid=" << uuid;
                if (first_error == 0)
                    first_error = -1;
                continue;
            }

            auto& plugin_changelog = changelog[uuid];
            plugin_changelog.clear();
            for (const auto& item : root["data"]) {
                if (!item.is_object())
                    continue;

                PluginChangelog entry;
                entry.changelog_id = get_json_string_field(item, "id");
                entry.plugin_uuid  = get_json_string_field(item, "plugin_id");
                if (entry.plugin_uuid.empty())
                    entry.plugin_uuid = uuid;
                entry.version      = get_json_string_field(item, "version");
                entry.changelog    = get_json_string_field(item, "changelog");
                entry.created_time = get_json_int64_field(item, "created_time");

                plugin_changelog.push_back(std::move(entry));
            }
            sort_plugin_changelog(plugin_changelog);
        } catch (const std::exception& e) {
            BOOST_LOG_TRIVIAL(error) << __FUNCTION__ << ": JSON parse error for plugin_uuid=" << uuid << ": " << e.what();
            if (first_error == 0)
                first_error = -1;
            continue;
        }
    }

    return first_error;
}

} // namespace Slic3r
