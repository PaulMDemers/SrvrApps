# SrvrApps on Linux and WSLg

Run the following commands from the SrvrApps directory on Ubuntu 26.04.
The Linux build uses a C11 compiler, CMake 3.21 or later, SDL 3.2 or later,
the stb image headers, and the system PTY library. Network's Ping command
uses the distribution's `ping` executable.

```sh
sudo apt install build-essential cmake git libsdl3-dev libstb-dev iputils-ping
cmake --preset linux
cmake --build --preset linux --parallel 4
ctest --preset linux
cmake --install build/linux
./build/linux/install/bin/Help
```

A sibling `../SrvrUI` checkout supplies the toolkit. Override the path with
`-DSRVRUI_SOURCE_DIR=/path/to/SrvrUI`. If there is no sibling checkout the
build fetches SrvrUI `7ddcbd3e60e8e9bd49cfc2d6d2ecaf0fc0a36686`.
For an existing SDL prefix add `-DCMAKE_PREFIX_PATH=/path/to/sdl/install`.
For a local copy of the stb headers add `-DSTB_INCLUDE_DIR=/path/to/stb`
or put `stb_image.h` and `stb_image_write.h` in `build/deps/include/stb/`.

For a 12-app build excluding System, see the [development guide](development.md).

## Running the suite

Keep the 13 binaries together. The Apps menu launches siblings from their
installation directory. For an extracted archive run `./bin/Help`. On WSLg
use `SDL_VIDEO_DRIVER=x11 ./bin/Help` if a Wayland session lacks the text
input protocol required by your SDL version. The system SDL 3.4.2 and X11
combination and a separate SDL 3.4.12 Wayland build were used on this host.

* Files and Find accept an initial folder. Text, Preview and Sketch accept a
  filename. Dragging a local path to these windows works as an alternative.
  The built-in picker supports entering an absolute path and browsing
  directories without an XDG portal or Zenity. On Save, choose a new filename
  in the path field. A missing extension is supplied for typed files.
* Files offers Icons, List and sortable Details, breadcrumbs and Back/Forward.
  Select items to copy or move between folders. Create folders and rename
  without overwriting a destination.
  Find searches names under the chosen directory and skips symlink descent.
  Results are bounded at 512 rows. File access follows the Linux user's
  permissions.
* Text edits UTF-8 documents under 1 MiB. Sketch supports selection, fill and
  editable layers. Save layers in `.srsketch` and export the visible composite
  to PNG on white. Erasing in a layered project reveals lower layers. The image
  tools accept PNG, BMP and JPEG up to 4,096 pixels per side and 4,194,304 total.
* Preview offers Fit, actual size and zoom controls. Clock offers a 24-hour alarm,
  stopwatch laps and a countdown while the app is open.
* Terminal uses a PTY and the interactive shell from `SHELL`, defaulting to
  `/bin/sh`. Use Ctrl+Shift+C and Ctrl+Shift+V for selection copy and paste.
  System reads Linux processes, memory, network interfaces, block devices
  and power information. WSL exposes virtualized hardware and may omit battery data.
* Settings and Profiles store SrvrApps appearance preferences in the user's
  SDL preferences directory. These profiles contain appearance choices only.
  The other apps reload them when they regain focus.

See the [Files feature guide](files-icon-grid.md) for transfer limits and the
[Sketch roadmap](sketch-roadmap.md) for layer and project workflows.

## Native checks

CTest uses SDL's dummy video driver. To check the installed programs on an
actual desktop session, run the following with the appropriate driver.
Each run uses fresh test preferences, a local shell echo and loopback network
checks where applicable. Screenshots go into the supplied output directory.

```sh
set -e
export SDL_VIDEO_DRIVER=x11
for app in build/linux/install/bin/*; do
    for scale in 1 2; do
        "$app" --density "$scale" --smoke "$PWD/build/linux/review/$(basename "$app")-${scale}x"
    done
done
```

The [layout review](desktop-layouts.md) covers the shared UI. The Linux
services live under `desktop/linux/`. The Linux image codecs use Sean Barrett's
[stb libraries](https://github.com/nothings/stb) under their public-domain option.
