#include "BambuOrcaUpdater.hpp"
#include "BambuOrcaVersion.hpp"

#include "GUI_App.hpp"
#include "MainFrame.hpp"
#include "I18N.hpp"
#include "libslic3r/AppConfig.hpp"
#include "slic3r/Utils/Http.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <exception>
#include <memory>
#include <mutex>
#include <regex>
#include <string>
#include <utility>
#include <vector>

#include <boost/log/trivial.hpp>
#include <nlohmann/json.hpp>

#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/string.h>
#include <wx/utils.h>

namespace Slic3r {
namespace GUI {
namespace BambuOrcaUpdater {

// BEGIN version-compare (extracted and unit-tested by scripts/bambuorca/test_version_compare.sh)
namespace {

// First dotted number in text ("v02.09.02.65" -> 2,9,2,65; "BambuOrca-Studio v1.0.0" -> 1,0,0).
// Missing components count as 0, so 3-part and 4-part versions compare cleanly.
bool parse_version_parts(const std::string& text, std::array<long, 4>& out)
{
    static const std::regex version_regex(R"((\d+(?:\.\d+){1,3}))");
    std::smatch match;
    if (!std::regex_search(text, match, version_regex))
        return false;
    out.fill(0);
    const std::string number = match[1].str();
    size_t            pos    = 0;
    for (size_t i = 0; i < out.size() && pos <= number.size(); ++i) {
        size_t dot = number.find('.', pos);
        if (dot == std::string::npos)
            dot = number.size();
        try {
            out[i] = std::stol(number.substr(pos, dot - pos));
        } catch (const std::exception&) {
            return false;
        }
        pos = dot + 1;
    }
    return true;
}

} // namespace

bool is_newer_version(const std::string& remote, const std::string& local)
{
    std::array<long, 4> r, l;
    if (!parse_version_parts(remote, r) || !parse_version_parts(local, l))
        return false;
    return std::lexicographical_compare(l.begin(), l.end(), r.begin(), r.end());
}
// END version-compare

namespace {

const char* const SKIP_KEY = "bambuorca_skip_updates";

enum class Source { Fork = 0, Bambu = 1, Orca = 2 };
const size_t SOURCE_COUNT = 3;

struct SourceInfo
{
    const char* api_url;
    const char* label;
    const char* skip_tag;      // key in the saved skip string
    const char* releases_page; // fallback page to open
};

const SourceInfo SOURCES[SOURCE_COUNT] = {
    {"https://api.github.com/repos/chuckkay/BambuOrca-Studio/releases/latest", "BambuOrca-Studio (your fork)", "fork",
     "https://github.com/chuckkay/BambuOrca-Studio/releases"},
    {"https://api.github.com/repos/bambulab/BambuStudio/releases/latest", "Bambu Studio (upstream)", "bambu",
     "https://github.com/bambulab/BambuStudio/releases"},
    {"https://api.github.com/repos/OrcaSlicer/OrcaSlicer/releases/latest", "OrcaSlicer (upstream)", "orca",
     "https://github.com/OrcaSlicer/OrcaSlicer/releases"},
};

enum class Status { Pending, Ok, NotFound, Failed };

struct Result
{
    Status      status{Status::Pending};
    std::string tag;       // as published, e.g. "v02.09.02.65"
    std::string html_url;  // release page
    bool        has_zip{false};
    bool        newer{false};
};

std::string local_version(Source s)
{
    switch (s) {
    case Source::Fork: return BAMBUORCA_FORK_VERSION;
    case Source::Bambu: return BAMBUORCA_UPSTREAM_BAMBU_VERSION;
    default: return BAMBUORCA_UPSTREAM_ORCA_VERSION;
    }
}

// "v02.09.02.65" -> "02.09.02.65"; the fork keeps its "v" in the dialog.
std::string without_v(std::string tag)
{
    if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V'))
        tag.erase(0, 1);
    return tag;
}

std::string display_version(Source s, const std::string& version)
{
    return s == Source::Fork ? "v" + without_v(version) : without_v(version);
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

bool lower_ends_with(std::string s, const std::string& suffix)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool parse_release(const std::string& body, Result& out)
{
    nlohmann::json j = nlohmann::json::parse(body, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return false;
    out.tag = json_string(j, "tag_name");
    if (out.tag.empty())
        return false;
    out.html_url = json_string(j, "html_url");
    auto assets  = j.find("assets");
    if (assets != j.end() && assets->is_array()) {
        for (const nlohmann::json& asset : *assets)
            if (lower_ends_with(json_string(asset, "name"), ".zip"))
                out.has_zip = true;
    }
    return true;
}

// Skip string for the sources that currently have something newer, e.g.
// "fork:1.0.1|bambu:02.10.00.00|orca:2.6.0". A new release from any source changes it.
std::string skip_signature(const std::vector<Result>& results)
{
    std::string sig;
    for (size_t i = 0; i < SOURCE_COUNT; ++i) {
        if (!results[i].newer)
            continue;
        if (!sig.empty())
            sig += "|";
        sig += std::string(SOURCES[i].skip_tag) + ":" + without_v(results[i].tag);
    }
    return sig;
}

std::string page_for(size_t i, const Result& r)
{
    return r.html_url.empty() ? std::string(SOURCES[i].releases_page) : r.html_url;
}

wxString status_line(size_t i, const Result& r)
{
    const Source      s       = static_cast<Source>(i);
    const std::string current = display_version(s, local_version(s));
    wxString          line    = wxString::FromUTF8("\xE2\x80\xA2 ") + wxString::FromUTF8(SOURCES[i].label) + ": ";
    switch (r.status) {
    case Status::Ok: {
        const std::string latest = display_version(s, r.tag);
        if (r.newer) {
            line += wxString::FromUTF8(current + " \xE2\x86\x92 " + latest);
            if (s == Source::Fork)
                line += r.has_zip ? _L(" (portable ZIP available)") : _L(" (see the release page)");
            else
                line += _L(" (ready to merge into your fork)");
        } else {
            line += wxString::FromUTF8(current) + _L(" - up to date");
            if (latest != current)
                line += wxString::FromUTF8(" (latest release " + latest + ")");
        }
        break;
    }
    case Status::NotFound:
        line += wxString::FromUTF8(current) + (s == Source::Fork ? _L(" - no release published yet") : _L(" - no release found"));
        break;
    default:
        line += wxString::FromUTF8(current) + _L(" - could not check");
        break;
    }
    return line;
}

void show_summary(bool by_user, const std::vector<Result>& results)
{
    const bool any_newer = std::any_of(results.begin(), results.end(), [](const Result& r) { return r.newer; });
    const std::string signature = skip_signature(results);

    if (!by_user) {
        if (!any_newer)
            return;
        AppConfig* config = wxGetApp().app_config;
        if (config && config->get(SKIP_KEY) == signature) {
            BOOST_LOG_TRIVIAL(info) << "BambuOrca update: " << signature << " was skipped by the user";
            return;
        }
    }

    wxString text;
    if (by_user && !any_newer)
        text = _L("BambuOrca-Studio, Bambu Studio and OrcaSlicer are all up to date.");
    else if (any_newer)
        text = _L("Newer releases are available:");
    else
        text = _L("Version check:");
    text += "\n\n";
    for (size_t i = 0; i < SOURCE_COUNT; ++i) {
        // Startup lists only what has updates; the manual check lists all three.
        if (by_user || results[i].newer)
            text += status_line(i, results[i]) + "\n";
    }
    if (results[size_t(Source::Fork)].newer)
        text += "\n" + _L("Download the portable ZIP from the fork's release page and extract it over your install folder or into a new one.");
    else if (any_newer)
        text += "\n" + _L("Tell your assistant to merge the new upstream release into the fork.");

    wxDialog dialog(wxGetApp().mainframe, wxID_ANY, any_newer ? _L("BambuOrca-Studio Updates Available") : _L("BambuOrca-Studio Version Check"),
                    wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    auto* root  = new wxBoxSizer(wxVERTICAL);
    auto* label = new wxStaticText(&dialog, wxID_ANY, text);
    label->Wrap(dialog.FromDIP(560));
    root->Add(label, 0, wxALL, dialog.FromDIP(14));

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    // One button per release page worth opening; they leave the dialog open.
    for (size_t i = 0; i < SOURCE_COUNT; ++i) {
        if (!results[i].newer)
            continue;
        wxString caption;
        if (i == size_t(Source::Fork))
            caption = _L("Open fork download page");
        else
            caption = wxString::Format(_L("Open %s release notes"), i == size_t(Source::Bambu) ? "Bambu Studio" : "OrcaSlicer");
        auto*             button = new wxButton(&dialog, wxID_ANY, caption);
        const std::string url    = page_for(i, results[i]);
        button->Bind(wxEVT_BUTTON, [url](wxCommandEvent&) { wxLaunchDefaultBrowser(wxString::FromUTF8(url)); });
        buttons->Add(button, 0, wxRIGHT, dialog.FromDIP(8));
    }
    buttons->AddStretchSpacer(1);
    if (!by_user && any_newer) {
        auto* skip = new wxButton(&dialog, wxID_NO, _L("Skip"));
        skip->SetToolTip(_L("Do not ask again until another new release appears"));
        skip->Bind(wxEVT_BUTTON, [&dialog](wxCommandEvent&) { dialog.EndModal(wxID_NO); });
        buttons->Add(skip, 0, wxRIGHT, dialog.FromDIP(8));
    }
    auto* close = new wxButton(&dialog, wxID_CANCEL, _L("Close"));
    close->Bind(wxEVT_BUTTON, [&dialog](wxCommandEvent&) { dialog.EndModal(wxID_CANCEL); });
    buttons->Add(close, 0);
    root->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dialog.FromDIP(14));
    dialog.SetSizerAndFit(root);
    dialog.CentreOnParent();

    if (dialog.ShowModal() == wxID_NO) {
        if (AppConfig* config = wxGetApp().app_config)
            config->set(SKIP_KEY, signature);
    }
}

struct Pending
{
    std::mutex          mutex;
    std::vector<Result> results{SOURCE_COUNT};
    size_t              remaining{SOURCE_COUNT};
    bool                by_user{false};
};

std::atomic<bool> s_check_running{false};

void finish_one(const std::shared_ptr<Pending>& state, size_t index, Result result)
{
    bool                done = false;
    std::vector<Result> snapshot;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->results[index] = std::move(result);
        done                  = --state->remaining == 0;
        if (done)
            snapshot = state->results;
    }
    if (!done)
        return;
    for (size_t i = 0; i < SOURCE_COUNT; ++i) {
        Result& r = snapshot[i];
        r.newer   = r.status == Status::Ok && is_newer_version(r.tag, local_version(static_cast<Source>(i)));
        BOOST_LOG_TRIVIAL(info) << "BambuOrca update: " << SOURCES[i].skip_tag << " local " << local_version(static_cast<Source>(i))
                                << ", latest '" << r.tag << "', status " << int(r.status) << ", newer " << r.newer;
    }
    const bool by_user = state->by_user;
    wxGetApp().CallAfter([by_user, snapshot]() {
        s_check_running = false;
        show_summary(by_user, snapshot);
    });
}

} // namespace

void check_for_update(bool by_user)
{
    if (s_check_running.exchange(true)) {
        BOOST_LOG_TRIVIAL(info) << "BambuOrca update: a check is already running";
        return;
    }
    auto state     = std::make_shared<Pending>();
    state->by_user = by_user;

    for (size_t i = 0; i < SOURCE_COUNT; ++i) {
        Slic3r::Http http = Slic3r::Http::get(SOURCES[i].api_url);
        http.header("Accept", "application/vnd.github+json")
            .header("User-Agent", "BambuOrca-Studio")
            .header("X-GitHub-Api-Version", "2022-11-28")
            .timeout_connect(10)
            .timeout_max(30)
            .on_complete([state, i](std::string body, unsigned) {
                Result result;
                try {
                    if (parse_release(body, result))
                        result.status = Status::Ok;
                    else
                        result.status = Status::Failed;
                } catch (const std::exception& e) {
                    BOOST_LOG_TRIVIAL(error) << "BambuOrca update: bad release JSON: " << e.what();
                    result = Result();
                    result.status = Status::Failed;
                }
                finish_one(state, i, std::move(result));
            })
            .on_error([state, i](std::string, std::string error, unsigned status) {
                BOOST_LOG_TRIVIAL(warning) << "BambuOrca update: " << SOURCES[i].skip_tag << " check failed, status " << status
                                           << ", error " << error;
                Result result;
                result.status = status == 404 ? Status::NotFound : Status::Failed;
                finish_one(state, i, std::move(result));
            })
            .perform();
    }
}

} // namespace BambuOrcaUpdater
} // namespace GUI
} // namespace Slic3r
