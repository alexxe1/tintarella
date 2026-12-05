#pragma once

#include <QColor>

// Interface palette: pastel violet for the selection, white/black (or dark versions) for the rest.
enum class ThemeMode { System = 0, Light = 1, Dark = 2 };

struct Theme {
    bool dark = false;
    QColor window;      // menu and dialog background
    QColor panel;       // panel and button background
    QColor ink;         // text and icons
    QColor border;      // panel and button borders
    QColor muted;       // dimmed text and icons (e.g. hidden layer)
    QColor hover;       // button under the pointer
    QColor pressed;     // pressed button
    QColor accent;      // selected things (pastel violet)
    QColor accentStrong;  // stronger violet: filled part of sliders
    QColor track;       // slider rail
    QColor disabled;    // disabled button border
    QColor paper;       // canvas color
    QColor dots;        // dots of the dotted background
    QColor lines;       // lines of the grid and ruled backgrounds
    QColor defaultInk;        // default primary color
    QColor defaultSecondary;  // default secondary color
};

// Blends two colors: t = 0 returns a, t = 1 returns b.
inline QColor mixColors(const QColor& a, const QColor& b, double t) {
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t),
                            float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

inline Theme lightTheme() {
    Theme t;
    t.dark = false;
    t.window = QColor("#f1f1f5");
    t.panel = QColor("#ffffff");
    t.ink = QColor("#222222");
    t.border = QColor("#222222");
    t.hover = QColor("#f1f0f6");
    t.pressed = QColor("#e8e0ff");
    t.accent = QColor("#d9ccff");
    t.accentStrong = QColor("#a28bf2");
    t.track = QColor("#e3e3ea");
    t.disabled = QColor("#c4c4c8");
    t.paper = QColor("#ffffff");
    t.dots = QColor(190, 190, 195);
    t.lines = QColor(222, 225, 232);
    t.defaultInk = QColor(30, 30, 30);
    t.defaultSecondary = QColor("#ffffff");
    t.muted = mixColors(t.ink, t.panel, 0.55);
    return t;
}

inline Theme darkTheme() {
    Theme t;
    t.dark = true;
    t.window = QColor("#1c1d21");
    t.panel = QColor("#2a2b31");
    t.ink = QColor("#ececf1");
    t.border = QColor("#9a9ba8");
    t.hover = QColor("#34353d");
    t.pressed = QColor("#403a63");
    t.accent = QColor("#5b4a99");
    t.accentStrong = QColor("#8c78e0");
    t.track = QColor("#43444d");
    t.disabled = QColor("#5c5d66");
    t.paper = QColor("#1b1c20");
    t.dots = QColor(74, 76, 88);
    t.lines = QColor(44, 46, 54);
    t.defaultInk = QColor("#ececf1");
    t.defaultSecondary = QColor("#1b1c20");
    t.muted = mixColors(t.ink, t.panel, 0.55);
    return t;
}
