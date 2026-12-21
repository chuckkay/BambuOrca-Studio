# BambuOrca-Studio

## Updates

### v1.0.3 (Dec 15, 2026)
- **Plugin windows, side panels and tabs:** OrcaSlicer's plugin screens now work. Plugins can open HTML windows and dialogs, a **side panel** docked on the right, left or bottom of the Prepare screen (with big **Pop out** / **Dock** and **Close** buttons; drag its edge to resize), and their own **tab** next to the built-in tabs. The page and the plugin talk through the same `window.orca` messages as OrcaSlicer. This is what **PrintPal** needs for its panel and its tab.
- **Slicing Pipeline Plugin section:** New **Process > Others > Slicing Pipeline Plugin** list. Tap **Add plugin** to pick a slicing plugin (for example **Support Fins**), and use **Move up**, **Change** and **Remove** on each row. Only the listed plugins run while slicing, in the listed order. The list is saved in the process preset and in 3MF projects. **Plugin Configuration > Configure plugins** sets per-process plugin settings.
- **Plugin settings:** New **Settings...** button in the Plugins window shows and edits a plugin's saved settings (JSON), or opens the plugin's own settings page when it has one. Filament and printer presets also get a **Plugin Configuration** button.
- **Import from plugin panels:** Plugins such as PrintPal that open a downloaded model in the app now start BambuOrca-Studio itself, so the model loads into the open window.
- **More plugin features:** Plugin notifications can have a clickable link, plugins can save a 3MF copy of the project, read the OpenGL info and the selected printer's model, firmware and connection, and see whether you are signed in to Orca Cloud.
- **OrcaSlicer 2.5.4:** The ported OrcaSlicer features are updated to OrcaSlicer 2.5.4: a plugin import-error fix, a see-through preview while painting in Texture Displacement, and the fuzzy skin warning now only shows when the model actually changed. Bambu Studio 02.09.02.65 is still the newest stable Bambu Studio release.

### v1.0.2 (Dec 15, 2026)
- **Send with Bambu Connect:** New **Send with Bambu Connect** choice at the top of the Print button's drop-down (and **File > Export > Send plate with Bambu Connect**). After slicing it saves the plate's sliced file (.gcode.3mf) and opens it in Bambu Lab's free **Bambu Connect** app, which sends it to the printer. Use it because Bambu Lab's network plugin refuses Print / Send from builds Bambu Lab did not sign. Once picked, it stays the main button. If Bambu Connect is not installed, it offers the download page and shows the saved file.
- **Plugins fixed:** Installed plugins now turn on right away and start again every time the app opens (v1.0.1 never started them). New **Run plugin** button in the Plugins window and a **Run plugin...** menu item run Script plugins. Each plugin row shows whether it is ON or off and what it adds. Texture packs from plugins now show in Texture Displacement. Permission prompts from plugins no longer freeze the load. Local install accepts **.py and .whl** files. Plugins that listen for events now get **New project**, **Project opened**, and **Slicing finished**.

