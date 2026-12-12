#ifndef slic3r_GUI_BambuOrcaUpdater_hpp_
#define slic3r_GUI_BambuOrcaUpdater_hpp_

#include <string>

namespace Slic3r {
namespace GUI {
namespace BambuOrcaUpdater {

// BAMBUORCA: update check against the fork's GitHub Releases
// (https://github.com/chuckkay/BambuOrca-Studio/releases/latest), replacing
// Bambu Studio's own update check so an official Bambu release is never offered
// over the fork.
//
// by_user == false (startup): silent unless a newer release exists and the user
// has not chosen "Skip this version" for it. Offline, no release yet (404) or a
// bad response are only logged.
// by_user == true (Help > Check for Update): always answers, including
// "You're up to date" and "could not check" messages.
//
// Must be called on the GUI thread. The request runs in the background and the
// dialogs are shown on the GUI thread.
void check_for_update(bool by_user);

// True when remote ("v1.2.3", "1.2.3", "BambuOrca-Studio v1.2.3") is a higher
// major.minor.patch than local. False when either does not parse.
bool is_newer_version(const std::string& remote, const std::string& local);

} // namespace BambuOrcaUpdater
} // namespace GUI
} // namespace Slic3r

#endif // slic3r_GUI_BambuOrcaUpdater_hpp_
