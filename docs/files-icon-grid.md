# Files icon grid plan

## Goal and existing behavior

Files on Windows and Linux now opens in Icons view. List remains available for compact browsing and keyboard users. Details adds sortable metadata. All three views support multi-selection, in-window drag and drop, and a window-local file clipboard.

The primary target is the standalone SDL3 Files application on Windows and Linux. Its entry is `desktop/files.c`, which selects `desktop/files_common.h` or `desktop/linux/files_common.h`. Files shares one browser implementation across both hosts, using a collection view for all layouts. The platform list still tracks the current item for activation, rename and incremental name search. Find keeps its separate list layout in `desktop/files_layout.h`. Windows enumerates with FindFirstFileW and renames with MoveFileW. Linux uses opendir, readdir and lstat. Both support folder creation and opening and cap displayed entries at 512. Linux already uses renameat2 with RENAME_NOREPLACE. Preserve that collision protection and its existing conflict smoke coverage.

Native SrvrOS Files also opens in Icons view. [Files](../desktools/files_app.c)
and its [collection view](../desktools/files_grid.h) share the desktop tile
renderer, with a compact List and a sortable Details table. Ctrl+1, Ctrl+2
and Ctrl+3 switch views. Find filters the current directory page on Enter
or Refresh. Click a parent in the path to visit it, or use Ctrl+L to edit.
The last 24 locations retain their selection, scroll position and filter.
The native file worker handles paging, identity checks, individual transfers
up to 16 MiB and restrictions on changing nonempty folders. Use Ctrl+Space
to mark files for a desktop drop. More opens the native file actions.

The sibling SrvrUI already provides `include/srvros/desk_collection.h` and `desk_collection_view.h`. The collection accepts caller-owned visible slots and selection IDs, fixed-height rows and columns, model callbacks, hit testing, scrolling, keyboard input and selection. Register the view with DESK_CONTROL_COLLECTION through desk_ui_add. Supply a draw callback for file tiles and reconfigure on resize. Size slot storage for partially visible rows and call desk_collection_refresh after model changes. IDs must be unique and stable across sorting. The view multiple setting toggles selection on taps. The collection key handler moves focus with arrows, Home, End and Page keys. Add app handling for conventional Ctrl and Shift ranges and Ctrl+A, as the view key handler returns early for Ctrl, Meta and Alt.

The existing `desk_gesture.h` provides begin, move, end, cancel and keyboard reveal or refresh. Its flags describe tap, scrolling, horizontal reveal and refresh, with capture after direction resolution. It does not provide a file-transfer protocol or drop targets. The UI router owns pointer capture through desk_ui_pointer and desk_ui_captured. The carousel has its own drag behavior for paging. Implement Files drag intent and target tracking at the app level or extend routing only if the existing capture contract cannot support it. Check SDL event delivery and cancellation before choosing the integration.

## Reference behavior

