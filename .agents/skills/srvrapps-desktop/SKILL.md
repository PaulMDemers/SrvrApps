---
name: srvrapps-desktop
description: Change and verify a native SrvrOS application or desktools role, including app layout, desktop actions, file workflows, and matching OS and toolkit revisions.
---

Use [the Apps development guide](../../../docs/development.md) to locate the
source, executable, focused host tests, and guest smoke. Work in a matched
SrvrOS checkout. The standalone repository supplies the app source and uses
the OS build and test tools.

Keep role-specific behavior in the app. Before changing a generic control,
look in SrvrUI. Before changing transport, file-worker ownership or a desktop
packet, trace the matching SrvrOS contract. Grow cross-repo interface changes
together and record exact revisions.

For UI changes, exercise the real guest entry point and both normal and small
windows. For file actions, check the resulting file or failure state. For
window or job lifetime changes, exercise close and cancellation with work
pending. Publish the app commit before updating the OS pin.
