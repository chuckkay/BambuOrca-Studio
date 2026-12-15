// I18N first: it defines _L/_u8L only when wx has not defined _() yet.
#include "slic3r/GUI/I18N.hpp"
#include "BambuConnectHandoff.hpp"

#include <ctime>
#include <string>

#include <boost/filesystem.hpp>
#include <boost/log/trivial.hpp>

#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/stdpaths.h>
#include <wx/string.h>
#include <wx/utils.h>

#include "libslic3r/Format/bbs_3mf.hpp"
#include "slic3r/GUI/GUI.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/NotificationManager.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/Plater.hpp"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace bambuorca {

namespace {

namespace fs = boost::filesystem;

const char *const APP_TITLE          = "BambuOrca-Studio";
const char *const BAMBU_CONNECT_PAGE = "https://wiki.bambulab.com/en/software/bambu-connect";

// Sliced files handed to Bambu Connect are kept a few days (Bambu Connect reads the file after the
// hand-off, so it must not be deleted right away), then cleaned up on the next send.
const std::time_t KEEP_SECONDS = 3 * 24 * 3600;

fs::path handoff_dir()
{
    return Slic3r::GUI::into_path(wxStandardPaths::Get().GetTempDir()) / "BambuOrca-Studio" / "Bambu Connect";
}

void remove_old_handoffs(const fs::path &dir)
{
    boost::system::error_code ec;
    if (!fs::is_directory(dir, ec))
        return;
    const std::time_t now = std::time(nullptr);
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        boost::system::error_code fec;
        if (!fs::is_regular_file(it->path(), fec))
            continue;
        const std::time_t written = fs::last_write_time(it->path(), fec);
        if (!fec && now - written > KEEP_SECONDS)
            fs::remove(it->path(), fec);
    }
}

void show_file_in_folder(const fs::path &file)
{
#ifdef _WIN32
    const std::wstring args = L"/select,\"" + file.wstring() + L"\"";
    ::ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
#else
    Slic3r::GUI::desktop_open_any_folder(file.parent_path().string());
#endif
}

bool launch_url(const std::string &url)
{
#ifdef _WIN32
    const wxString wurl = wxString::FromUTF8(url.c_str());
    const INT_PTR  rc   = reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, L"open", wurl.wc_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (rc <= 32)
        BOOST_LOG_TRIVIAL(warning) << "Bambu Connect: ShellExecuteW failed with " << static_cast<long long>(rc);
    return rc > 32;
#else
    return wxLaunchDefaultBrowser(wxString::FromUTF8(url.c_str()));
#endif
}

// Saved-file message with big plain buttons: Get Bambu Connect / Show the file / Close.
void explain_and_offer(wxWindow *parent, const wxString &headline, const fs::path &file)
{
    const wxString text = headline + "\n\n" + "The sliced plate was saved here:\n" + wxString(file.wstring()) + "\n\n" +
                          "Install Bambu Connect (free from Bambu Lab), sign in with your Bambu Lab account, then tap "
                          "Send with Bambu Connect again. You can also open this file in Bambu Connect yourself.";
    wxMessageDialog dlg(parent, text, APP_TITLE, wxYES_NO | wxCANCEL | wxICON_INFORMATION);
    dlg.SetYesNoCancelLabels("Get Bambu Connect", "Show the file", "Close");
    const int answer = dlg.ShowModal();
    if (answer == wxID_YES)
        wxLaunchDefaultBrowser(BAMBU_CONNECT_PAGE);
    else if (answer == wxID_NO)
        show_file_in_folder(file);
}

} // namespace

