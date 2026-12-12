#ifndef slic3r_GUI_BambuOrcaVersion_hpp_
#define slic3r_GUI_BambuOrcaVersion_hpp_

// BAMBUORCA: fork version and the upstream versions it is built from.
// The values come from bambuorca_version.inc and version.inc through
// compile definitions set in cmake/BambuOrcaIdentity.cmake. Do not hard-code
// version numbers anywhere else; bump bambuorca_version.inc instead.

#ifndef BAMBUORCA_FORK_VERSION
#error "BAMBUORCA_FORK_VERSION is not defined. cmake/BambuOrcaIdentity.cmake must be included after version.inc."
#endif
#ifndef BAMBUORCA_UPSTREAM_BAMBU_VERSION
#error "BAMBUORCA_UPSTREAM_BAMBU_VERSION is not defined. cmake/BambuOrcaIdentity.cmake must be included after version.inc."
#endif
#ifndef BAMBUORCA_UPSTREAM_ORCA_VERSION
#error "BAMBUORCA_UPSTREAM_ORCA_VERSION is not defined. cmake/BambuOrcaIdentity.cmake must be included after version.inc."
#endif

// "BambuOrca-Studio v1.0.0"
#define BAMBUORCA_FORK_DISPLAY "BambuOrca-Studio v" BAMBUORCA_FORK_VERSION
// "Bambu Studio 02.09.02.62  |  OrcaSlicer 2.5.3"
#define BAMBUORCA_UPSTREAM_DISPLAY "Bambu Studio " BAMBUORCA_UPSTREAM_BAMBU_VERSION "  |  OrcaSlicer " BAMBUORCA_UPSTREAM_ORCA_VERSION

// GitHub repository the in-app update check reads releases from.
#define BAMBUORCA_GITHUB_REPO "chuckkay/BambuOrca-Studio"

#endif // slic3r_GUI_BambuOrcaVersion_hpp_
