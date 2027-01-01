# Desktop layout review

The Linux and Windows SDL3 apps share the SrvrUI menu bar. Press F10 to
open File, move between menus and commands with the arrow keys, press Enter
to activate a command, or Escape to dismiss. Clicking elsewhere also
dismisses a menu. View changes the shared style. Apps launches a sibling
from the same installation. Actions appears when there are additional
commands. Text and Sketch use SrvrUI toolbars with a More flyout when
commands no longer fit. Preview floats its toolbar over the image.

In Preview, move the pointer over the image or press Tab to reveal the
bottom controls. They hide after two seconds of inactivity and stay visible
while you interact with them. Move to the top edge or press F10 for menus.
Use Ctrl+O to open, 0 to fit, 1 for actual size, + and - to zoom, and drag
to pan. Fit preserves the aspect ratio and enlarges small images up to 400%.
The controls never change the image viewport.

Files opens in Icons view. Choose List for a compact view or Details for
sortable columns. Click a folder in the path or press Ctrl+L to type one.
Select with a click or the arrow keys and open with a double-click
or Enter. Back and Forward also respond to Alt+Left and Alt+Right. Type
in Find and press Enter or Refresh to filter the folder. F5 reloads it.
The last 24 locations retain the filter, selection and scroll position.

In Sketch, Pick samples the visible image without changing the drawing.
Eraser paints white on flat drawings and reveals lower layers in projects.
F7 toggles the Layers panel. Save keeps editable projects in `.srsketch`.
Use File → Export PNG to share a flattened image.
Fill replaces the connected region of matching pixels, stopping at different
colors and diagonal gaps. Each fill and completed eraser stroke is one undo
step. Use More to reach tools that do not fit across the window.

## Native SrvrOS

The standard and self-hosted systems build the same native application
sources. Launch an app from the desktop or its bundle to use these layouts.
The desktop provides the menu bar, window controls and application launcher.
Native apps keep their existing file dialogs, services and keyboard shortcuts.

- Files starts in Icons. Use Ctrl+1, Ctrl+2 and Ctrl+3 for Icons, List and
  Details. Find filters the current page. More opens the file actions.
- Text shows the filename and save state above the inline Find row.
  Click the filename or press Ctrl+L to edit the path. Ctrl+F and Ctrl+H
  open the advanced find and replace controls.
- Sketch keeps its 640 × 360 bitmap and saves BMP copies. Pick samples a
  color, Eraser paints white and Fill changes a connected area. The native
  editor does not support layered projects or PNG export.
- Preview floats its controls over the image. Tab or pointer movement
  reveals them. Clock keeps alarms, the timer and stopwatch running
  across tab changes. Terminal uses the client area above the status line.
- Calculator, Find, Help, Network and System use the available width for
  their controls and reserve the rest for content. Settings previews the
  appearance choices. Profiles shows the current appearance and opens
  Settings for edits, alongside native account and profile transfer tools.

## Window review

Reviewed the default 840 × 596 and minimum 504 × 416 logical window
sizes. Compact images show the state after the app's interaction check,
so they can differ from the opening screen.

| App | Layout reviewed |
| --- | --- |
| Calculator | Four-column keypad fills Basic. Scientific, Programmer and Convert keep the keypad beside their own functions. Programmer uses the shorter Integer label at narrow widths. The expression and result stay above the keys. |
| Clock | Clock shows the date, local time and alarm controls. Stopwatch keeps five laps. Timer previews the duration before starting. Switching tabs leaves all three running. |
| Files | Navigation, view switch and filter sit above the grid or list. Long paths retain their last components. Creation and rename controls sit below the content. |
| Find | Folder and search controls share a row, leaving the rest of the window for the path and scrollable results. |
| Help | Topic filter and launch action stay above the two panes. The topic text wraps in the reading pane. |
| Network | Ping and DNS lookup share a target field and aligned action buttons above the results. |
| Preview | The image occupies the full client area. Open, Fit, 100%, zoom, Sketch and the current zoom level appear together in a bottom overlay. |
| Profiles | Appearance, file exchange and named profiles have separate groups. The name field moves to its own row at narrow widths. |
| Settings | Style, accent and glass choices use aligned rows with a live preview underneath. |
| Sketch | The toolbar and color swatch stay above the canvas. A hint describes the active tool even when it moves into More. |
| System | Tabs and refresh controls stay above the summary and scrollable list across views. |
| Terminal | The terminal viewport fills the space between the menu and the status line. |
| Text | The toolbar, file status and search row stay above the document. The search field grows with the window. |

## Repeating the checks

Run CTest as described in the [Linux](linux.md) or [Windows](windows.md)
guide. Each application runs at 1× and 2×. The shared smoke test checks
registered control bounds, overlap and button label fit at body widths
of 480, 576, 680 and 960 logical pixels. It exercises menu selection and
dismissal, runs application commands, and resizes the SDL window to the
minimum. Inspect the BMPs under `build/<preset>/smoke/<app>-<scale>x/`
for text, spacing and custom drawing. Calculator includes extra captures
of all other modes at both sizes. Sketch includes its open overflow menu.
Clock captures each tab at both sizes. Preview includes the empty window,
controls and idle states, and checks that hidden buttons cannot receive clicks.
Files captures all three views, an empty folder, a compact grid and a drop
onto a parent folder. Sketch captures its layer panel at both window sizes
and a zoomed view after sampling the interior of a filled rectangle.

Native driver tests use hidden windows with synthetic input. They supplement
the visual review and do not test physical monitors or screen readers.

## Clock and Preview verification

