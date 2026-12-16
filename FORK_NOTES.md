# BambuOrca-Studio

Fork of [Bambu Studio](https://github.com/bambulab/BambuStudio) with two features ported from [OrcaSlicer](https://github.com/SoftFever/OrcaSlicer) 2.5.x. Printer profiles, including H3C, H2D, and AMS, are the upstream Bambu Studio profiles and are not edited by this fork.

## Upstream pin

| | |
| --- | --- |
| Remote | `https://github.com/bambulab/BambuStudio.git` |
| Default branch | `master` (there is no `upstream/main` on GitHub) |
| Commit | `58a36385bf78ae1583071c22d962dd5bc1c915c7` |
| `version.inc` | `02.09.02.62` |
| Latest release tag at fetch time | `v02.09.02.65` (not the default-branch tip) |

`scripts/setup-upstream.sh` fetches `master` and points both `upstream/master` and `upstream/main` at that commit, so `git merge upstream/main` and `git merge upstream/master` are the same merge.

## Identity (does not replace Bambu Studio)

`cmake/BambuOrcaIdentity.cmake` runs immediately after `version.inc` and overrides only the names. `version.inc` itself stays upstream so version bumps still merge.

| | Bambu Studio | BambuOrca-Studio |
| --- | --- | --- |
| Display name / window title | Bambu Studio / BambuStudio | BambuOrca-Studio |
| wx app name / config directory | `BambuStudio` (`%APPDATA%\BambuStudio`, or `BambuStudioInternal` when internal testing is on) | `BambuOrcaStudio` |
| Linux config | `~/.config/BambuStudio` | `~/.config/BambuOrcaStudio` |
| Unix CLI name | `bambu-studio` | `bambuorca-studio` |
| Windows GUI exe | `BambuStudio.exe` | `BambuOrca-Studio.exe` |
| Install folder (NSIS) | Bambu Studio's own folder | `%ProgramFiles%\BambuOrca-Studio` |

Release builds should pass `-DBBL_INTERNAL_TESTING=0` (the Windows workflow does). Internal testing appends `Internal` to the config directory; with the new app key that is `BambuOrcaStudioInternal`, still separate from Bambu Studio.

CMake target names (`BambuStudio`, `libslic3r`, `libslic3r_gui`) are unchanged so upstream build scripts keep matching.

## Where the fork code lives

New files, not edits of upstream:

- `cmake/BambuOrcaIdentity.cmake` — names
- `cmake/BambuOrcaPlugins.cmake` — embedded CPython + pybind11, GUI source list
- `src/bambuorca/overhangs/` — conical overhang algorithm
- `src/bambuorca/pipeline/` — function-pointer seams the slicer calls
- `src/bambuorca/gui/` — local plugin manager dialog
- `src/slic3r/plugin/` — OrcaSlicer 2.5.3 plugin engine (see below)
- `src/libslic3r/LifecycleEvents.hpp` — copied with the plugin engine
- `deps/python3/` — CPython 3.12.13 dependency script from OrcaSlicer
- `deps_src/pybind11/` — pybind11 headers from OrcaSlicer 2.5.3
- `src/slic3r/Utils/BoostProcessCompat.hpp` — Boost.Process v1/v2 include switch
- `.github/workflows/windows-build.yml`
- `.github/workflows/sync-upstream.yml`

Upstream files that this fork touches are marked with a `BAMBUORCA` comment at the edit. Those are the conflict sites on the next upstream merge:

- `CMakeLists.txt`, `src/CMakeLists.txt`, `src/slic3r/CMakeLists.txt`, `src/libslic3r/CMakeLists.txt`, `deps/CMakeLists.txt`
- `src/libslic3r/libslic3r.h` (`#ifndef` around the display-name macros)
- `src/libslic3r/PrintConfig.hpp`, `PrintConfig.cpp`, `Preset.cpp`, `Print.hpp`, `Print.cpp`, `PrintObject.cpp`, `PrintObjectSlice.cpp`, `Layer.cpp`, `GCode/PostProcessor.cpp`
- `src/slic3r/GUI/Tab.cpp`, `ConfigManipulation.cpp`, `MainFrame.cpp`, `GUI_App.cpp`

Do not reformat those files. Keep the `BAMBUORCA` blocks small and re-apply them if an upstream hunk overlaps.

## Make overhangs printable

Ported from OrcaSlicer `PrintObject::apply_conical_overhang` (present in 2.5.0 and unchanged in logic through 2.5.3). After layer slices exist and before filament-shrink compensation and MMU segmentation, each layer grows to cover the layer above inset by `tan(angle) * layer_height`. Base holes smaller than the hole-area setting, and fully covered by the layer above, are cut back out so they are not sealed.

Quality > Overhangs shows:

- Make overhangs printable
- Maximum angle (default 55°, 90° leaves the mesh alone)
- Hole area (mm², 0 fills every base hole)
- Detect overhang wall (existing Bambu setting, moved out of Quality > Advanced)

Turning the feature on asks for confirmation because it changes the model outline. Angle and hole size stay disabled until the feature is on. Changing any of the three keys invalidates slicing (`posSlice`).

Not ported from Orca's Overhangs group, because their slicing code is separate and is not in this fork: extra perimeters on overhangs, reverse on even, unsupported walls last. Detect-overhang speed tuning that BambuOrca-Studio already has is unchanged.

## Python plugins (local side-load)

Source is OrcaSlicer tag `v2.5.3` (`40c05129f566f3aef354ef4f9a6b3761fc678365`), which contains the 2.5.0 plugin system and later fixes. The PRs that landed that system are:

Updated in BambuOrca-Studio 1.0.3 to OrcaSlicer tag v2.5.4: the PythonInterpreter import-error fix, plus the plugin UI host (PluginHostUi, WebDialog, WebPanel, DockPanel, WebViewHostDialog, WebHosting, PluginProgressDialog, PluginsConfigDialog) and the Slicing Pipeline Plugin process option, adapted to Bambu Studio.

| PR | What it is |
| --- | --- |
| 14530 | Python plugin engine |
| 14776 | Loader / manager refactor |
| 14721 | Host API split (slicing pipeline capability) |
| 14746 | Per-plugin config |
| 14944 | Config actually applied; config UI |
| 14862 | Follow-up in the same series |
| 16070, 16473, 16552, 17285 | Later fixes included by taking the v2.5.3 tree rather than replaying each patch |

Orca's history between those PRs and v2.5.3 is the follow-up set. Replaying each PR onto BambuOrca-Studio does not work; the two trees diverged, so the v2.5.3 plugin directory is vendored and the Bambu call sites are the `BAMBUORCA` hooks.

What works:

- Embedded CPython 3.12 when dependencies have been built (`dep_python3` → `<dep-root>/libpython`).
- Discovery and install of local `.py` plugins under the fork config directory `bambuorca_plugins/` (not Orca's `orca_plugins`, and not inside BambuOrca-Studio's config folder).
- Plugins menu: install a file (.py or .whl), turn on (load), turn off (unload), remove, rescan, and Run plugin. A separate "Run plugin..." menu item lists every loaded Script capability.
- Startup (bambuorca::initialize_local_plugins): synchronous discovery, then every plugin whose install-state sidecar says enabled is loaded (OrcaSlicer GUI_App::on_init_inner does the same). Installing turns the plugin on right away.
- GUI wiring kept from OrcaSlicer GUI_App::init_plugin_gui_wiring (bambuorca wire_plugin_gui_once): Resource Texture packs register with PluginResourceTextures so Texture Displacement lists them; plugin windows/dock panels close with their plugin (PluginHostUi::close_windows_for_plugin); Pages capabilities get a main tab (PluginPages, appended after the built-in tabs by MainFrame). Printer agents and the speed dial are Orca-only and not wired.
- Lifecycle events fired from Plater: NewProject, ProjectOpened, SlicingJobComplete. The other Orca events are not fired yet.
- Slicing-pipeline plugins listed in the process option `slicing_pipeline_plugin` (Process > Others > Slicing Pipeline Plugin, OrcaSlicer 2.5.4 behavior) run at slice, perimeters, prepare-infill, infill, ironing, support, overhang-for-lift, wipe tower, skirt/brim, and after classic G-code post-process scripts, in list order. The `plugins` manifest ("name;uuid;capability") is derived by ConfigBase::update_plugin_manifest / save_to_json; `print/printer/filament_plugin_config_overrides` hold per-preset plugin config (PluginsConfigDialog). The picker is BambuOrca's own touch UI (PluginField + BambuOrcaPluginPicker) instead of Orca's combo-box dialog.
- `orca.host.ui` from OrcaSlicer 2.5.4 in full: message, push_notification with hyperlink callback, progress dialogs, create_window (WebDialog), create_dock_panel (DockPanel as a Plater AUI pane, left/right/bottom/float), and the window.orca JS bridge.
- `orca.host` app API from 2.5.4: plater().is_presets_dirty / inside_snapshot_capture / export_3mf_copy, gl_info, selected_printer (Bambu device list, agent "bbl"), app_info with Orca Cloud is_signed_in and the Bambu network plugin version. network_plugin_error is always empty (Bambu has no load-error record).

Orca Cloud Plugin Hub sign-in was added later (see "Orca Cloud Plugin Hub sign-in" below); `app_info()["is_signed_in"]` reports it. Bambu Lab account login, the Bambu network plugin, H3C / H2D / AMS, and device pages are the upstream code.

Not ported, on purpose:

- Orca printer-agent plugins (`IPrinterAgent`). Bambu's own network plugin still talks to the printer.
- Orca local preset bundles (`reload_local_bundle`, `bundle_id`): Bambu Studio has no bundle store.
- Steps Orca fires but Bambu Studio does not compute: curled-extrusion estimate, Z contouring, path simplify. The Python enum values exist so plugins can name them; they are never called.
- Resource-texture packs are not wired into Bambu's texture library.

`BAMBUORCA_PYTHON_PLUGINS` defaults to ON and turns itself OFF, with a CMake status line, when `<dep-root>/libpython` is missing. The rest of the slicer still configures. Rebuild deps and reconfigure to turn plugins back on.

## Merging upstream

```sh
./scripts/setup-upstream.sh
git fetch upstream master
git merge upstream/master
```

If it conflicts, the markers will be in the files listed above. Prefer keeping upstream printer profiles and the upstream body of a function, then re-apply the `BAMBUORCA` block. `.github/workflows/sync-upstream.yml` does this weekly and opens a pull request. A conflicted merge is still pushed: `UPSTREAM_CONFLICTS.md` lists the files, and the conflict markers stay in the branch until someone resolves them.

## Windows build

On GitHub Actions: Actions → Windows build → Run workflow. It also runs on tags `v*` / `V*`.

The job needs Visual Studio 2026 (the generator upstream uses: `Visual Studio 18 2026`), NSIS, and a full dependency build the first time. Artifacts:

- `BambuOrca-Studio_Windows_x64_V<version>_portable.zip`
- `BambuOrca-Studio_Windows_x64_V<version>_Setup.exe`

Locally, from a Visual Studio 2026 x64 developer prompt, matching `.github/workflows/windows-build.yml`:

```bat
cmake -S deps -B deps\build -G "Visual Studio 18 2026" -A x64 -DDESTDIR="./BambuStudio_dep" -DCMAKE_BUILD_TYPE=Release -DDEP_DEBUG=OFF
cmake --build deps\build --config Release -- /m
cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DBBL_RELEASE_TO_PUBLIC=1 -DBBL_INTERNAL_TESTING=0 -DBAMBUORCA_PYTHON_PLUGINS=ON -DCMAKE_PREFIX_PATH="%CD%\deps\build\BambuStudio_dep\usr\local" -DCMAKE_INSTALL_PREFIX="%CD%\install-dir" -DCMAKE_BUILD_TYPE=Release -DWIN10SDK_PATH="C:/Program Files (x86)/Windows Kits/10/Include/10.0.22000.0"
cmake --build build --config Release --target install -- /m
makensis /DINSTALL_PAYLOAD="%CD%\install-dir" /DOUTFILE=BambuOrca-Studio-Setup.exe scripts\nsis\BambuOrca-Studio.nsi
```

`version.inc` is still the upstream version string. The Windows workflow reads it for the artifact name.

An example slicing plugin from Orca is at `sandboxes/bambuorca_inset_plugin_example.py`. Install it from the Plugins menu after a build that found bundled Python.

## Branding

The mark is a rounded tile split between Bambu green `#00AE42` and slate `#0C242C`, with a white geometric ribbon and a teal `#2EC4B6` fin. It is drawn in `resources/images/BambuOrca-Studio.svg`.

Startup splash is a 480×480 (rendered at 960×960) image, `resources/images/bambuorca_splash.png`, loaded by `BBLSplashScreen::MakeBitmap`. The light band at the bottom is where the version and status line are drawn. `resources/images/splash_logo.svg` is the fallback mark. The About dialog image is `BambuStudio_about.svg` (same art as `BambuOrca-Studio-about.svg`) because `AboutDialog` loads that upstream name.

User-facing product strings in the C++ sources say **BambuOrca-Studio**. Translated `.po` / `.mo` catalogs are still the upstream Bambu Studio translations; English source strings are what an untranslated UI shows. Window title, About title, splash title, installer, and the Linux desktop entry use the fork name. CMake target names (`BambuStudio`, `libslic3r`) are unchanged.

### Files replaced in place (upstream names, new pixels)

These keep their paths so existing `load_svg("BambuStudio")` and `BambuStudioTitle.ico` call sites pick up the new art without a rename on every dialog:

- `resources/images/BambuStudio.svg`
- `resources/images/BambuStudioBlack.svg`
- `resources/images/BambuStudio.png`
- `resources/images/BambuStudio.ico`
- `resources/images/BambuStudio.icns`
- `resources/images/BambuStudioTitle.ico`
- `resources/images/BambuStudio_32px.png`
- `resources/images/BambuStudio_128px.png`
- `resources/images/BambuStudio_192px.png`
- `resources/images/BambuStudio_192px_grayscale.png`
- `resources/images/BambuStudio_192px_transparent.png`
- `resources/images/BambuStudio-mac_128px.png`
- `resources/images/BambuStudio-mac_256px.ico`
- `resources/images/BambuStudio_about.svg`
- `resources/images/splash_logo.svg`

### Files added under the fork name

- `resources/images/BambuOrca-Studio.svg`
- `resources/images/BambuOrca-Studio.ico`
- `resources/images/BambuOrca-Studio.icns`
- `resources/images/BambuOrca-Studio_32px.png`
- `resources/images/BambuOrca-Studio_128px.png`
- `resources/images/BambuOrca-Studio_192px.png`
- `resources/images/BambuOrca-Studio_256px.png`
- `resources/images/BambuOrca-Studio-splash.svg`
- `resources/images/BambuOrca-Studio-splash.png`
- `resources/images/bambuorca_splash.png`
- `resources/images/BambuOrca-Studio-about.svg`
- `scripts/nsis/BambuOrca-Studio.nsi`

Windows resource scripts point their icon at `BambuOrca-Studio.ico` and `OriginalFilename` at `BambuOrca-Studio.exe`. The Linux `.desktop` file is still named `BambuStudio.desktop` (the CMake install path) and its `Name`, `Icon`, and `Exec` are `BambuOrca-Studio` / `bambuorca-studio`. The hicolor icon install name is `BambuOrca-Studio.png`.

## Versions and updates

`bambuorca_version.inc` is the single source of the fork version (`BAMBUORCA_FORK_VERSION`, major.minor.patch) and the OrcaSlicer version the ported features come from. The Bambu Studio base version is `SLIC3R_VERSION` from upstream `version.inc`. `cmake/BambuOrcaIdentity.cmake` turns them into compile definitions; `src/slic3r/GUI/BambuOrcaVersion.hpp` builds the display strings.

- Splash screen: `BambuOrca-Studio v<fork>` and `Bambu Studio <bambu>  |  OrcaSlicer <orca>` under the wordmark. The About dialog shows the same.
- Updates (notify only): Bambu's update server and beta channel are compiled out (`BAMBUORCA_USE_UPSTREAM_UPDATE_CHECK` is not defined). `src/slic3r/GUI/BambuOrcaUpdater.cpp` reads releases/latest of chuckkay/BambuOrca-Studio, bambulab/BambuStudio and OrcaSlicer/OrcaSlicer at startup (silent unless something is newer and not skipped) and from Help > Check for Update (shows all three). It only opens release pages; it never downloads or runs anything. A newer Bambu or Orca release means "merge upstream into the fork"; a newer fork release means "download the portable ZIP by hand". Versions are compared by integer components, so `v02.09.02.62` equals `02.09.02.62`; `scripts/bambuorca/test_version_compare.sh` tests it.
- Releasing: portable ZIP only (no installer; `scripts/nsis/` is unused). Bump `BAMBUORCA_FORK_VERSION`, commit, then run the Windows build workflow with `publish_release` ticked (or push tag `v<version>`). CI refuses a tag that does not match the file.

## Orca Cloud Plugin Hub sign-in (plugins only)

- src/slic3r/plugin/OrcaCloudServiceAgent.{hpp,cpp}: slim Orca Cloud client, separate from the
  Bambu Lab login. Browser sign-in with Google, GitHub or Apple through Supabase PKCE at
  auth.orcaslicer.com, same redirect as OrcaSlicer 2.5.3
  (http://localhost:41172/callback?orca_state=..., falls back to 41173 / 41174).
  Only the refresh token and user id / names are stored: Windows Credential Manager
  (target BambuOrca-Studio/OrcaCloud), wxSecretStore elsewhere. The 8 plugin API calls and
  their manifest parsing are copied from OrcaSlicer v2.5.3.
- src/slic3r/plugin/CloudPluginService.cpp: OrcaSlicer v2.5.3 file (only tls_verify removed;
  Bambu Studio's Http always verifies TLS).
- Plugins dialog: Sign in / Sign out, Browse Community Plugins, Sync subscribed plugins,
  Install / Update cloud plugin, Unsubscribe. Subscribe on the hub website, then Sync.
- Upstream Bambu Studio base is v02.09.02.65 (merged, no deps changes).

## Texture Displacement (OrcaSlicer v2.5.3, PRs #14662 #16076 #16147 #16148 #16149)

- libslic3r: TextureBake/*, TextureDisplacement.{hpp,cpp}, TextureDisplacementTypes.hpp (layer/option types, split
  out because TriangleSelector.hpp includes Model.hpp). ModelVolume carries 8 texture_displacement_facets_N masks,
  layers and options. ModelVolume::save_painting()/restore_painting() and TriangleSelector::remap_painting() come
  from Orca (Bambu's select_patch() has no "select partially" flag; triangle splitting covers it).
  png::is_decodable_8bit_png(), FacetsAnnotation::set_data(). MeshBoolean: CGAL LSCM unwrap + isotropic remesh.
- .3mf: paint_texture_0..7 triangle attributes, Metadata/texture_displacement/<id>.json + <id>_<slot>.png, and the
  "texture_displacement" volume metadata key (Orca PR #16148 layout, so projects open in OrcaSlicer too).
- GUI: Gizmos/GLGizmoTextureDisplacement (toolbar after Fuzzy Skin, shortcut Ctrl+J; Orca uses D, which Bambu
  already uses), UVEditorCanvas (dockable "UV Editor" AUI pane, Plater::show_uv_editor()), TextureLibrary,
  TextureProjectorFrame, AnimatedTexture (tooltip media), Jobs/TextureDisplacement{Bake,Debug,Prepare,Preview}Job.
  Gizmos/GLGizmoUtils is a Bambu-styled rewrite (Bambu tooltip icon, Bambu green confirm buttons, text links for
  the Orca wiki/video guides). Shaders texture_displacement_shaded / _uvcheck (110 + 140) are registered in
  GLShadersManager. GLCanvas3D::is_frame_in_progress() and GLGizmoPainterBase::is_painting() were added.
- Adapted to Bambu: shared_ptr shaders with bind_shader()/unbind_shader(), GLModel::render_geometry(), Bambu
  GLGizmoPainterBase ctor and const render_painter_gizmo(), std::array<float,4> colours, core-profile check from
  the GL context. Painted mixes fall back to their dominant physical filament (Bambu's mixed-filament sidebar has
  no programmatic "ensure blend" call yet).
- Icons: no Bambu icon was overwritten. The toolbar icon is toolbar_texture_displacement{,_dark}.svg (40x40, Bambu
  green #00AE42, like toolbar_fuzzyskin). Panel icons texture_displacement_*.svg and menu_mirror_x.svg are Orca's,
  recoloured to Bambu green with editor metadata stripped; sphere/cube/cylinder reuse Bambu's
  toolbar_modifier_*.svg. Tooltip media live in resources/images/texture_displacement/, the 44 built-in heightmaps
  in resources/textures/displacement/ (installed with the whole resources dir).

## Send with Bambu Connect (v1.0.2)

Bambu Lab's network plugin rejects Print / Send from builds Bambu Lab did not sign. src/bambuorca/gui/BambuConnectHandoff.{hpp,cpp} exports the current plate exactly like "Export plate sliced file" (SaveStrategy Silence | SplitModel | WithGcode | SkipModel) to %TEMP%/BambuOrca-Studio/Bambu Connect/<name>.gcode.3mf (files older than 3 days are removed on the next send) and opens

    bambu-connect://import-file?path=<encodeURIComponent(path)>&name=<encodeURIComponent(name)>&version=1.0.0

as documented at https://wiki.bambulab.com/en/software/third-party-integration. On Windows the path is absolute with forward slashes (C:/...). Bambu Connect is detected by its HKCR\bambu-connect "URL Protocol" registration; when missing the user gets Get Bambu Connect / Show the file buttons. MainFrame: PrintSelectType::eSendBambuConnect, first entry in the Print drop-down for Bambu printers; the choice is remembered in app config key bambuorca_print_choice. File > Export > Send plate with Bambu Connect calls the same function.
