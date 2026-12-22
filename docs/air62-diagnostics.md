# Desktop Diagnostics

The Air6,2 USB Home menu starts the bundled System executable with
`--air62-checks`. The diagnostic window is independent of the System
sensor table. Closing it never writes a report. **Save** creates a new
`Air62-<pid>-<ticks>.txt` snapshot in Home. The window accepts P, F, K
(pass, fail, skip), Left (back) and S (save). A partial save retains
pending questions. Only a successful sync and media verification of
the renamed file display a verified filename. A failed save may leave
a partial .tmp file or an unconfirmed destination for inspection.

The numbered grid responds to both scroll axes. The redraw step animates
the field at up to ten frames per second. Temperature and fan readings
expire after three seconds. Battery readings use the same freshness rules
as the desktop. The cycle counter records AC, battery, then AC again.
Measurements do not certify sound, input feel, display quality or safe
controller retirement. The app never starts an SSD probe or writes to
the SSD. The monitor retains sole ownership of exit and recovery.

Run `tools/host-env.sh python3 -B tools/air62_home_smoke.py --diagnostics`
from the matching OS tree after building the Home image. The integration
used SrvrOS main 4ec9163fe plus the Air6,2 menu change, SrvrUI 4c05fc0,
and SrvrPorts d1868d1. Q35 passed menu launch, regular and tiled windows,
two distinct reports, close during desktop exit and USB unmount.
