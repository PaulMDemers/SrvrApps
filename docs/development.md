# Developing SrvrApps

For the standalone SDL3 programs, follow the [Windows guide](windows.md) or
[Linux guide](linux.md). To build and test a subset excluding System, configure
using that guide, then run the following example. Replace `linux` with `vs`
or `mingw` on Windows.

```sh
cmake --build --preset linux --parallel 4 --target Clock Calculator Help Settings Text Files Find Profiles Terminal Preview Sketch Network
ctest --preset linux -E '^System_'
```

The default build and install expect all 13 executables. For this subset, run
the built applications from the build output directory and keep the executables
and SDL runtime together.

## SrvrOS build

SrvrApps supplies native applications to [SrvrOS](https://github.com/PaulMDemers/SrvrOS).
The OS owns the compiler, SDK, application runtime, image assembly and guest tests.
Start with a recursive SrvrOS checkout, even when the change only touches an app.

```sh
git clone --recurse-submodules https://github.com/PaulMDemers/SrvrOS.git
cd SrvrOS
git submodule status --recursive
git -C userspace/apps switch -c codex/my-app-change
make check-host
```

Run the commands below from the SrvrOS root. Edit app code under
`userspace/apps`. If you already have a standalone SrvrApps branch, fetch its
commit into the app submodule and select it on a matching SrvrOS branch.
Read the OS pin with `git ls-tree HEAD userspace/apps userspace/widgets` and the
packet version in `shared/include/srvros/desktop_protocol.h`. Record the actual
revisions used for validation. Follow the OS guide for
[Apple Silicon builds](https://github.com/PaulMDemers/SrvrOS/blob/main/docs/macos-development.md).

## Build Sketch inside SrvrOS

On the matched SrvrOS developer disk, open Terminal, change to
`/fat/sdk/desksketch` and run `make open`. The
[guest recipe](../desksketch/Makefile) compiles the existing C source, links
the entry, copies the release manifest and welcome resource, and validates
and launches the local `Sketch.app`. Run `make` alone for a build without a
launch. From the host SrvrOS root, `make smoke-native-sketch` tests the
workflow on a disposable disk.

To use a guest-built compiler, first run `make` in `/fat/sdk/bootstrap`.
Run `export CC_PREFIX=/fat/sdk/bootstrap/` in the same Terminal, then
return to `/fat/sdk/desksketch` and run `make open`. Both compile and link
commands use the selected compiler and its matching runtime. The host
target `make smoke-native-bootstrap` tests this workflow after two
compiler generations.

## Choose the checks

| Area | Focused host targets from SrvrOS |
| --- | --- |
| Text layout and editing | `make test-tool-text-layout test-tool-text-history test-text-replace` |
| Files and the shared file worker | `make test-files test-file-service` |
| Settings and preferences | `make test-settings test-preferences` |
| System and Network Utility | `make test-system test-network-app` |
| Preview, Sketch and Help | `make test-preview-app test-sketch-app test-help-app` |
| Clock, Calculator and Find Files | `make test-clock-app test-calculator-app test-find-app test-file-search` |
| Desktop runtime or several apps | `make test-desktop` |

```sh
tools/host-env.sh make -j2 all test-native-app-bundles
tools/host-env.sh python3 tools/desktop_apps_smoke.py
```

Use the matching app or feature smoke in [the OS test guide](https://github.com/PaulMDemers/SrvrOS/blob/main/docs/testing.md)
when a more specific workflow is available. App directories and guest executable
names can differ. Inspect the OS application catalog and Makefile to find the
exact executable. For example, Files, Text and Settings are roles in
`/fat/bin/desktools`. Keep guest evidence in the OS checkout's ignored
`build/review/` directory.

For Files, Find and chooser actions carry the worker's device and inode
together. Inode numbers can repeat on different mounts. Recheck a
result and pass its original pair through desk_app_launch_file,
desk_app_open_selection or desk_app_drop_selection. For Reveal bind the
parent directory. For a marked batch bind each file independently.
A new process parses SRVROS_DOCUMENT_ID for its startup path only.
An existing service copies the identity from desk_open_document before
acknowledging. Pass that pair into the read or list job before dispatch.
Preview keeps the decoded file's identity with its pixels for Edit in
Sketch. A failed replacement leaves both unchanged.
Preserve a document's identity across pending prompts and only replace
it after a successful read or save.
Build against the matching SrvrOS file, search and image contracts and
SrvrUI listing decoder. Run `make test-desktop test-file-change
test-file-verify` and the desktop apps, file transfer and content search
guest checks from the OS checkout.

The Dec 31, 2026 handoff checks used local edits on SrvrApps
`a530811d6` and SrvrOS `5b2352d9b` with SrvrUI `85cc018b3` and
ports `5e4a42051`. The desktop host suite and QEMU content search,
Open With, drops, marked files, Qt viewer, existing-window routing
and Preview to Sketch checks passed. Refresh
Files after a save by replacement before choosing the new file.

The Dec 31, 2026 integration used local edits on SrvrApps
`ad5f2b90788`, SrvrOS `1e15e25987f` and SrvrUI `7ddcbd3e60e`
with ports `5e4a4205183`. The desktop host checks and QEMU apps,
content search, two-window transfer and screenshot workflows passed.

Press Ctrl+Shift+O on a file to choose an application. In SrvrOS sessions
with a persistent profile, **Always use** saves the choice by extension.
Without a profile, **More apps…** appears when the desktop advertises
additional handlers for the extension. If the built-in choices already
fill the dialog, Files opens the desktop chooser directly. A PNG on a
desktop with the Qt media build offers Preview, Text and Image Viewer.
Preview remains the default. Run the desktop toolkit smoke with
`--viewer` to verify PNG opening and dragging on a disposable disk.
Run `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --live-documents`
from the OS checkout with the GTK and Qt desktop image. Repeat with
`--documents` for a persistent profile on a temporary disk.

On a desktop with the GTK and Qt editors, drag a text file from Files
onto an open editor's content area. Press Escape to cancel before release.
Run `tools/host-env.sh python3 tools/desktop_toolkit_smoke.py --drops` to
check both editors with mouse input and a disposable disk.

To drag several files, focus the list and press Ctrl+Space on each row to
toggle its mark. Drag one of the marked files onto an editor. Escape clears
the marks. Refreshing, sorting or leaving the current page clears them too.
Other Files commands still use the current row. Run the same smoke with
`--drag-data` to test a two-file drop and selected text copies.

To test removable drives, run `python3 tools/usb_hotplug_smoke.py --desktop`
from a built SrvrOS checkout with the matching USB volume syscall. It opens
Files, inserts a temporary exFAT drive, creates a folder, ejects and reconnects
the drive. Check `build/review/usb-hotplug/reopened.png` for the folder.
Use the insertion generation from the displayed row when requesting eject.
A table slot alone can already belong to another drive.

To test Power and sensors, run `make test-settings test-system`. In
Settings > Devices, scroll below Display. The section appears once the
kernel supplies a fresh reading. It shares System's cached readings and
freshness checks. Stale readings should become unavailable without moving
the controls or changing the scroll range. Also check the narrow window
and the dedicated Wi-Fi view, which has no sensor section.

## Decide where the change belongs

- Put application behavior and its UI in SrvrApps. Use the existing model,
  control and action handler for menu, keyboard and pointer events.
- Put reusable controls and drawing in [SrvrUI](https://github.com/PaulMDemers/SrvrUI).
  Put transport, shared desktop runtime and OS policy in SrvrOS.
- Use the [application lifecycle contract](https://github.com/PaulMDemers/SrvrOS/blob/main/docs/desktop-application-lifecycle.md)
  for owned dialogs, Quit, and accepted background jobs. For layout changes,
  exercise keyboard focus, pointer cancellation and the 280 × 240 minimum
  client size alongside the normal window.
- Commit and publish the app revision before proposing its OS pin. Include
  paired OS or toolkit changes in the review and list the checks run on the
  exact revision set.
