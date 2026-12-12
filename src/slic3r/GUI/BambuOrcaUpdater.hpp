#ifndef slic3r_GUI_BambuOrcaUpdater_hpp_
#define slic3r_GUI_BambuOrcaUpdater_hpp_

#include <string>

namespace Slic3r {
namespace GUI {
namespace BambuOrcaUpdater {

// BAMBUORCA: notify-only version check against three public GitHub repos
// (releases/latest of chuckkay/BambuOrca-Studio, bambulab/BambuStudio and
// OrcaSlicer/OrcaSlicer). It replaces Bambu Studio's own update check. It never
// downloads or runs anything: the dialog only opens release pages in the browser,
// and the fork is updated by hand from the portable ZIP.
//
// by_user == false (startup): silent unless at least one repo has a newer release
// that the user has not chosen "Skip" for. Offline, 404 and rate limits are only
// logged.
// by_user == true (Help > Check for Update): always shows current vs latest for
// all three.
//
// Must be called on the GUI thread. Requests run in the background; the dialog is
// shown on the GUI thread.
void check_for_update(bool by_user);

// True when remote is a higher dotted version than local. Compares the integer
// components of the first dotted number in each string (3 or 4 parts), so
// "v02.09.02.65" > "02.09.02.62", "v2.5.3" == "2.5.3". False when either does not
// parse, so a bad response never causes a false notification.
bool is_newer_version(const std::string& remote, const std::string& local);

} // namespace BambuOrcaUpdater
} // namespace GUI
} // namespace Slic3r

#endif // slic3r_GUI_BambuOrcaUpdater_hpp_
