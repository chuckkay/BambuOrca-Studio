# BambuOrca-Studio fork version: the single source of truth.
# Read by cmake/BambuOrcaIdentity.cmake (compile definitions for the splash screen,
# About dialog and the GitHub Releases update check) and by
# .github/workflows/windows-build.yml (artifact names, release tag and title).
#
# To ship a new build: bump BAMBUORCA_FORK_VERSION (major.minor.patch), commit,
# then run the Windows build workflow with publish_release (or push tag v<version>).
# The release tag must be exactly v<BAMBUORCA_FORK_VERSION>; CI checks this.
#
# The Bambu Studio base version is SLIC3R_VERSION from version.inc (upstream file).
set(BAMBUORCA_FORK_VERSION "1.0.2")
# OrcaSlicer release the plugin engine and overhang features were ported from.
set(BAMBUORCA_UPSTREAM_ORCA_VERSION "2.5.4")
