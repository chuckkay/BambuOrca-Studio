# BambuOrca-Studio identity.
# Included immediately after version.inc so the generated libslic3r_version.h,
# Windows version resource, and wx app name pick up the fork identity.
# Upstream version.inc is left untouched (it is rewritten on every Bambu release).
# See FORK_NOTES.md.

set(BAMBUORCA_APP_NAME "BambuOrca-Studio")
set(BAMBUORCA_APP_KEY "BambuOrcaStudio")
set(BAMBUORCA_APP_CMD "bambuorca-studio")
set(BAMBUORCA_GCODEVIEWER_KEY "BambuOrcaStudioGcodeViewer")

# Override the names version.inc just set. Do not bump SLIC3R_VERSION here.
set(SLIC3R_APP_NAME "${BAMBUORCA_APP_NAME}")
set(SLIC3R_APP_KEY "${BAMBUORCA_APP_KEY}")
set(SLIC3R_APP_CMD "${BAMBUORCA_APP_CMD}")

# libslic3r.h keeps upstream string defaults behind #ifndef so a compile
# definition here wins without editing those literals on every merge.
add_compile_definitions(
    SLIC3R_APP_FULL_NAME="${BAMBUORCA_APP_NAME}"
    GCODEVIEWER_APP_NAME="${BAMBUORCA_APP_NAME} G-code Viewer"
    GCODEVIEWER_APP_KEY="${BAMBUORCA_GCODEVIEWER_KEY}"
)

# Windows config directory is wx AppName (SLIC3R_APP_KEY): %APPDATA%\BambuOrcaStudio
# Linux: $XDG_CONFIG_HOME/BambuOrcaStudio
# That is separate from Bambu Studio's BambuStudio / BambuStudioInternal folders.
message(STATUS "BambuOrca-Studio identity: ${SLIC3R_APP_NAME} (config key ${SLIC3R_APP_KEY})")
