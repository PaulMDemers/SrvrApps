# Sketch feature roadmap

Focus on the SDL3 desktop app on Windows and Linux. Keep native Sketch behavior compatible where practical and validate shared changes on SrvrOS.

## Desktop foundation

[SDL3 Sketch](../desktop/sketch.c) opens PNG, JPEG and BMP through host helpers and saves PNG. It starts with a white 640 × 480 canvas. Pen, line, outlined box and pan share the color picker and 1–32 pixel brush size. Fit, 100% and zoom controls navigate the canvas. Clear, undo and redo use the shared bitmap history. Each stroke or shape is one transaction, with cancellation restoring its starting image. The desktop requests four history states and the native app requests five. The [bitmap API](https://github.com/PaulMDemers/SrvrUI/blob/main/include/srvros/desk_bitmap.h) stores full image snapshots and limits document size. New edits discard redo. Desktop open asks before discarding dirty work and save marks the saved revision.

[Native Sketch](../desksketch/desksketch.c) uses the same paint controls with a size slider, verified BMP save copies and background image jobs. Preserve its file and lifecycle contracts when changing shared controls.

## Feature comparisons

- [Paint.NET tools](https://www.getpaint.net/doc/latest/ToolsWindow.html) offer color picking and selection. Its [layer workflow](https://www.getpaint.net/doc/latest/WorkingWithLayers.html) adds visibility, ordering and opacity.
- [GIMP paint tools](https://docs.gimp.org/3.0/en/gimp-tools-paint.html) include erasing and brush controls. [GIMP painting](https://docs.gimp.org/3.0/en/gimp-painting.html) demonstrates selection-constrained editing.
- [Krita’s color sampler](https://docs.krita.org/en/reference_manual/tools/color_sampler.html) picks canvas colors and offers temporary keyboard access. Its [selection guide](https://docs.krita.org/en/user_manual/selections.html) explains moving and transforming selected regions.

## Recommended sequence

| Feature | Scope | Reason |
| --- | --- | --- |
| Eyedropper | Small | Map the pointer through the existing image view and update the current color without creating history. |
| Eraser | Small | Reuse the brush stroke with white as the explicit background color. Existing images are flattened onto white. |
| Flood fill | Medium | Add exact-color contiguous fill with checked caller-owned workspace. Commit once and preserve the image on allocation failure. |
| Filled box and ellipse | Medium | Extend shape previews and rasterization, including degenerate and clipped shapes. |
| New dimensions and crop | Medium | Add a desktop size dialog and checked arena replacement. Define history reset and dirty behavior for dimension changes. |
| Rectangular selection and move | Large | Requires selection overlay, pixel buffer, preview, commit/cancel and undo semantics. Begin with an in-app clipboard. |
| Rotate, flip, brightness | Medium | Start with whole-image operations and one undo step. Rotation may change dimensions and require a new arena. |
| Layers | Large | Requires alpha compositing, bounded memory, layer-aware history and a project format to preserve editable layers. PNG remains a flattened export. |

## First milestone (implemented)

The SDL3 app now includes Pick, Eraser and Fill. Pick samples through the SrvrUI image coordinate mapping. Eraser uses the existing pen with white while preserving the foreground color. Fill uses a checked queue of at most one index per pixel, visits four-connected neighbors and commits through the existing bitmap history. A maximum-size fill requires up to 16 MiB of temporary storage. No toolkit or native protocol change was needed.

The smoke checks cover zoomed sampling, eraser undo and redo, bounded fill, region edges, same-color no-ops, insufficient workspace and the compact More menu. See the [desktop layout review](desktop-layouts.md).

## Second milestone (implemented)

**Filled box**, **Ellipse** and **Filled ellipse** preview while dragging and use one history step per shape. The ellipse outline follows the brush size. Escape cancels the preview. Tools that do not fit on the toolbar are available through **More**.

Use **Select** to drag a rectangle. Its dimensions are shown in image pixels, including at different zoom levels. Drag inside the rectangle to move its contents, including overlapping moves. The vacated area becomes white. Escape during a move restores the original pixels and rectangle. Escape after a move clears the outline.

Ctrl+C, Ctrl+X and Ctrl+V use a pixel clipboard local to Sketch. Pasting starts at the top-left of the selection or at the image origin when there is no selection. Pixels outside the canvas are clipped. Move, cut and paste use ordinary bitmap undo and redo. The selection outline keeps its current coordinates when undoing or redoing pixels.

**Crop** asks for confirmation because replacing the canvas resets the fixed-size history. Cancelling keeps the original image. Confirming creates an unsaved document at the selected size.

The [geometry checks](../desktop/sketch_geometry_test.h) cover previews, move cancellation, overlapping regions, clipboard shortcuts, undo and redo, zoom and both crop-dialog outcomes.

## Third milestone (implemented)

Choose **File → New** or press Ctrl+N for a white canvas. Enter dimensions or swap width and height. Each dimension must be between 1 and 4096 pixels, with at most 4,194,304 pixels in total. Sketch checks the size before asking whether to discard unsaved changes. Cancelling keeps the current drawing.

**Image** groups Crop, Rotate left, Rotate right, Flip horizontal, Flip vertical and Brightness. Rotations are 90° turns. Rotate, flip and brightness affect the whole canvas even when a selection is active. Brightness previews the image with a signed offset added to every RGB channel. Apply commits one edit, while Cancel and Escape restore the original pixels.

Undo with Ctrl+Z. Redo with Ctrl+Y or Ctrl+Shift+Z. A 90° rotation keeps the pixel count constant, so Sketch can record dimensions alongside the bitmap revisions and undo a non-square rotation without resetting history. This also works on a solid-color image whose pixel bytes do not change. A dimension change clears the selection. Crop still replaces the bitmap and asks before clearing history.

The [new-canvas checks](../desktop/sketch_new_test.h) exercise text entry, validation, swapping dimensions and discard confirmation. The [transform checks](../desktop/sketch_transform_test.h) cover pixel positions, rotation through the Image menu, undo after the oldest revision is evicted, and applying or cancelling brightness.

## Fourth milestone (implemented)

Open **Layers** with F7. Select a row to edit that layer. **Add** inserts a transparent layer above the selection. **Manage** offers Rename (F2), Duplicate, Move up, Move down and Delete. Use Hide or Show and the opacity slider to control the composite. The [panel](../desktop/sketch_panel.h) lists up to eight layers, topmost first. Thumbnails use a checkerboard for transparency.

Opening the panel alone keeps the flat PNG workflow. Changing a layer starts an editable project. **Save** (Ctrl+S) writes a `.srsketch` project with layer names, pixels, order, visibility, opacity and active layer. **File → Export PNG** composites visible layers onto white and leaves unsaved project changes pending. Open a project from Sketch or Files to continue editing. The [version 1 format](../desktop/sketch_project.h) stores uncompressed pixels. Project saves replace the target only after writing a separate file successfully.

Drawing, clearing, brightness and selection edits affect the active layer. Erasing uncovers lower layers. Hidden or zero-opacity layers block painting. Pick samples the composite. Rotate, flip and crop affect all layers. Crop still asks before resetting history. The [layer model](../desktop/sketch_layers.h) keeps four states including the current one and shares unchanged pixel buffers. The first layer operation retains recent flat edits of the same canvas dimensions within that limit. Undo history stays in memory.

The [panel checks](../desktop/sketch_layer_ui_test.h) cover editing, compositing, history, reopening a project and comparing a blended pixel in the exported image. The [format checks](../desktop/sketch_project_test.h) exercise round trips, truncation and invalid input.

Defer pressure brushes, advanced filters and plugins until a concrete workflow warrants their input and storage costs.