Windows Explorer offers icon sizes and Details, navigation pane, keyboard selection and activation, and context actions. [Microsoft File Explorer](https://support.microsoft.com/en-us/windows/experience/fileexplorer/file-explorer-in-windows) and [keyboard navigation](https://support.microsoft.com/en-us/accessibility/windows/use-a-screen-reader-to-explore-and-navigate-file-explorer-in-windows) describe these patterns.

Finder offers Icon, List, Column and Gallery views, with adjustable icon size and spacing and optional per-folder preferences. Its [view options](https://support.apple.com/guide/mac-help/change-folders-displayed-finder-mac-mchldaafb302/mac) and [organization guide](https://support.apple.com/guide/mac-help/organize-your-files-in-the-finder-mchle9f0a1b2/mac) support retaining multiple views and showing folders first.

GNOME Files documents grid and list sorting, path navigation, and copying or moving through drag and drop or keyboard. [Sorting](https://help.gnome.org/gnome-help/files-sort.html), [browsing](https://help.gnome.org/gnome-help/files-browse.html), [copy and move](https://help.gnome.org/gnome-help/files-copy.html). KDE Dolphin documents icon, compact and details modes, rectangular selection, modifier selection and folder drop targets. [Dolphin view](https://docs.kde.org/stable_kf6/en/dolphin/dolphin/dolphin-view.html). Its [settings](https://docs.kde.org/stable_kf6/en/dolphin/dolphin/configuring-dolphin.html) describe optional hover navigation during dragging. Start with the common grid and explicit operations. Defer hover navigation and cross-window dragging.

## Phase 1 — Browse in a grid (implemented)

The shared [browser](../desktop/files.c) lays out [tiles](../desktools/files_tiles.h) by available width. Two-line names wrap at word boundaries where possible. The selected name appears in the status line. Folders sort first and each sorted entry points back to its original platform path. A listing change rebuilds the grid and restores selection by name within that directory.

Icons and List share activation, filter and rename behavior. Back and Forward keep up to 24 locations with selection, filter and scroll state. Press Alt+Left or Alt+Right to travel through history and F5 to reload. Refresh reports incomplete or capped results. The 512-entry limit remains.

The smoke checks exercise selection across views, real folder creation and rename or collision handling on a temporary directory, double-click and keyboard navigation, scrolling, history and filtering. See the [desktop layout review](desktop-layouts.md).

## Phase 2 — Selection and actions (implemented)

Click to select and double-click or press Enter to open an item. Hold Ctrl to toggle individual items or Shift to extend the selection. Drag from blank space or a tile gutter to select a rectangle. Ctrl+A selects the loaded entries. Ctrl+Arrow moves focus and Ctrl+Space toggles the focused item. Escape clears the selection. Switching views and refreshing the same folder preserve selected names that are still visible. Folder history restores one current item.

Right-click or choose **More** for commands. F2 fills the name field for **Rename**. Copy, cut and paste use Ctrl+C, Ctrl+X and Ctrl+V within this window. Text fields retain their editing shortcuts. To transfer between folders, copy or cut a selection, navigate and paste. A cut leaves the originals in place until the move runs.

## Phase 3 — Drag and drop (implemented within one window)

Drag a selection onto a folder, then choose **Copy here**, **Move here** or **Cancel**. The count follows the pointer. The folder outline indicates a candidate destination. Holding the pointer near the top or bottom scrolls the view. Dropping on blank space has no effect. Escape cancels a drag or requests cancellation of the current job.

[Transfers](../desktop/files_transfer.h) run on a [worker](../desktop/files_job.h) that rechecks source and destination identities. The worker stops on the first failure and reports the number of completed items. Existing destinations are never replaced. Moves stay on one filesystem. Linux normally uses [renameat2 with RENAME_NOREPLACE](https://man7.org/linux/man-pages/man2/rename.2.html). On filesystems such as this WSL host’s Windows mount that reject the flag, Files can move a regular file by creating a [hard link](https://man7.org/linux/man-pages/man2/link.2.html) and verifying both file identities before removing the old name. This fallback is non-atomic and can leave both names after an interruption. Folder moves require safe rename support. Cross-volume moves, Windows UNC paths and cross-window drops are outside this implementation. For a transfer between volumes use Copy. Recursive copies stop at the first error, limit recursion to 16 levels and reject symbolic links and Windows reparse points. Copies transfer file contents, without promising preservation of extended metadata. A folder rename moves its contents as a unit.

Cancellation leaves completed entries in place. An interrupted directory copy can leave a partial tree. Closing the window requests cancellation and joins the worker. The app offers no transfer undo or automatic deletion of the source after a copy.

## Phase 4 — Details and sorting (implemented)

Select **Details** to see Name, Type, Size and Modified. The modified column uses local time and shows the date alone in narrow windows. File sizes use binary units. A dash means a size or timestamp is unavailable. Files does not scan folder contents to calculate total sizes. Type labels use the entry kind and filename extension.

Click a heading or use **Sort** in Details. Name and Type start in ascending order. Size starts with the largest files and Modified starts with the newest entries. Choose the same heading again to reverse its order. In any view, **More → Sort by** and the right-click menu offer all four fields and both directions. Folders always come first. Ties use filenames.

The [metadata helpers](../desktop/files_metadata.h) use values from each platform's existing directory scan. The [Details view](../desktop/files_details.h) sorts the loaded entries in memory, preserving the selected files, keyboard focus and range anchor by enumeration ID. The order applies across views, refreshes and folders in this window. No preferences are written. The 512-entry display limit still applies.

The [interaction checks](../desktop/files_details_test.h) use real files of different sizes and verify the target of a drag after sorting. Separate [metadata checks](../desktop/files_metadata_test.h) cover ties, large values, missing dates and unknown sizes.

## Phase 5 — Folder paths and ancestor drops (implemented)

Click a folder in the path above Icons, List or Details to go there. **Edit** or Ctrl+L selects the full path. Enter a relative folder such as `..` or an absolute folder path, then press Enter or click **Go**. Escape cancels. A missing path or a file leaves the editor open so you can correct it. Successful navigation uses the existing Back and Forward history.

The [path row](../desktop/files_navigation.h) keeps the current folder and its parent visible in compact windows. Long labels can be shortened without changing their destinations. Drag a selection onto an outlined ancestor, then choose **Copy here**, **Move here** or **Cancel**. The existing transfer rules apply. Dropping on the current folder does nothing. Opening a `.srsketch` file launches Sketch.

The [navigation checks](../desktop/files_navigation_test.h) cover relative and absolute paths, invalid input, cancellation, history, compact layout, ancestor clicks and copying a real file into its parent.

## Acceptance evidence

Test cell boundaries, empty and narrow windows, resize and scroll, long names, mixed folders and files, modifier ranges, keyboard navigation, view switching, history restoration and the SDL 512-entry limit. Test page boundaries for native adoption. Test actual file contents and source existence after copy and move, collisions, invalid names, permissions, read-only media, removal and cancellation, including partial failure. Exercise drag cancellation, invalid targets and close during a pending job. Run standalone CTest and affected Windows and Linux adapter checks, and inspect SDL windows at normal and small sizes on both hosts. For native changes run matched OS host checks and Files guest smoke on a disposable disk. Record exact Apps, UI and OS revisions and host results.