<<<<<<< HEAD
### v1.0.1 (Dec 12, 2026)
- **Ripple fuzzy skin style:** Ported OrcaSlicer 2.5.3's **Ripple** noise type (`Ripples per layer`, `Ripple offset`, `Layers between ripple offset`) under **Process > Others > Fuzzy skin** and per-object settings (visible in Simple mode, supporting standard and Arachne walls).
- **Overhang changes overlay fix:** Fixed the magenta **Overhang changes** preview toggle so modified geometry highlights across all layers instead of only the first layer.
- **Texture Displacement fix:** Fixed the startup crash when opening Texture Displacement and separated seam-edit/adjust clicks from brush painting.
=======
> [!NOTE]
> For an update on the availability of previous Bambu Studio releases, please see our [official announcement](https://github.com/bambulab/BambuStudio/issues/13814).

# What are Bambu Studio's main features?
Key features are:
- Basic slicing features & GCode viewer
- Multiple plates management
- Remote control & monitoring
- Auto-arrange objects
- Auto-orient objects
- Hybrid/Tree/Normal support types, Customized support
- multi-material printing and rich painting tools
- multi-platform (Win/Mac/Linux) support
- Global/Object/Part level slicing parameters
>>>>>>> 9d78c04efd9d0bb9354c1b7ee547a291c5d9f50e

### v1.0.0 (Dec 12, 2026)
- **Texture Displacement:** Ported OrcaSlicer 2.5.3's surface texture displacement tool to paint regions, preview image-based height maps, and bake them into the mesh.
- **Fuzzy skin painting:** Added the fuzzy skin paint tool to paint exactly where fuzzy skin applies.
- **Preview toggles:** Added the **Overhang changes** magenta overlay checkbox plus Preview checkboxes to hide or show **Supports** and **Seams**.
- **Initial fork features:** Built on the latest Bambu Studio with **Local Python plugins**, **Make overhangs printable**, portable Windows x64 ZIP packaging, and in-app GitHub Releases update checks.

---

BambuOrca-Studio is a slicer based on the latest [Bambu Studio](https://github.com/bambulab/BambuStudio), including its Bambu Lab printer support (H3C, H2D, AMS, and the rest of the upstream profiles), with features brought over from [OrcaSlicer](https://github.com/SoftFever/OrcaSlicer) 2.5.4 and custom preview additions:

- **Python plugins (OrcaSlicer 2.5 plugin system).** Install `.py` / `.whl` plugins from this PC, or sign in to the **Orca Cloud Plugin Hub** (Google, GitHub, or Apple) and install the plugins you subscribed to. Turn plugins on or off, run Script plugins with **Run plugin**, pick slicing plugins per process under **Process > Others > Slicing Pipeline Plugin**, and plugin texture packs show in Texture Displacement. Plugin HTML windows, docked side panels and plugin tabs work like in OrcaSlicer. Printer-connection plugins are not available: Bambu Studio talks to printers only through Bambu Lab's network plugin, and OrcaSlicer's printer-agent system that those plugins plug into is not part of Bambu Studio. OrcaSlicer's local preset bundles do not exist in Bambu Studio either.
- **Make overhangs printable & overhang preview toggle.** `Quality > Overhangs` can reshape steep overhangs into printable conical material, with a maximum angle and a hole-area limit, plus an **Overhang changes** checkbox in Preview to highlight modified regions in magenta.
- **Preview checkboxes for Supports and Seams.** Quickly hide or show supports, seams, and overhang changes right from the Preview panel.
- **Fuzzy skin painting & Ripple style.** Paint where fuzzy skin applies on any model, and choose Orca's **Ripple** noise style alongside the built-in fuzzy skin styles under `Process > Others > Fuzzy skin` (and per object).
- **Texture Displacement.** Paint areas on a model and apply image-based height maps (knurling, wood grain, brick, etc.) directly to the geometry, preview them in 3D, and bake them into the mesh.

BambuOrca-Studio additions (not from OrcaSlicer):

- **Send with Bambu Connect.** Hands the sliced plate to Bambu Lab's Bambu Connect app with its official `bambu-connect://import-file` link, so you can still print on Bambu Lab printers even though the network plugin blocks Print / Send from unsigned builds.

It runs beside Bambu Studio as a portable app. The window title is **BambuOrca-Studio**, the Windows program is `BambuOrca-Studio.exe`, and settings live in `%APPDATA%\BambuOrcaStudio` (or `~/.config/BambuOrcaStudio` on Linux), not in the Bambu Studio config folder.

Upstream pin, merge notes, and the full branding file list are in [FORK_NOTES.md](FORK_NOTES.md).

![BambuOrca-Studio](resources/images/BambuOrca-Studio-splash.png)

## Build

Windows x64 (Visual Studio 2026), matching `.github/workflows/windows-build.yml`:

```bat
cmake -S deps -B deps\build -G "Visual Studio 18 2026" -A x64 -DDESTDIR="./BambuStudio_dep" -DCMAKE_BUILD_TYPE=Release -DDEP_DEBUG=OFF
cmake --build deps\build --config Release -- /m
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 -DBAMBUORCA_PYTHON_PLUGINS=ON -DCMAKE_PREFIX_PATH="%CD%\deps\build\BambuStudio_dep\usr\local" -DCMAKE_INSTALL_PREFIX="%CD%\install-dir" -DCMAKE_BUILD_TYPE=Release -DWIN10SDK_PATH="C:/Program Files (x86)/Windows Kits/10/Include/10.0.22000.0"
cmake --build build --config Release --target install -- /m
```

GitHub Actions **Windows build** produces a portable ZIP (`BambuOrca-Studio_v<version>_Windows_x64_portable.zip`) on manual dispatch and on `v*` tags.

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
