<p align="center">
  <img src="resources/icons/app.svg" width="96" alt="Tintarella logo">
</p>

<h1 align="center">Tintarella</h1>

<p align="center">A raster notebook for graphics tablets: infinite canvas, layers and pen pressure.</p>

<p align="center"><a href="README.es.md">Leer en español</a></p>

<p align="center"><img src="docs/screenshots/hero.gif" width="800" alt="Writing in Tintarella with a pen"></p>

I study with a Wacom tablet on Linux and kept missing Leonardo, a Windows notebook app whose workflow I liked. Nothing on Linux felt comfortable with a pen, so I built the notebook I wanted: big buttons you can hit without aiming, smooth strokes, and a page that never runs out. I use it every day for notes and exercises.

## Features

### Brush with pressure and smoothing

Pressure changes the stroke width. Smoothing is on by default. It filters out hand tremor but never trails more than a few pixels behind the pen, so letters keep their shape when you write fast, and points are joined with curves instead of straight segments. Hold Shift for a straight line that snaps to 45° steps. Tap the active tool again to open its options (size, smoothing, pressure sensitivity), which are remembered between sessions.

<img src="docs/screenshots/smoothing.gif" width="700" alt="Brush options and smoothing">

### Shapes, fill bucket and colors

Shapes covers lines, rectangles, ellipses, arrows and axes with a scale (choose the range and step of each axis and an optional grid), outlined or filled; Shift gives squares, circles and 15° angles. A new shape keeps its handles until you confirm it, so you can resize or move it first. The bucket fills closed areas with an adjustable tolerance. If the area has a gap it tells you instead of flooding the page, and the fill goes under your lines so their edges stay smooth.

The color picker has a hue ring with a saturation/value square, HSV, RGB and hex input, and six quick colors. You keep a primary and a secondary color (X swaps them) and the eyedropper writes into whichever is active.

<img src="docs/screenshots/colors.gif" width="700" alt="Drawing shapes, filling them and choosing colors">

### Selection, transform, pasting and layers

Select with a rectangle, a lasso or the magic wand (one tap selects a whole drawn object). Hold Shift to add to the selection and Alt to subtract from it. Edit > Flip (and the flip buttons that appear while transforming) mirrors the selection horizontally or vertically. While something is selected, painting only happens inside it, and Ctrl+T lets you move, scale or rotate just that part (grab just outside a corner to rotate). Selections are part of the undo history.

Ctrl+V pastes an image from the clipboard as a floating object you can place and resize before committing it. I use it to copy an exercise from a PDF and solve it right beside it. Pasted images land on their own layer; layers show a thumbnail and can be added, deleted, renamed, hidden, duplicated, reordered, locked, faded with an opacity slider and merged (with the one below, or all the selected ones).

<img src="docs/screenshots/transform.gif" width="700" alt="Lasso selection, transform, pasting an image and layers">

### Text

The Text tool (T) puts each text on its own text layer. Tap a text again to change what it says, its font, size or color, or drag it to move it. Text layers are saved as text in the `.tnt` file; if you paint on one, Tintarella first asks to turn it into pixels.

### And also

- Infinite canvas with plain, dotted, grid or ruled paper, zoom from 5% to 3200%
- Mirror mode: the brush and eraser repeat your strokes across a vertical and/or horizontal axis you can drag, handy for symmetric drawings
- An eyedropper with a magnifier that shows the exact color before you pick it
- Light and dark themes, or follow the system
- Built-in updater: checks GitHub for a new release (once a day, can be turned off in About) and replaces itself
- English and Spanish interface
- Its own `.tnt` format, saved atomically, with its own file icon and an Open recent menu, plus PNG and PDF export

## Shortcuts

| Key | Action |
| --- | --- |
| Space (hold) | Pan |
| Ctrl + Space, drag | Zoom |
| Shift | Straight line / constrain shape |
| B, E | Brush, eraser |
| G, U | Fill bucket, shapes |
| T | Text |
| I | Eyedropper (goes back to the previous tool) |
| M, L, W | Rectangle select, lasso, magic wand |
| X | Swap primary and secondary color |
| Ctrl+T | Transform layer or selection |
| Ctrl+V | Paste image |
| Ctrl+Z, Ctrl+Shift+Z | Undo, redo |

Ctrl+A selects everything on the layer, Ctrl+D deselects, Enter and Esc confirm or cancel a floating image, and Ctrl+Shift+E exports a PNG and Ctrl+Shift+P a PDF (only the selection, if there is one). The right mouse button picks a color.

## Building

You need a C++20 compiler, CMake 3.21 and Qt 6 (Widgets, Svg and Network). On Ubuntu or Debian:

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

Each layer is a sparse map of 256×256 tiles, created only where you draw, which is what makes the canvas infinite without eating memory. Undo stores copies of the tiles a stroke touched and swaps them back. The brush stamps pressure-sized dabs along the path, smoothing is a filter measured in distance rather than time (so lag stays bounded at any speed), and the smoothed points are joined with centripetal Catmull-Rom curves. Files are saved through `QSaveFile`, so a crash mid-save leaves the old file intact.

## Roadmap

- Move a selection's outline without its pixels
- OpenGL rendering and HiDPI support
- Builds for more platforms (the Releases page ships Linux, Windows and macOS packages)

Bug reports and pull requests are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).

## License

MIT. See [LICENSE](LICENSE).