The desktop changes were tested locally on top of SrvrApps
`6815962d0b839689aebf8ca01e4bbee2e1c61b05` with SrvrUI
`7ddcbd3e60e8e9bd49cfc2d6d2ecaf0fc0a36686`. Clock, Preview and Help
passed six CTest cases and six native driver runs per configuration on
Windows MSVC and MinGW64, and Ubuntu under WSLg with X11 and Wayland.
Wayland reported Mesa device initialization errors during startup but
completed the checks. The native SrvrOS applications were unchanged.

Windows Defender quarantined the separate MinGW64 `System.exe` during
installation after the suite ran. That detection remains unresolved.
The focused results above cover only Clock, Preview and Help.

## Files and Sketch verification

The next local changes used the same SrvrApps base and SrvrUI revision.
System was excluded from all builds and tests in this batch. Each of the
four host configurations passed 24 CTest cases for the other 12 apps and
six installed-program runs for Files, Find and Sketch at 1× and 2×.
The Windows builds used MSVC and MinGW64. Ubuntu ran under WSLg with
X11 and Wayland. The smoke helpers now clear the entire SDL event union
before setting fields, which prevents unintended key repeats in tests.
The grid, artwork and drawing tools are confined to the SDL3 apps.
The native SrvrOS applications were unchanged and were not retested.

## Files transfers and Sketch selection

Local SDL3 changes on the same Apps and UI revisions above passed the following checks.
System was excluded from every build and run. The native apps and SrvrUI were unchanged.

| Host | CTest, 12 apps at 1× and 2× | Installed Files, Find and Sketch at 1× and 2× |
| --- | --- | --- |
| Windows, Visual Studio | 24 passed | 6 passed |
| Windows, MSYS2 MinGW64 | 24 passed | 6 passed |
| Ubuntu WSLg, Wayland | 24 passed | 6 passed |
| Ubuntu WSLg, X11 | 24 passed | 6 passed |

The smoke tests dispatch synthetic input and check actual file contents and bitmap pixels.
Reviewed compact and normal captures of the folder drop menu, selection, Sketch tools and
shapes. Wayland logged Mesa device initialization errors but rendered and passed.
An interactive mouse drag beyond the window and unplugging a drive mid-transfer were
not exercised.

On the first X11 run both Files cases failed on the Windows-mounted build directory.
An isolated check reproduced EINVAL for renameat2 with RENAME_NOREPLACE there and
success under /tmp. The [Files move fallback](files-icon-grid.md) passed the full rerun.
Disposable directory checks verified successful regular file moves and collision
protection in both locations. Folder moves succeeded under /tmp and were refused
on the Windows mount with the source intact.

## Files Details view and Sketch canvas tools

The local SDL3 changes were tested on SrvrApps base
`6815962d0b839689aebf8ca01e4bbee2e1c61b05` with SrvrUI
`7ddcbd3e60e8e9bd49cfc2d6d2ecaf0fc0a36686`. Windows MSVC, Windows
MinGW64, WSLg Wayland and WSLg X11 each passed 24 CTest cases for 12 apps
and six installed-program runs for Files, Find and Sketch at 1× and 2×.
The installed binaries matched the build outputs. System was excluded.
Wayland again logged Mesa startup warnings and errors but completed rendering.
No toolkit or native SrvrOS changes were made.

Reviewed normal and compact captures from the SDL3 runs. Files checks used
real directory entries, reordered a multi-selection, changed views and copied
a file after sorting to verify the destination and size. Sketch checks used
synthetic input for the New dialog, the Image menu, keyboard undo and redo,
and brightness previews. They checked dimensions, pixel values, dirty state,
validation, cancellation and history rollover. See the [Files](files-icon-grid.md)
and [Sketch](sketch-roadmap.md) notes for control behavior and limits.

## Files navigation and Sketch layers

The local SDL3 changes used SrvrApps base
`6815962d0b839689aebf8ca01e4bbee2e1c61b05` and SrvrUI
`7ddcbd3e60e8e9bd49cfc2d6d2ecaf0fc0a36686`. Windows MSVC, Windows
MinGW64, WSLg Wayland and WSLg X11 each passed 24 CTest cases across 12 apps
and six installed-program checks for Files, Find and Sketch at 1× and 2×.
Each tested installed binary matched its build output. System was excluded.
Wayland logged Mesa driver initialization errors but rendered the captures.
These changes are confined to the desktop apps and their documentation.

Reviewed normal and compact screenshots on Windows and Linux. [Files](files-icon-grid.md)
checks exercised the editable path, history, invalid destinations and copying
through a highlighted parent at 504 × 416. [Sketch](sketch-roadmap.md) checks
exercised layer management, transparent erasing, hidden-layer protection,
undo across the first layer addition, malformed project rejection, reopening
and PNG export with unsaved edits. The smoke host suppresses external process
launches. The release check below used the installed programs outside smoke mode.

## Standalone release checkpoint

The tested `desktop/` Git tree was `b32943d9b0beb1149e63547097f25171bfbfdca7`
with the SrvrApps base and SrvrUI revision above. A clean Ubuntu build from
Git archives of the staged sources and the pinned toolkit passed all 24 CTest
cases for the [12-app subset](development.md). System remained excluded.

On Windows MSVC, Windows MinGW64 and Ubuntu WSLg X11, select
`Café shapes.srsketch` in Files and press Enter. The check used a 160 × 120
project with two layers, a teal field and a yellow circle. On each host the
launched Sketch process received the selected path with spaces and Unicode.
Window captures showed both colors on the canvas. The project bytes matched
across all three runs. An initial synthetic Windows double-click did not
launch Sketch. The successful end-to-end checks used keyboard activation.
The in-process Files smoke checks also exercise double-click folder navigation.