std::string encode_uri_component(const std::string &utf8)
{
    static const char *hex = "0123456789ABCDEF";
    std::string        out;
    out.reserve(utf8.size() * 3);
    for (const char ch : utf8) {
        const unsigned char c = static_cast<unsigned char>(ch);
        const bool keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                          c == '.' || c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')';
        if (keep) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

bool is_bambu_connect_installed()
{
#ifdef _WIN32
    // Bambu Connect registers HKCR\bambu-connect with a "URL Protocol" value (HKCR also merges the
    // per-user HKCU\Software\Classes registration).
    HKEY key = nullptr;
    if (::RegOpenKeyExW(HKEY_CLASSES_ROOT, L"bambu-connect", 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    const bool is_protocol = ::RegQueryValueExW(key, L"URL Protocol", nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    ::RegCloseKey(key);
    return is_protocol;
#elif defined(__APPLE__)
    return wxFileName::DirExists("/Applications/Bambu Connect.app");
#else
    return false;
#endif
}

void send_plate_with_bambu_connect(wxWindow *parent)
{
    using namespace Slic3r;
    using namespace Slic3r::GUI;

    Plater *plater = wxGetApp().plater();
    if (plater == nullptr)
        return;

    auto                    &plates = plater->get_partplate_list();
    Slic3r::GUI::PartPlate  *plate  = plates.get_curr_plate();
    if (plate == nullptr || !plate->is_slice_result_ready_for_export()) {
        wxMessageBox("Slice this plate first, then tap Send with Bambu Connect.", APP_TITLE, wxOK | wxICON_INFORMATION, parent);
        return;
    }
    const int plate_idx = plates.get_curr_plate_index();

    // Same file name the "Export plate sliced file" dialog suggests (e.g. Cube_plate_1.gcode.3mf).
    wxString file_name = plater->get_export_gcode_filename(".gcode.3mf", true, false);
    if (file_name.empty())
        file_name = wxString::Format("plate_%d.gcode.3mf", plate_idx + 1);
    if (!file_name.Lower().EndsWith(".gcode.3mf")) {
        if (file_name.Lower().EndsWith(".3mf"))
            file_name = file_name.Left(file_name.length() - 4);
        if (file_name.Lower().EndsWith(".gcode"))
            file_name = file_name.Left(file_name.length() - 6);
        file_name += ".gcode.3mf";
    }
    wxString display_name = file_name.Left(file_name.length() - 10);
    if (display_name.empty())
        display_name = "BambuOrca-Studio plate";

    const fs::path dir = handoff_dir();
    boost::system::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        wxMessageBox("Could not create the temporary folder for Bambu Connect:\n" + wxString(dir.wstring()) + "\n" +
                         wxString::FromUTF8(ec.message().c_str()),
                     APP_TITLE, wxOK | wxICON_ERROR, parent);
        return;
    }
    remove_old_handoffs(dir);
    const fs::path out_path = dir / into_path(file_name);

    // Same export the "Export plate sliced file" command does: plate 3MF with its G-code.
    const int export_ret = plater->export_3mf(out_path,
                                              SaveStrategy::Silence | SaveStrategy::SplitModel | SaveStrategy::WithGcode |
                                                  SaveStrategy::SkipModel,
                                              plate_idx);
    if (export_ret < 0 || !fs::exists(out_path, ec)) {
        wxMessageBox("Could not save the sliced plate for Bambu Connect.\nCheck there is free disk space, then try again.",
                     APP_TITLE, wxOK | wxICON_ERROR, parent);
        return;
    }

    // Absolute path with forward slashes (C:/Users/...), the form other slicers hand to Bambu Connect
    // on Windows; the wiki's example is a POSIX path.
    wxString path_text(out_path.wstring());
    path_text.Replace("\\", "/");
    const std::string url = "bambu-connect://import-file?path=" + encode_uri_component(into_u8(path_text)) +
                            "&name=" + encode_uri_component(into_u8(display_name)) + "&version=1.0.0";
    BOOST_LOG_TRIVIAL(info) << "Bambu Connect hand-off: " << url;

    if (!is_bambu_connect_installed()) {
        explain_and_offer(parent, "Bambu Connect is not installed on this PC.", out_path);
        return;
    }
    if (!launch_url(url)) {
        explain_and_offer(parent, "Bambu Connect did not open.", out_path);
        return;
    }
    if (NotificationManager *notifications = plater->get_notification_manager())
        notifications->push_notification(into_u8(_L("Sent to Bambu Connect") + ": " + display_name + ". " +
                                                 _L("Pick your printer in Bambu Connect and start the print there.")));
}

} // namespace bambuorca
