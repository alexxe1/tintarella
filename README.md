# Tintarella

*Leer en español: [README.es.md](README.es.md)*

Tintarella is a raster notebook for taking notes and working through exercises with a graphics tablet. It has an infinite canvas, layers and pen pressure, and the interface is built for a stylus: every button is big enough to hit without aiming.

I wrote it because I study with a Wacom on Linux and kept missing Leonardo, a Windows notebook app whose workflow I liked. Nothing on Linux felt comfortable with a pen, so I made the one I wanted. It is a young project and I use it every day, so expect rough edges.

<!-- Screenshots: put the images in docs/screenshots/ and uncomment.
![Main window](docs/screenshots/main.png)
![Tool options](docs/screenshots/options.png)
![Dark theme](docs/screenshots/dark.png)
-->

## What it does

**Canvas.** It has no edges. Pan, zoom from 5% to 3200%, and pick a plain, dotted, grid or ruled background. Only the areas you draw on use memory.

**Brush and eraser.** Pressure changes the stroke width. Smoothing is on by default: the brush trails the pen slightly, which gives cleaner lines when you write fast. Hold Shift for a straight line that snaps to 15° steps. Size and smoothing are in the options panel that opens when you tap the active tool again.

**Fill bucket.** Fills the closed area under the pen, with an adjustable tolerance. If the area has a gap, it tells you instead of flooding the whole page. The fill goes under your strokes so line edges stay smooth.

**Shapes.** Line, rectangle, ellipse and arrow, outlined or filled. Shift gives you squares and circles, and 15° angles for lines and arrows.

**Layers.** Add, delete, rename, show or hide. Deleting and adding layers can be undone.

**Selection.** Rectangle and lasso. While something is selected, the brush, eraser and fill only work inside it. You can copy, cut, delete, or transform just the selected part. Ctrl+A selects everything on the current layer. Selections are part of the undo history.

**Free transform.** Paste an image or press Ctrl+T on a layer to move it, scale it from the corners, or rotate it by grabbing just outside a corner (Shift rotates in 15° steps). It stays editable until you confirm with Enter, the check button, or by tapping outside it.

**Pasting.** Ctrl+V pastes an image from the clipboard, which is handy for copying the problem statement from a PDF next to your work.

**Color picker.** A hue ring with a saturation/value square, plus HSV, RGB and hex entry and six quick colors. You have a primary and a secondary color (X swaps them), and the eyedropper writes into whichever is active.

**Themes and languages.** Light, dark, or follow the system. English and Spanish.

**Preferences.** Brush size, smoothing, eraser size, fill tolerance, shape options and the background are remembered between sessions. Each options panel has a "Reset to defaults" button.

## Shortcuts

| Key | Action |
| --- | --- |
| Space (hold) | Pan |
| Ctrl + Space, drag | Zoom |
| Shift | Straight line / constrain shape |
| B / E | Brush / eraser |
| G / U | Fill bucket / shapes |
| I | Eyedropper (returns to the previous tool) |
| H | Hand |
| M / L | Rectangle select / lasso |
| X | Swap primary and secondary color |
| Ctrl+Z, Ctrl+Shift+Z | Undo, redo |
| Ctrl+A, Ctrl+D | Select all, deselect (Esc also deselects) |
| Ctrl+C, Ctrl+X, Ctrl+V | Copy, cut, paste |
| Delete | Erase the selection |
| Ctrl+T | Transform the layer or selection |
| Enter, Esc | Confirm, cancel a floating image |
| Ctrl+S, Ctrl+O, Ctrl+N | Save, open, new |
| Ctrl+Shift+E | Export PNG |
| Ctrl+0 | Zoom to 100% |

The right mouse button (or a pen side button mapped to it) picks a color from the canvas.

## Files

Documents are saved as `.tnt`, a format of its own: layers stored as PNG tiles. Saving is atomic, so a crash while saving won't corrupt your file. To share a drawing, use File > Export PNG.

## Building

You need a C++20 compiler, CMake 3.21 and Qt 6 (Widgets and Svg). On Ubuntu or Debian:

```bash
sudo apt install build-essential cmake qt6-base-dev qt6-svg-dev libgl-dev
```

Then:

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

I develop and test on Ubuntu 24.04 with X11 and a Wacom Intuos Draw (CTL-490). That is the only setup I can vouch for. It should build on Windows and macOS since it is plain Qt, but I haven't tried.

If Ctrl+Space does nothing for zoom, your input method (IBus, for example) is probably using that shortcut. Change it in the input method settings.

## What's missing

Adding to or subtracting from a selection with Shift and Alt, moving only a selection's outline, PDF export, OpenGL rendering and HiDPI support. Contributions and bug reports are welcome.

## Adding a language

Interface text is in English in the code and translated through `resources/i18n/es.json`, where each key is the English string. Copy that file, translate the values, and add an entry to the View > Language menu in `src/MainWindow.cpp`.
