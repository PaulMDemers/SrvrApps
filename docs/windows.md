# SrvrApps on Windows

The Windows build produces 13 GUI executables. Keep them together with
`SDL3.dll` so Help, Files, Find and Preview can open sibling applications.
Launch `Help.exe` for the desktop guide. Topics marked as SrvrOS references
describe the native guest environment.

## Build and install

Run these commands from the SrvrApps root in PowerShell. Use native Windows
CMake 3.21 or later with support for the selected generator. The presets use
the sibling `../SrvrUI` source tree. Pass `-DSRVRUI_SOURCE_DIR=C:/path/to/SrvrUI`
to use a different checkout. Without a local checkout, CMake uses Git to
fetch the tested toolkit commit listed below.

CMake needs a matching SDL3 development package, version 3.2 or newer.
If one is already installed, set `-DSDL3_DIR=C:/path/to/SDL3/cmake` on the
configure command. Otherwise the first command in each example uses the
sibling SrvrUI download script to verify and unpack SDL 3.4.12. The build
also recognizes packages already unpacked under the toolkit's `build/deps`.

### Visual Studio

Install Desktop development with C++ and the Windows SDK. The preset targets
Visual Studio 2026 x64. For VS 2022, configure a separate build directory with
`cmake -S . -B build/vs2022 -G "Visual Studio 17 2022" -A x64
-DCMAKE_INSTALL_PREFIX="$PWD/build/vs2022/install"`, then use
`cmake --build build/vs2022 --config Release`, `ctest --test-dir
build/vs2022 -C Release`, and `cmake --install build/vs2022 --config Release`.

```powershell
cmake -DSDL_FLAVOR=VC -P ../SrvrUI/tools/bootstrap-sdl3-windows.cmake
cmake --preset vs
cmake --build --preset vs --parallel 4
ctest --preset vs
cmake --install build/vs --config Release
.\build\vs\install\bin\Help.exe
```

### MSYS2 MinGW64

Put MinGW64 GCC and Ninja on PATH. Use the MinGW SDL package with this compiler.

```powershell
$env:Path = "C:\msys64\mingw64\bin;$env:Path"
cmake -DSDL_FLAVOR=mingw -P ../SrvrUI/tools/bootstrap-sdl3-windows.cmake
cmake --preset mingw
cmake --build --preset mingw --parallel 4
ctest --preset mingw
cmake --install build/mingw --config Release
.\build\mingw\install\bin\Help.exe
```

For a 12-app build excluding System, see the [development guide](development.md).

## What runs on Windows

| Executable | Windows behavior |
| --- | --- |
| Calculator | Basic and scientific expressions, programmer arithmetic and unit conversion use the original desktools models. |
| Clock | Set a 24-hour alarm, record up to five stopwatch laps and run a countdown. These remain active across tab changes while the app is open. |
| Files | Use Icons, List or sortable Details, breadcrumbs and Back/Forward navigation. Select items and copy or move them between folders. Create folders, rename and open items. |
| Find | Search filenames recursively under a selected folder. Press Search again to cancel. |
| Help | Filter topics, read the desktop guide or SrvrOS reference and launch linked apps. |
| Network | Run Windows ping or DNS lookup for one host. Stop a running check or copy its report. |
| Preview | Move the pointer to reveal zoom controls. Use Fit, actual size or zoom, and open an image with Ctrl+O. |
| Profiles | Save, load, import and export named SrvrApps appearance profiles. Windows account management and SrvrOS account or document bundles are outside this format. |
| Settings | Select Silver, Aero or Aqua, accent color and glass level. Other apps reload the shared settings when they regain focus. |
| Sketch | Draw, select, fill, transform and edit layers. Save editable layers as `.srsketch` or export the visible composite to PNG on white. Erasing in a layered project reveals lower layers. |
| System | Inspect processes, memory, interfaces, devices and power. Use Pause to stop updates or F5 to refresh. Open Windows settings for device and network changes. |
| Terminal | Run Windows commands in a persistent `cmd.exe` session. Redirected pipes support line input and scrollback. Programs that need a console or full-screen terminal can behave differently. |
| Text | Edit UTF-8 files, search with Ctrl+F and save with Ctrl+S. Existing BOM and CRLF are preserved. Mixed LF and CRLF lines become CRLF on save. |

