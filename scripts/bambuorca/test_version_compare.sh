#!/usr/bin/env bash
# Compiles the version-compare block of BambuOrcaUpdater.cpp on its own and checks it.
# Usage: scripts/bambuorca/test_version_compare.sh [tag_bambu tag_orca]   (live tags optional)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
T="$(mktemp -d)"
{
  echo '#include <algorithm>'; echo '#include <array>'; echo '#include <regex>'; echo '#include <string>'
  echo '#include <cstdio>'; echo '#include <cstdlib>'; echo '#include <exception>'
  echo 'namespace T {'
  sed -n '/^\/\/ BEGIN version-compare/,/^\/\/ END version-compare/p' "$ROOT/src/slic3r/GUI/BambuOrcaUpdater.cpp"
  echo '}'
  cat <<'EOF'
static int failures = 0;
static void expect(const char* remote, const char* local, bool newer) {
    bool got = T::is_newer_version(remote, local);
    if (got != newer) { std::printf("FAIL remote=%s local=%s expected %d got %d\n", remote, local, newer, got); ++failures; }
    else std::printf("ok   %-26s vs %-14s newer=%d\n", remote, local, got);
}
int main(int argc, char** argv) {
    expect("v02.09.02.62", "02.09.02.62", false);
    expect("02.09.02.62", "v02.09.02.62", false);
    expect("v2.5.3", "2.5.3", false);
    expect("2.5.3", "v2.5.3", false);
    expect("v1.0.0", "1.0.0", false);
    expect("v02.09.02.65", "02.09.02.62", true);
    expect("v02.09.02.62", "02.09.02.65", false);
    expect("v02.10.00.00", "02.09.02.62", true);
    expect("v2.5.10", "2.5.3", true);
    expect("v2.5.3", "2.5.10", false);
    expect("v2.6.0", "2.5.3", true);
    expect("v1.0.1", "1.0.0", true);
    expect("v1.0.0", "1.0.1", false);
    expect("v2.5.3-beta1", "2.5.3", false);
    expect("BambuOrca-Studio v1.0.1", "1.0.0", true);
    expect("v02.09.02", "02.09.02.00", false);
    expect("", "1.0.0", false);
    expect("nightly-builds", "2.5.3", false);
    expect("v99999999999999999999.0.0", "1.0.0", false);
    for (int i = 1; i + 1 < argc; i += 2) expect(argv[i], argv[i + 1], false);
    if (failures) { std::printf("%d failure(s)\n", failures); return 1; }
    std::printf("all version comparisons ok\n");
    return 0;
}
EOF
} > "$T/t.cpp"
g++ -std=c++17 -O0 -o "$T/t" "$T/t.cpp"
"$T/t" "$@"
rm -rf "$T"
