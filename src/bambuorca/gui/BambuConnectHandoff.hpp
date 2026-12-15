#ifndef BAMBUORCA_BAMBU_CONNECT_HANDOFF_HPP
#define BAMBUORCA_BAMBU_CONNECT_HANDOFF_HPP

#include <string>

class wxWindow;

namespace bambuorca {

// Bambu Lab's network plugin refuses builds that Bambu Lab did not sign, so Print / Send from
// BambuOrca-Studio fails even when signed in. Bambu Connect is Bambu Lab's official bridge for
// third-party slicers: this exports the current plate's sliced file (.gcode.3mf) to a temp folder
// and opens it in Bambu Connect with the URL scheme documented at
// https://wiki.bambulab.com/en/software/third-party-integration
//   bambu-connect://import-file?path=<encodeURIComponent(path)>&name=<encodeURIComponent(name)>&version=1.0.0
// When Bambu Connect is not installed it offers the download page and shows the saved file.
void send_plate_with_bambu_connect(wxWindow *parent);

// True when the bambu-connect:// URL scheme is registered (Windows) or the app is in /Applications (macOS).
bool is_bambu_connect_installed();

// JavaScript encodeURIComponent() over UTF-8 bytes (exposed for tests).
std::string encode_uri_component(const std::string &utf8);

} // namespace bambuorca

#endif
