<p align="center">
  <img src="resources/icons/app.svg" width="96" alt="Tintarella logo">
</p>

<h1 align="center">Tintarella</h1>

<p align="center">A raster notebook for graphics tablets: infinite canvas, layers and pen pressure.</p>

<p align="center"><a href="README.es.md">Leer en español</a></p>

<!-- GIF 1: docs/screenshots/hero.gif (see docs/screenshots/LEEME.md) -->
<!-- <p align="center"><img src="docs/screenshots/hero.gif" width="800" alt="Writing in Tintarella with a pen"></p> -->

I study with a Wacom tablet on Linux and kept missing Leonardo, a Windows notebook app whose workflow I liked. Nothing on Linux felt comfortable with a pen, so I built the notebook I wanted: big buttons you can hit without aiming, smooth strokes, and a page that never runs out. I use it every day for notes and exercises.

## Features

### Brush with pressure and smoothing

Pressure changes the stroke width. Smoothing is on by default: the brush trails the pen slightly, so handwriting comes out clean even when you write fast. Hold Shift for a straight line that snaps to 15° steps. Tap the active tool again to open its options (size, smoothing), which are remembered between sessions.

<!-- GIF 2: docs/screenshots/brush.gif -->
<!-- <img src="docs/screenshots/brush.gif" width="700" alt="Brush options and smoothing"> -->

### Fill bucket and shapes

The bucket fills closed areas with an adjustable tolerance. If the area has a gap, it tells you instead of flooding the page, and the fill goes under your lines so their edges stay smooth. Shapes covers lines, rectangles, ellipses and arrows, outlined or filled; Shift gives squares, circles and 15° angles.

<!-- GIF 3: docs/screenshots/fill-shapes.gif -->
<!-- <img src="docs/screenshots/fill-shapes.gif" width="700" alt="Drawing shapes and filling them"> -->

### Selection and free transform

Select with a rectangle or a lasso. While something is selected, painting only happens inside it, and Ctrl+T lets you move, scale or rotate just that part (grab just outside a corner to rotate). Selections are part of the undo history.

<!-- GIF 4: docs/screenshots/transform.gif -->
<!-- <img src="docs/screenshots/transform.gif" width="700" alt="Lasso selection, move, scale and rotate"> -->

### Paste the problem next to your work

Ctrl+V pastes an image from the clipboard as a floating object you can place and resize before committing it. I use it to copy the exercise from a PDF and solve it right beside it.

<!-- GIF 5: docs/screenshots/paste.gif -->
<!-- <img src="docs/screenshots/paste.gif" width="700" alt="Pasting an exercise from a PDF"> -->

### Color picker

A hue ring with a saturation/value square, plus HSV, RGB and hex input and six quick colors. You keep a primary and a secondary color (X swaps them) and the eyedropper writes into whichever is active.

<!-- GIF 6: docs/screenshots/color.gif -->
<!-- <img src="docs/screenshots/color.gif" width="700" alt="Choosing a color"> -->

### And also

- Infinite canvas with plain, dotted, grid or ruled paper, zoom from 5% to 3200%
- Layers you can add, delete, rename and hide (adding and deleting can be undone)
- Light and dark themes, or follow the system
- English and Spanish interface
- Its own `.tnt` format, saved atomically, plus PNG export

<!-- Static image: docs/screenshots/themes.png -->
<!-- <img src="docs/screenshots/themes.png" width="800" alt="Light and dark themes"> -->

## Shortcuts

| Key | Action |
| --- | --- |
| Space (hold) | Pan |
| Ctrl + Space, drag | Zoom |
| Shift | Straight line / constrain shape |
| B, E | Brush, eraser |
| G, U | Fill bucket, shapes |
| I | Eyedropper (goes back to the previous tool) |
| M, L | Rectangle select, lasso |
| X | Swap primary and secondary color |
| Ctrl+T | Transform layer or selection |
| Ctrl+V | Paste image |
| Ctrl+Z, Ctrl+Shift+Z | Undo, redo |

Ctrl+A selects everything on the layer, Ctrl+D deselects, Enter and Esc confirm or cancel a floating image, and Ctrl+Shift+E exports a PNG. The right mouse button picks a color.

## Building

You need a C++20 compiler, CMake 3.21 and Qt 6 (Widgets and Svg). On Ubuntu or Debian:

```bash
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev libgl-dev
```

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j
./build/tintarella
```

To install it for your user, with a launcher entry and icon:

```bash
cmake --install build --prefix ~/.local
```

## Tablet notes

I develop and test on Ubuntu 24.04 with X11 and a Wacom Intuos Draw (CTL-490). That is the only setup I can vouch for. It is plain Qt, so it should build on Windows and macOS, but I haven't tried.

If Ctrl+Space doesn't zoom, your input method (IBus, for example) is probably using that shortcut. You can change it in the input method settings.

## How it works

Each layer is a sparse map of 256×256 tiles, created only where you draw, which is what makes the canvas infinite without eating memory. Undo stores copies of the tiles a stroke touched and swaps them back. The brush stamps pressure-sized dabs along the path, and smoothing is an exponential filter that runs at 250 Hz, so the brush keeps catching up with the pen even when it stops moving. Files are saved through `QSaveFile`, so a crash mid-save leaves the old file intact.

## Roadmap

- Add to and subtract from a selection with Shift and Alt
- Move a selection's outline without its pixels
- PDF export
- OpenGL rendering and HiDPI support

Bug reports and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT. See [LICENSE](LICENSE).