Pass a file to Text, Preview or Sketch on the command line, or drop it onto
the window. Files and Find accept folders the same way. The apps store
appearance preferences in the current user's SDL preference directory
under `SrvrUI/SrvrApps`. Windows file pickers and the image codecs are local
to this port. The SrvrOS build continues to use its SDK and services.

Files shows up to 512 items and examines up to 4,096 directory entries.
Find returns up to 512 matches across 50,000 entries, descends up to 32
levels and skips directory reparse points. Cancellation takes effect between
filesystem calls. Text reads files smaller than 1 MiB. Images use SrvrUI's
limits of 4,096 pixels per side and 4,194,304 pixels total.

See the [Files feature guide](files-icon-grid.md) for transfer limits and the
[Sketch roadmap](sketch-roadmap.md) for layer and project workflows.

## Verification

CTest runs both 1× and 2× backing densities through SDL's dummy video driver.
Each executable implements `--smoke <output-folder>`. This opens a hidden
window, uses isolated preferences, exercises the app and saves initial and
compact BMPs. The tests run a local shell echo and a loopback ping. The
following PowerShell example exercises the installed programs with the
Windows video driver. Change `vs` to `mingw` for the other build.

```powershell
$root = "$PWD/build/vs"
$previous = $env:SDL_VIDEO_DRIVER
try {
    $env:SDL_VIDEO_DRIVER = "windows"
    foreach ($file in Get-ChildItem "$root/install/bin/*.exe") {
        $out = "$root/native/$($file.BaseName)"
        $p = Start-Process -FilePath $file.FullName -WindowStyle Hidden -Wait -PassThru `
            -ArgumentList "--smoke `"$out`""
        if ($p.ExitCode) { throw "$($file.Name) failed with exit code $($p.ExitCode)" }
    }
} finally {
    $env:SDL_VIDEO_DRIVER = $previous
}
```

The shared SDL3 code lives under `desktop/`, with Windows services in
`desktop/windows/`. See the [layout review](desktop-layouts.md).
The host owns the SDL window, input dispatch, focus announcements, drawing,
file dialogs, application preferences and shutdown. App-specific code
registers its controls and supplies a `win_spec`. The Help protocol shim
only supplies application identifiers for compiling the shared topics.

### Tested revisions

| Component | Revision |
| --- | --- |
| SrvrApps native sources | `6815962d0b839689aebf8ca01e4bbee2e1c61b05` |
| SrvrUI | `7ddcbd3e60e8e9bd49cfc2d6d2ecaf0fc0a36686` |
| SrvrOS base | `039829b8f1fc5ce793f470d4070350c7680e4b78` |
| Ports | `88f7a4c4529581dbb3387689db179ff8fadd9954` |

On Windows x64, both MSVC 19.51 and MSYS2 MinGW64 GCC 16.2 built the
Release configuration with SDL 3.4.12. Each build passed 26 CTest cases
and 26 installed-program smoke runs using the Windows driver at 1× and 2×.
The tests exercise app interactions and rendering in hidden windows.
This full-suite result included all 13 apps. For subsequent checks excluding
System, see the [desktop layout checkpoint](desktop-layouts.md).
Interactive file pickers, confirmation dialogs and manual screen reader
behavior were outside the automated checks.

The native build used the above SrvrUI revision in `userspace/widgets`.
The image build, widget checks, app checks and desktop host tests passed.
The stock VM test sometimes receives Text window admission before the
document routing reply. Its sequential wait timed out at line 168 despite
both events appearing in the serial log. A temporary harness that required
both events in either order passed the full desktop workflow. No native
application sources or tracked VM tests changed.
