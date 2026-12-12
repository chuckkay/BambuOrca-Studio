#include "BambuOrcaUpdater.hpp"
#include "BambuOrcaVersion.hpp"

#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "I18N.hpp"
#include "libslic3r/AppConfig.hpp"
#include "slic3r/Utils/Http.hpp"

#include <atomic>
#include <algorithm>
#include <cctype>
#include <exception>
#include <regex>
#include <string>

#include <boost/filesystem.hpp>
#include <boost/filesystem/fstream.hpp>
#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>

#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/progdlg.h>
#include <wx/stdpaths.h>
#include <wx/string.h>
#include <wx/utils.h>

#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#include <shellapi.h>
#endif

namespace Slic3r {
namespace GUI {
namespace BambuOrcaUpdater {

namespace {

const char* const RELEASES_API_URL  = "https://api.github.com/repos/" BAMBUORCA_GITHUB_REPO "/releases/latest";
const char* const RELEASES_PAGE_URL = "https://github.com/" BAMBUORCA_GITHUB_REPO "/releases";
// AppConfig key: release version the user chose to skip on the startup check.
const char* const SKIP_VERSION_KEY  = "bambuorca_skip_version";
const size_t      NOTES_EXCERPT_MAX = 900;

struct ReleaseInfo
{
    std::string version;    // "1.0.1"
    std::string tag;        // "v1.0.1"
    std::string name;       // release title
    std::string notes;      // release body (markdown)
    std::string html_url;   // release page
    std::string setup_url;  // *Setup*.exe asset
    std::string zip_url;    // *portable*.zip asset
};

// Only one check at a time (startup check and a menu click can overlap).
std::atomic<bool> s_check_running{false};

bool parse_version(const std::string& text, int out[3])
{
    static const std::regex version_regex(R"((\d+)\.(\d+)\.(\d+))");
    std::smatch match;
    if (!std::regex_search(text, match, version_regex))
        return false;
    try {
        for (int i = 0; i < 3; ++i)
            out[i] = std::stoi(match[i + 1].str());
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

std::string version_digits(const std::string& text)
{
    int v[3];
    if (!parse_version(text, v))
        return {};
    return std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]);
}

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

bool ends_with(const std::string& s, const std::string& suffix)
{
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string json_string(const nlohmann::json& j, const char* key)
{
    if (j.is_object()) {
        auto it = j.find(key);
        if (it != j.end() && it->is_string())
            return it->get<std::string>();
    }
    return {};
}

bool parse_release(const std::string& body, ReleaseInfo& info)
{
    nlohmann::json j = nlohmann::json::parse(body, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return false;
    // /releases/latest never returns drafts or prereleases, but be explicit.
    if ((j.contains("draft") && j["draft"].is_boolean() && j["draft"].get<bool>()) ||
        (j.contains("prerelease") && j["prerelease"].is_boolean() && j["prerelease"].get<bool>()))
        return false;

    info.tag      = json_string(j, "tag_name");
    info.version  = version_digits(info.tag);
    info.name     = json_string(j, "name");
    info.notes    = json_string(j, "body");
    info.html_url = json_string(j, "html_url");
    if (info.html_url.empty())
        info.html_url = RELEASES_PAGE_URL;

    auto assets = j.find("assets");
    if (assets != j.end() && assets->is_array()) {
        for (const nlohmann::json& asset : *assets) {
            const std::string name = lower(json_string(asset, "name"));
            const std::string url  = json_string(asset, "browser_download_url");
            if (name.empty() || url.empty())
                continue;
            if (info.setup_url.empty() && ends_with(name, ".exe") && name.find("setup") != std::string::npos)
                info.setup_url = url;
            else if (info.zip_url.empty() && ends_with(name, ".zip") && name.find("portable") != std::string::npos)
                info.zip_url = url;
        }
    }
    return !info.version.empty();
}

std::string notes_excerpt(std::string notes)
{
    notes.erase(std::remove(notes.begin(), notes.end(), '\r'), notes.end());
    while (!notes.empty() && (notes.back() == '\n' || notes.back() == ' '))
        notes.pop_back();
    if (notes.size() > NOTES_EXCERPT_MAX) {
        size_t cut = notes.rfind('\n', NOTES_EXCERPT_MAX);
        if (cut == std::string::npos || cut < NOTES_EXCERPT_MAX / 2)
            cut = NOTES_EXCERPT_MAX;
        // Do not split a UTF-8 sequence.
        while (cut > 0 && (static_cast<unsigned char>(notes[cut]) & 0xC0) == 0x80)
            --cut;
        notes = notes.substr(0, cut) + "\n...";
    }
    return notes;
}

wxWindow* parent_window()
{
    return wxGetApp().mainframe;
}

void show_message(const wxString& message, long style)
{
    wxMessageDialog dlg(parent_window(), message, _L("BambuOrca-Studio Update"), style | wxOK | wxCENTRE);
    dlg.ShowModal();
}

void open_release_page(const ReleaseInfo& info)
{
    const std::string url = !info.html_url.empty() ? info.html_url : std::string(RELEASES_PAGE_URL);
    wxLaunchDefaultBrowser(wxString::FromUTF8(url));
}

#ifdef _WIN32
// Downloads the Setup.exe with a progress dialog, then starts it so it updates
// the folder this BambuOrca-Studio.exe runs from (NSIS /D=), and closes the app
// so the installer can replace the files. Falls back to the release page.
void download_and_install(const ReleaseInfo& info)
{
    namespace fs = boost::filesystem;

    if (info.setup_url.empty()) {
        BOOST_LOG_TRIVIAL(warning) << "BambuOrca update: release " << info.tag << " has no Setup.exe asset, opening the release page";
        open_release_page(info);
        return;
    }

    boost::system::error_code ec;
    const fs::path target = fs::temp_directory_path(ec) / ("BambuOrca-Studio-Setup-" + info.version + ".exe");
    if (ec) {
        BOOST_LOG_TRIVIAL(error) << "BambuOrca update: no temp folder: " << ec.message();
        open_release_page(info);
        return;
    }

    const wxString version = wxString::FromUTF8(info.version);
    wxProgressDialog progress(_L("BambuOrca-Studio Update"),
                              wxString::Format(_L("Downloading BambuOrca-Studio v%s..."), version),
                              100, parent_window(),
                              wxPD_APP_MODAL | wxPD_AUTO_HIDE | wxPD_CAN_ABORT | wxPD_ELAPSED_TIME);

    bool        cancelled    = false;
    bool        failed       = false;
    unsigned    fail_status  = 0;
    std::string fail_error;
    std::string payload;
    int         last_percent = -1;

    Slic3r::Http http = Slic3r::Http::get(info.setup_url);
    http.header("User-Agent", "BambuOrca-Studio")
        .header("Accept", "application/octet-stream")
        .timeout_connect(20)
        .on_progress([&](Slic3r::Http::Progress p, bool& cancel) {
            int percent = p.dltotal > 0 ? int((p.dlnow * 100) / p.dltotal) : 0;
            percent     = (std::min)(percent, 99);
            if (percent != last_percent) {
                last_percent = percent;
                if (!progress.Update(percent, wxString::Format(_L("Downloading BambuOrca-Studio v%s... %d%%"), version, percent)))
                    cancelled = true;
            }
            cancel = cancelled;
        })
        .on_complete([&](std::string body, unsigned) { payload = std::move(body); })
        .on_error([&](std::string, std::string error, unsigned status) {
            failed      = true;
            fail_error  = error;
            fail_status = status;
        })
        .perform_sync();
    progress.Update(100);

    if (cancelled) {
        BOOST_LOG_TRIVIAL(info) << "BambuOrca update: download cancelled by the user";
        return;
    }
    // A Windows executable starts with "MZ"; anything else (an HTML error page) is not the installer.
    if (failed || payload.size() < 1024 || payload[0] != 'M' || payload[1] != 'Z') {
        BOOST_LOG_TRIVIAL(error) << "BambuOrca update: download failed, status " << fail_status << ", error " << fail_error
                                 << ", bytes " << payload.size();
        show_message(_L("The installer could not be downloaded. The release page will open so you can download it there."),
                     wxICON_WARNING);
        open_release_page(info);
        return;
    }

    {
        fs::ofstream file(target, std::ios::out | std::ios::binary | std::ios::trunc);
        if (file)
            file.write(payload.data(), std::streamsize(payload.size()));
    }
    const bool written = fs::is_regular_file(target, ec) && fs::file_size(target, ec) == payload.size();
    if (!written) {
        BOOST_LOG_TRIVIAL(error) << "BambuOrca update: could not write " << target.string();
        show_message(_L("The installer could not be saved. The release page will open so you can download it there."),
                     wxICON_WARNING);
        open_release_page(info);
        return;
    }
    payload.clear();

    // Update the folder this copy runs from (Program Files or a portable folder).
    // NSIS wants /D= last and unquoted, even with spaces.
    const wxString     exe_dir    = wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
    const std::wstring parameters = L"/D=" + exe_dir.ToStdWstring();
    const std::wstring installer  = target.wstring();
    BOOST_LOG_TRIVIAL(info) << "BambuOrca update: starting " << target.string() << " for " << exe_dir.ToUTF8().data();

    HINSTANCE result = ::ShellExecuteW(nullptr, L"open", installer.c_str(), parameters.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        BOOST_LOG_TRIVIAL(error) << "BambuOrca update: ShellExecuteW failed with " << reinterpret_cast<INT_PTR>(result);
        show_message(wxString::Format(_L("The installer did not start. It was saved here:\n%s"), wxString(installer)),
                     wxICON_WARNING);
        return;
    }

    // Close so the installer can replace BambuOrca-Studio.exe and its DLLs.
    // Close(false) still asks to save an unsaved project.
    if (MainFrame* frame = wxGetApp().mainframe)
        frame->Close(false);
}
#endif // _WIN32

void offer_update(const ReleaseInfo& info, bool by_user)
{
    const std::string current = BAMBUORCA_FORK_VERSION;
    wxString message = wxString::Format(_L("A new version of BambuOrca-Studio is available.\n\n"
                                           "You have: v%s\nNew version: v%s"),
                                        wxString::FromUTF8(current), wxString::FromUTF8(info.version));
    const std::string excerpt = notes_excerpt(info.notes);
    if (!excerpt.empty())
        message += "\n\n" + _L("Release notes:") + "\n" + wxString::FromUTF8(excerpt);
#ifdef _WIN32
    message += "\n\n" + _L("Download and install it now? BambuOrca-Studio will close while the installer runs.");
#else
    message += "\n\n" + _L("Open the download page now?");
#endif

    // Yes = install, No = skip this version (startup check only), Cancel / Esc = not now.
    long style = wxYES_NO | wxICON_INFORMATION | wxCENTRE;
    if (!by_user)
        style |= wxCANCEL;
    wxMessageDialog dlg(parent_window(), message, _L("BambuOrca-Studio Update Available"), style);
    if (by_user)
        dlg.SetYesNoLabels(_L("Download and install"), _L("Not now"));
    else
        dlg.SetYesNoCancelLabels(_L("Download and install"), _L("Skip this version"), _L("Not now"));

    const int answer = dlg.ShowModal();
    if (answer == wxID_YES) {
#ifdef _WIN32
        download_and_install(info);
#else
        open_release_page(info);
#endif
    } else if (answer == wxID_NO && !by_user) {
        if (AppConfig* config = wxGetApp().app_config)
            config->set(SKIP_VERSION_KEY, info.version);
    }
}

void handle_release(bool by_user, bool ok, unsigned status, const ReleaseInfo& info)
{
    const wxString current = wxString::FromUTF8(BAMBUORCA_FORK_VERSION);
    if (!ok) {
        if (by_user) {
            if (status == 404)
                show_message(wxString::Format(_L("No BambuOrca-Studio release has been published yet.\n\nYou have BambuOrca-Studio v%s."), current),
                             wxICON_INFORMATION);
            else
                show_message(_L("Could not check for BambuOrca-Studio updates. Check the internet connection and try again."),
                             wxICON_WARNING);
        }
        return;
    }

    if (!is_newer_version(info.version, BAMBUORCA_FORK_VERSION)) {
        BOOST_LOG_TRIVIAL(info) << "BambuOrca update: up to date (local " << BAMBUORCA_FORK_VERSION << ", latest " << info.version << ")";
        if (by_user)
            show_message(wxString::Format(_L("You're up to date (BambuOrca-Studio v%s)."), current), wxICON_INFORMATION);
        return;
    }

    if (!by_user) {
        AppConfig* config = wxGetApp().app_config;
        if (config && config->get(SKIP_VERSION_KEY) == info.version) {
            BOOST_LOG_TRIVIAL(info) << "BambuOrca update: v" << info.version << " was skipped by the user";
            return;
        }
    }
    offer_update(info, by_user);
}

} // namespace

bool is_newer_version(const std::string& remote, const std::string& local)
{
    int r[3], l[3];
    if (!parse_version(remote, r) || !parse_version(local, l))
        return false;
    return std::lexicographical_compare(l, l + 3, r, r + 3);
}

void check_for_update(bool by_user)
{
    if (s_check_running.exchange(true)) {
        BOOST_LOG_TRIVIAL(info) << "BambuOrca update: a check is already running";
        return;
    }
    BOOST_LOG_TRIVIAL(info) << "BambuOrca update: checking " << RELEASES_API_URL << " (local v" << BAMBUORCA_FORK_VERSION << ")";

    Slic3r::Http http = Slic3r::Http::get(RELEASES_API_URL);
    http.header("Accept", "application/vnd.github+json")
        .header("User-Agent", "BambuOrca-Studio")
        .header("X-GitHub-Api-Version", "2022-11-28")
        .timeout_connect(10)
        .timeout_max(30)
        .on_complete([by_user](std::string body, unsigned status) {
            ReleaseInfo info;
            bool        ok = false;
            try {
                ok = parse_release(body, info);
            } catch (const std::exception& e) {
                BOOST_LOG_TRIVIAL(error) << "BambuOrca update: bad release JSON: " << e.what();
                ok = false;
            }
            wxGetApp().CallAfter([by_user, ok, status, info]() {
                s_check_running = false;
                handle_release(by_user, ok, status, info);
            });
        })
        .on_error([by_user](std::string, std::string error, unsigned status) {
            BOOST_LOG_TRIVIAL(warning) << "BambuOrca update: check failed, status " << status << ", error " << error;
            wxGetApp().CallAfter([by_user, status]() {
                s_check_running = false;
                handle_release(by_user, false, status, ReleaseInfo());
            });
        })
        .perform();
}

} // namespace BambuOrcaUpdater
} // namespace GUI
} // namespace Slic3r
