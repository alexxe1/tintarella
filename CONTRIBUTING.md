# Contributing

Bug reports and pull requests are welcome. If you report a tablet issue, please include your tablet model, OS and whether you use X11 or Wayland.

## Code style

The code is C++20 with Qt 6 Widgets. Comments are in Spanish. Everything you can touch in the interface is at least about 48 px so it works with a pen, and colors come from `src/Theme.h`, never hard-coded in widgets.

## Interface text and translations

Interface strings are written in English in the code and wrapped in `T("...")` (see `src/I18n.h`). Use `T("Layer %1").arg(n)` for strings with numbers.

Translations live in `resources/i18n/<language>.json`, where each key is the English text and each value is the translation. To add a language:

1. Copy `resources/i18n/es.json` to a new file, for example `fr.json`, and translate the values.
2. Add the file to `resources/resources.qrc` under the `/i18n` prefix.
3. Add an entry to the View > Language menu in `src/MainWindow.cpp`.
