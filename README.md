# SrvrApps

This repository contains the native desktop applications Clock, Find Files,
Help, Network Utility, Profiles, Sketch, Terminal, the standard desktop tools (including
Files, Text, Settings, System and Calculator), and Preview. The desktop shell,
services, client runtime, operating system and command-line programs remain in
SrvrOS; shared widgets live in SrvrUI.

## Windows and Linux

Build all 13 desktop programs with [Visual Studio or MinGW64](docs/windows.md)
or [Linux and WSLg](docs/linux.md). Both hosts use SrvrUI and SDL3. For a build
excluding System, see the [development guide](docs/development.md).
Start Help in the installed `bin` directory. Press F10 for menus or choose
**Apps** to launch another installed tool. Text and Sketch have toolstrips that
adapt to the available width. Preview has auto-hiding bottom controls.

See the [desktop layout review](docs/desktop-layouts.md) for the control
changes and automated checks. The [Sketch feature roadmap](docs/sketch-roadmap.md)
and [Files icon grid plan](docs/files-icon-grid.md) track the first desktop
milestones and proposed follow-up work.

## SrvrOS

The native applications are built in the SrvrOS source tree against its userspace
SDK, desktop runtime, shared interfaces and SrvrUI. From the SrvrOS root, use
`tools/host-env.sh make -j2 all` to build the system and `make test-desktop`
for host desktop tests. See `docs/native-desktop.md` and
`docs/desktop-application-lifecycle.md` in SrvrOS for integration and lifecycle
verification. Application executable and installed names do not follow the
source directory layout.

## Development

Use [AGENTS.md](AGENTS.md) for ownership and the [development guide](docs/development.md)
for setup, focused tests, and a guest smoke. The
[desktop application skill](.agents/skills/srvrapps-desktop/SKILL.md) covers the
same workflow for agents.


This repository is pinned at `userspace/apps/` by
[SrvrOS](https://github.com/PaulMDemers/SrvrOS). Clone the OS recursively, create
a branch inside this submodule, and build from the OS root. On Apple Silicon
use `sh tools/macos/build.sh -j2 all`. Shared widgets come from SrvrUI at
`userspace/widgets/`; apps should extend shared controls there. Commit and push
application changes before updating the OS gitlink. Cross-repository ABI changes
need a matched OS/UI/app revision set and combined tests.

The initial import preserves application bytes from SrvrOS `74d38d59`; earlier
application history remains in that repository under `userspace/desk*`. The
extraction commit groups those files without changing executable names.


Appearance comes from each window's authoritative preference snapshot. Resolve
`desk_app_theme()` when drawing main windows and owned dialogs; preserve content
colors and existing document-size layout. Do not relayout or cancel capture for
an appearance-only update. Settings starts with actual toolkit previews for
Silver, Aero and Aqua; style, accent and glass use the same authoritative
preference acknowledgment and persistence path. Use the desktop protocol and
theme resolver from the matched SrvrOS and SrvrUI revisions. See the
[desktop theme contract](https://github.com/PaulMDemers/SrvrOS/blob/main/docs/desktop-theme.md).
