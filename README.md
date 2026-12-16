# TinyMage 1.1

A tiny native image viewer for macOS and Windows: open a picture and step through its folder with the arrow keys.
Click **Edit** to crop, resize, adjust tones or save a smaller copy. No library, account or network.

![TinyMage viewing a photo](docs/screenshots/viewer.png)

![TinyMage with the editor open](docs/screenshots/editor.png)

## Download

Get the latest build from [Releases](https://github.com/ambarishsengupta/tinymage/releases/latest).

- **Mac** — Download `TinyMage-mac.zip`, unzip it and open `TinyMage.app`. Needs Apple silicon and macOS 12 or later.
- **Windows** — Download and run `TinyMage.exe`. Needs x64 Windows 10 or 11. It is a standalone executable.

The Mac app is ad hoc signed and has no Apple notarization. The Windows build is unsigned. On first launch macOS may block the app: open **System Settings › Privacy & Security** and choose **Open Anyway**. On Windows, SmartScreen may warn: choose **More info › Run anyway**.

## Browse and zoom

Open an image in TinyMage from Finder or Explorer, the Open dialog, or drag and drop. Press **←** or **→** to move through the same folder, or click the toolbar arrows. Home and End jump to the first and last images. The list wraps and follows natural filename order, so 2 comes before 10. It does not use a custom sort selected in Finder or Explorer.

The first navigation request reads filenames in the containing folder. It skips subfolders, dotfiles, non-image extensions and files that fail to decode. The position indicator updates as unreadable files are discovered. macOS may ask for folder access on the first request in a protected location. You can still view the original file without browsing. TinyMage leaves file associations unchanged.

- Press **−** or **+** to zoom. The center button reports zoom relative to Fit, from 10% to 3200%. Click it or press **0** to fit.
- Use the mouse wheel or pinch on Mac to zoom around the pointer. Double-click a fitted image to zoom into that spot. Double-click again to fit.
- Drag to pan when zoomed in. Mac trackpads also support two-finger panning.
- Right-click for viewing, editing and save commands, or to reveal the original in Finder or Explorer.

## Edit

- Click **Edit** to show the controls. **Done** hides the panel and keeps the edits in memory.
- **Double-click a slider** to reset only that adjustment. JPEG quality returns to 85%. When a slider has keyboard focus, use the arrows to adjust by one, Shift + arrow to adjust by ten, and Delete or Backspace to reset.
- **Hold Space** with the photo focused to see the original colors at the same crop and zoom. Release to restore the adjustments.
- Choose **Crop**, then drag a rectangle or move its handles. Arrow keys move the selection by one pixel, or ten with Shift. Return applies the crop and Escape cancels. Applying a new crop resets the output dimensions to the cropped size.
- Enter a width or height in pixels. The other dimension follows the aspect ratio. Size fields and sliders keep their normal keyboard controls while focused.
- Use **JPEG** and lower **Quality** for a smaller file. JPEG places transparent areas on white. Choose **PNG** to keep transparency.
- **Save Copy** writes a separate file. **Reset all** restores the original view and settings. Undo and redo work for adjustments, resizing, cropping, format, quality and resetting. History holds up to 64 settings snapshots for the current photo, with one step per slider drag.

### Keyboard shortcuts

Use Command on Mac or Ctrl on Windows with the following keys.

| Keys | Action |
| --- | --- |
| O / S | Open / Save Copy |
| E / K | Toggle editor / start or apply crop |
| Z / Shift + Z | Undo / redo (Ctrl + Y also works on Windows) |
| R / Shift + R | Reset all / show original in Finder or Explorer |
| [ / ] | Previous / next image |
| + / − / 0 | Zoom in / zoom out / fit |

## Format and memory limits

The Mac viewer uses Image I/O and a native SVG fallback. It also opens compressed SVGZ files up to 16 MiB after decompression. Windows uses Windows Imaging Component and includes a WebP decoder for machines without a WebP codec. Both read common formats such as JPEG, PNG, GIF, BMP, TIFF and WebP. HEIC, AVIF, camera RAW and other formats depend on OS version and installed codecs. Only the first frame or page is shown. Exports are JPEG and PNG, and do not preserve source metadata or animation.

Viewing uses a reduced preview limited to approximately four million pixels. Zoom enlarges this preview. Saving reads the source again, so keep it available. Full-resolution exports can use substantially more memory. Output is limited to 100 megapixels and 65,535 pixels per side. The Mac also limits intermediate export decoding to 100 megapixels.

## Build and test

The Mac build requires Apple's command line tools. Run the following from the project root.

```sh
make mac
make test
```

To test the Windows WebP decoder on the Mac, install the Homebrew webp formula and run `make test-webp`. The formula is only a test dependency. To exercise the Mac window, editor and preview with the generated 24 MP test JPEG, run these commands.

```sh
make test harness
TM_NOCAP=1 build/Smoke.app/Contents/MacOS/TinyMage build/photo.jpg
```

To test the document-open event and simulated keyboard and mouse interactions, run the following with the Homebrew webp formula installed. This uses generated images in a temporary folder and a separate test bundle identifier.

```sh
make ux-fixtures
build/test-launch
```

The harness reports elapsed time from entry to main, physical footprint, peak physical footprint and resident size. Omit `TM_NOCAP` to capture only the test app's views under `build/`.

### Cross-compile for Windows

Use Zig 0.13.0, LLVM's llvm-rc and the upstream libwebp 1.6.0 source archive. With zig and llvm-rc on PATH, run the following on macOS.

```sh
mkdir -p build
curl -fL https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz -o build/libwebp.tar.gz
echo 'e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564  build/libwebp.tar.gz' | shasum -a 256 -c - &&
tar -xzf build/libwebp.tar.gz -C build &&
make windows
```

Set `ZIG`, `RC` or `WEBP` to override the compiler, resource compiler or extracted source path. The Windows executable embeds the libwebp decoder, demuxer and license. See [WebP license and patents](windows/WebP-LICENSE.txt).

### Local verification

The Mac test build passed a Launch Services document-open test on Apple silicon with macOS 27.0.1. In a warm instrumented run with a generated 6000 × 4000 JPEG, the app reached the window in 110 ms and set the preview in 173 ms from main. This excludes OS process startup and first-run security checks.

| State | Physical footprint | Resident size |
| --- | ---: | ---: |
| Empty window, separate launch | 22 MiB | 88 MiB |
| Viewing the JPEG | 52.5 MiB | 145 MiB |
| After a brightness change | 62.7 MiB | 209 MiB |

Peak physical footprint was 107 MiB during this single-image viewing and editing test. Memory footprints can differ during rapid navigation or full-resolution export. Export was measured separately for correctness only. The Windows build was cross-compiled and inspected, and its WebP fallback and shared editing code passed host tests. The Windows GUI and WIC code still need a run on Windows.

## License

TinyMage is released under the [GNU General Public License v3.0](LICENSE). The libwebp decoder embedded in the Windows build keeps its own BSD license, in [windows/WebP-LICENSE.txt](windows/WebP-LICENSE.txt).
