# BambuOrca-Studio

BambuOrca-Studio is a slicer based on the latest [Bambu Studio](https://github.com/bambulab/BambuStudio), including its Bambu Lab printer support (H3C, H2D, AMS, and the rest of the upstream profiles), with two features brought over from [OrcaSlicer](https://github.com/SoftFever/OrcaSlicer) 2.5.x:

- **Local Python plugins.** Side-load and manage `.py` plugins from the Plugins menu. Orca Cloud hub login is not included.
- **Make overhangs printable.** Quality > Overhangs can reshape steep overhangs into printable conical material, with a maximum angle and a hole-area limit.

It installs beside Bambu Studio. The window title is **BambuOrca-Studio**, the Windows program is `BambuOrca-Studio.exe`, and settings live in `%APPDATA%\BambuOrcaStudio` (or `~/.config/BambuOrcaStudio` on Linux), not in the Bambu Studio config folder.

Upstream pin, merge notes, and the full branding file list are in [FORK_NOTES.md](FORK_NOTES.md).

![BambuOrca-Studio](resources/images/BambuOrca-Studio-splash.png)

## Build

Windows x64 (Visual Studio 2026), matching `.github/workflows/windows-build.yml`:

```bat
cmake -S deps -B deps\build -G "Visual Studio 18 2026" -A x64 -DDESTDIR="./BambuStudio_dep" -DCMAKE_BUILD_TYPE=Release -DDEP_DEBUG=OFF
cmake --build deps\build --config Release -- /m
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 -DBAMBUORCA_PYTHON_PLUGINS=ON -DCMAKE_PREFIX_PATH="%CD%\deps\build\BambuStudio_dep\usr\local" -DCMAKE_INSTALL_PREFIX="%CD%\install-dir" -DCMAKE_BUILD_TYPE=Release -DWIN10SDK_PATH="C:/Program Files (x86)/Windows Kits/10/Include/10.0.22000.0"
cmake --build build --config Release --target install -- /m
makensis /DINSTALL_PAYLOAD="%CD%\install-dir" /DOUTFILE=BambuOrca-Studio-Setup.exe scripts\nsis\BambuOrca-Studio.nsi
```

GitHub Actions **Windows build** produces a portable ZIP and an NSIS installer on manual dispatch and on `v*` tags.

Linux and macOS still follow the upstream Bambu Studio compile guides. Pass the same `BBL_RELEASE_TO_PUBLIC` / `BBL_INTERNAL_TESTING` / `BAMBUORCA_PYTHON_PLUGINS` options. Python plugins configure themselves off when the bundled CPython prefix is missing.

## Upstream sync

Bambu Studio's default branch is `master`.

```sh
./scripts/setup-upstream.sh
git fetch upstream master
git merge upstream/master
```

`scripts/setup-upstream.sh` also points `upstream/main` at that commit. `.github/workflows/sync-upstream.yml` opens a weekly pull request and lists any conflicted files in `UPSTREAM_CONFLICTS.md`.

## License

BambuOrca-Studio is licensed under the GNU Affero General Public License, version 3. It is based on Bambu Studio by Bambu Lab, which is based on PrusaSlicer by Prusa Research.

PrusaSlicer is licensed under the GNU Affero General Public License, version 3. PrusaSlicer is owned by Prusa Research. PrusaSlicer is originally based on Slic3r by Alessandro Ranellucci.

Slic3r is licensed under the GNU Affero General Public License, version 3. Slic3r was created by Alessandro Ranellucci with the help of many other contributors.

The GNU Affero General Public License, version 3 ensures that if you use any part of this software in any way (even behind a web server), your software must be released under the same license.

The Bambu networking plugin is based on non-free libraries. It is optional and provides extended networking for Bambu Lab printers. Without that plugin you can still slice and print from an SD card.
