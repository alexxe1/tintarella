#pragma once

#include <QColor>

// Paleta de la interfaz: violeta pastel como color de selección, y blanco/negro
// (o su versión oscura) para todo lo demás.
enum class ThemeMode { System = 0, Light = 1, Dark = 2 };

struct Theme {
    bool dark = false;
    QColor window;      // fondo de menús y diálogos
    QColor panel;       // fondo de paneles y botones
    QColor ink;         // texto e íconos
    QColor border;      // bordes de paneles y botones
    QColor muted;       // texto e íconos apagados (p. ej. capa oculta)
    QColor hover;       // botón bajo el puntero
    QColor pressed;     // botón apretado
    QColor accent;      // lo que está seleccionado (violeta pastel)
    QColor accentStrong;  // violeta más fuerte: parte llena de los sliders
    QColor track;       // riel de los sliders
    QColor disabled;    // borde de botones deshabilitados
    QColor paper;       // color del lienzo
    QColor dots;        // puntos del fondo punteado
    QColor lines;       // líneas del cuadriculado y del rayado
    QColor defaultInk;        // color principal de fábrica
    QColor defaultSecondary;  // color secundario de fábrica
};

// Mezcla dos colores: t = 0 devuelve a, t = 1 devuelve b.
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
