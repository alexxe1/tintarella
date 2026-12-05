#include "Canvas.h"

#include "I18n.h"

#include <QApplication>
#include <QBitmap>
#include <QRegion>
#include <QKeyEvent>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPolygonF>
#include <QPaintEvent>
#include <QTabletEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

using i18n::T;

namespace {

constexpr double kMinZoom = 0.05;
constexpr double kMaxZoom = 32.0;
constexpr double kSnapDegrees = 15.0;          // ángulos de la línea con Shift
constexpr double kMaxLagPx = 16.0;             // cuánto puede "atrasarse" el pincel (px de pantalla) con suavizado al máximo
constexpr double kCatchUpMs = 90.0;            // con el lápiz quieto, el pincel lo alcanza en este tiempo
constexpr double kHandleHit = 30.0;            // radio (px de pantalla) para agarrar una esquina
constexpr double kHandleSize = 22.0;
constexpr double kRotateRing = 56.0;           // ancho de la zona de rotación, justo afuera de cada esquina

// Cursor de rotación: una flecha curva (blanca por fuera y oscura por dentro, para que se vea sobre cualquier fondo).
QCursor rotateCursor() {
    static const QCursor cursor = [] {
        QPixmap pm(32, 32);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF arc(7, 7, 18, 18);
        const QPointF end(16 + 9 * std::cos(310 * std::numbers::pi / 180), 16 - 9 * std::sin(310 * std::numbers::pi / 180));
        const QPointF dir(0.766, -0.643), perp(0.643, 0.766);   // sentido del arco en su extremo
        const QPolygonF head({end + dir * 7, end + perp * 5, end - perp * 5});
        for (int pass = 0; pass < 2; ++pass) {
            const QColor c = pass == 0 ? QColor(255, 255, 255) : QColor(30, 30, 30);
            p.setPen(QPen(c, pass == 0 ? 5.0 : 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);
            p.drawArc(arc, 40 * 16, 270 * 16);
            p.setBrush(c);
            p.drawPolygon(head);
        }
        return QCursor(pm, 16, 16);
    }();
    return cursor;
}
constexpr double kAxisHit = 20.0;               // qué tan cerca (px) hay que tocar para agarrar un eje de espejo
constexpr int kLoupeSize = 132;                // diámetro de la lupa del cuentagotas
constexpr int kLoupeCells = 11;                // píxeles que muestra (11×11)
constexpr double kPatternSpacing = 32.0;       // separación del fondo (px del lienzo)

// Resultado de un relleno por inundación: la máscara (1 = pertenece a la zona) y su rectángulo.
struct FloodResult {
    std::vector<unsigned char> mask;
    int w = 0, h = 0;
    int minX = 0, minY = 0, maxX = -1, maxY = -1;
    bool touchesBorder = false;   // la zona llega al borde de la imagen (no está cerrada)
    bool empty() const { return maxX < 0; }
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && mask[size_t(y) * w + x]; }
};

// Relleno por líneas (scanline): en vez de apilar cada píxel se apilan tramos horizontales.
// Un píxel pertenece a la zona si ningún canal (incluido el alfa) difiere del de la semilla en más de `tol`.
FloodResult floodRegion(const QImage& img, QPoint start, int tol) {
    FloodResult r;
    r.w = img.width();
    r.h = img.height();
    r.minX = r.w;
    r.minY = r.h;
    const int w = r.w, h = r.h;
    auto pixel = [&](int x, int y) { return reinterpret_cast<const QRgb*>(img.constScanLine(y))[x]; };
    const QRgb seed = pixel(start.x(), start.y());
    auto matches = [&](QRgb c) {
        return std::max({std::abs(qRed(c) - qRed(seed)), std::abs(qGreen(c) - qGreen(seed)),
                         std::abs(qBlue(c) - qBlue(seed)), std::abs(qAlpha(c) - qAlpha(seed))}) <= tol;
    };
    r.mask.assign(size_t(w) * h, 0);
    std::vector<QPoint> stack{start};
    while (!stack.empty()) {
        const QPoint s = stack.back();
        stack.pop_back();
        const size_t row = size_t(s.y()) * w;
        if (r.mask[row + s.x()] || !matches(pixel(s.x(), s.y())))
            continue;
        int x0 = s.x(), x1 = s.x();
        while (x0 > 0 && !r.mask[row + x0 - 1] && matches(pixel(x0 - 1, s.y())))
            --x0;
        while (x1 < w - 1 && !r.mask[row + x1 + 1] && matches(pixel(x1 + 1, s.y())))
            ++x1;
        for (int x = x0; x <= x1; ++x)
            r.mask[row + x] = 1;
        r.minX = std::min(r.minX, x0);
        r.maxX = std::max(r.maxX, x1);
        r.minY = std::min(r.minY, s.y());
        r.maxY = std::max(r.maxY, s.y());
        if (x0 == 0 || x1 == w - 1 || s.y() == 0 || s.y() == h - 1)
            r.touchesBorder = true;
        for (int dy : {-1, 1}) {
            const int y = s.y() + dy;
            if (y < 0 || y >= h)
                continue;
            bool inRun = false;   // un punto de partida por cada tramo del renglón vecino
            for (int x = x0; x <= x1; ++x) {
                const bool ok = !r.mask[size_t(y) * w + x] && matches(pixel(x, y));
                if (ok && !inRun)
                    stack.push_back({x, y});
                inRun = ok;
            }
        }
    }
    return r;
}

} // namespace

Canvas::Canvas(Document* doc, QWidget* parent)
    : QWidget(parent), m_doc(doc) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setTabletTracking(true);

    // El suavizado avanza a ritmo fijo, independiente de cuántos eventos
    // mande la tableta. Así el pincel sigue "alcanzando" al lápiz aunque se quede quieto.
    m_smoothTimer.setTimerType(Qt::PreciseTimer);
    m_smoothTimer.setInterval(4);
    connect(&m_smoothTimer, &QTimer::timeout, this, &Canvas::smoothStep);

    m_origin = QPointF(-200, -150);

    // Animación leve del borde de la selección (solo se repinta la zona de la selección).
    m_antsTimer.setInterval(70);
    connect(&m_antsTimer, &QTimer::timeout, this, [this] {
        if (m_doc->selection.isEmpty() || m_floating)
            return;
        m_antsOffset = std::fmod(m_antsOffset + 0.25, 8.0);
        update(selectionWidgetRect());
    });
    m_antsTimer.start();
    updateCursor();
}

// ---------------------------------------------------------------- herramientas

void Canvas::setTool(Tool tool) {
    if (tool == Tool::Eyedropper && m_tool != Tool::Eyedropper)
        m_prevTool = m_tool;
    m_tool = tool;
    updateCursor();
    update();
    emit toolChanged(tool);
}

void Canvas::setBrushSize(int px) { m_brushSize = std::clamp(px, 1, 500); update(); }
void Canvas::setEraserSize(int px) { m_eraserSize = std::clamp(px, 1, 500); update(); }
void Canvas::setSmoothing(double amount) { m_smoothing = std::clamp(amount, 0.0, 1.0); }
void Canvas::setPressureSensitivity(double amount) { m_pressureSensitivity = std::clamp(amount, 0.0, 1.0); }
void Canvas::setMirror(bool vertical, bool horizontal) {
    // Al encenderse, el eje aparece en el centro de lo que se ve.
    const QPointF center = toCanvas(QPointF(width() / 2.0, height() / 2.0));
    if (vertical && !m_mirrorV)
        m_axisX = std::round(center.x());
    if (horizontal && !m_mirrorH)
        m_axisY = std::round(center.y());
    m_mirrorV = vertical;
    m_mirrorH = horizontal;
    update();
}

int Canvas::axisHit(QPointF w) const {
    if (m_mirrorV && std::abs(toWidget({m_axisX, 0}).x() - w.x()) < kAxisHit)
        return 1;
    if (m_mirrorH && std::abs(toWidget({0, m_axisY}).y() - w.y()) < kAxisHit)
        return 2;
    return 0;
}

void Canvas::setShapeSize(int px) { m_shapeSize = std::clamp(px, 1, 200); }
void Canvas::setFillTolerance(double amount) { m_fillTolerance = std::clamp(amount, 0.0, 1.0); }

void Canvas::setBackground(Background bg) {
    m_background = bg;
    update();
}

void Canvas::setTheme(const Theme& theme) {
    m_paper = theme.paper;
    m_dotColor = theme.dots;
    m_lineColor = theme.lines;
    m_accent = theme.accentStrong;
    m_handleFill = theme.panel;
    update();
}

// ---------------------------------------------------------------- vista

void Canvas::setZoomAt(double zoom, QPointF widgetAnchor) {
    const QPointF anchor = toCanvas(widgetAnchor);
    m_zoom = std::clamp(zoom, kMinZoom, kMaxZoom);
    m_origin = anchor - widgetAnchor / m_zoom;
    update();
    emit zoomChanged(m_zoom);
}

void Canvas::zoomStep(int direction) {
    setZoomAt(m_zoom * std::pow(1.25, direction), rect().center());
}

void Canvas::fitContent() {
    const QRect bounds = m_doc->bounds();
    if (bounds.isNull()) {
        m_zoom = 1.0;
        m_origin = QPointF(-200, -150);
    } else {
        const QSizeF avail = QSizeF(size()) * 0.9;
        m_zoom = std::clamp(std::min({1.0, avail.width() / bounds.width(), avail.height() / bounds.height()}),
                            kMinZoom, kMaxZoom);
        m_origin = QPointF(bounds.center()) - QPointF(width(), height()) / (2.0 * m_zoom);
    }
    update();
    emit zoomChanged(m_zoom);
}

void Canvas::resetZoom() {
    setZoomAt(1.0, rect().center());
}

// ---------------------------------------------------------------- dibujo en pantalla

void Canvas::drawBackground(QPainter& p, const QRectF& area) {
    if (m_background == Background::Plain)
        return;

    // Si el patrón queda muy apretado al alejar, se duplica la separación.
    double spacing = kPatternSpacing;
    while (spacing * m_zoom < 10.0)
        spacing *= 2.0;

    const double x0 = std::floor(area.left() / spacing) * spacing;
    const double y0 = std::floor(area.top() / spacing) * spacing;

    if (m_background == Background::Dots) {
        const double dot = std::clamp(1.6 * m_zoom, 1.5, 4.0);
        p.setPen(QPen(m_dotColor, dot, Qt::SolidLine, Qt::RoundCap));
        QPolygonF points;
        for (double y = y0; y <= area.bottom() + spacing; y += spacing)
            for (double x = x0; x <= area.right() + spacing; x += spacing)
                points << toWidget({x, y});
        p.drawPoints(points);
        return;
    }

    p.setPen(QPen(m_lineColor, 1));
    for (double y = y0; y <= area.bottom() + spacing; y += spacing) {
        const double wy = std::round(toWidget({0, y}).y()) + 0.5;
        p.drawLine(QPointF(0, wy), QPointF(width(), wy));
    }
    if (m_background == Background::Grid) {
        for (double x = x0; x <= area.right() + spacing; x += spacing) {
            const double wx = std::round(toWidget({x, 0}).x()) + 0.5;
            p.drawLine(QPointF(wx, 0), QPointF(wx, height()));
        }
    }
}

void Canvas::paintEvent(QPaintEvent* event) {
    QPainter p(this);
    const QRect dirty = event->rect();
    p.fillRect(dirty, m_paper);
    p.setClipRect(dirty);

    const QRectF area(toCanvas(dirty.topLeft()), toCanvas(dirty.bottomRight() + QPoint(1, 1)));
    drawBackground(p, area);

    // Cada tile se dibuja en un rectángulo de píxeles enteros calculado a partir
    // de sus esquinas, así tiles vecinos comparten borde y no aparecen rayitas.
    p.setRenderHint(QPainter::SmoothPixmapTransform, m_zoom < 1.0);
    const TileKey a = tileAt(area.topLeft().toPoint() - QPoint(1, 1));
    const TileKey b = tileAt(area.bottomRight().toPoint() + QPoint(1, 1));
    auto drawTile = [&](TileKey key, const QImage& img) {
        const QRect r = tileRect(key);
        const QPointF tl = toWidget(r.topLeft());
        const QPointF br = toWidget(r.topLeft() + QPoint(kTileSize, kTileSize));
        const QRect target(qRound(tl.x()), qRound(tl.y()),
                           qRound(br.x()) - qRound(tl.x()), qRound(br.y()) - qRound(tl.y()));
        if (target.intersects(dirty))
            p.drawImage(target, img);
    };
    const long long rangeCount = static_cast<long long>(b.x - a.x + 1) * (b.y - a.y + 1);
    for (const auto& layer : m_doc->layers) {
        if (!layer->visible)
            continue;
        p.setOpacity(layer->opacity);
        if (rangeCount <= static_cast<long long>(layer->tiles.size())) {
            for (int ty = a.y; ty <= b.y; ++ty)
                for (int tx = a.x; tx <= b.x; ++tx)
                    if (const QImage* img = layer->tile({tx, ty}))
                        drawTile({tx, ty}, *img);
        } else {
            for (const auto& [key, img] : layer->tiles)
                if (key.x >= a.x && key.x <= b.x && key.y >= a.y && key.y <= b.y)
                    drawTile(key, img);
        }
    }
    p.setOpacity(1.0);
    p.setRenderHint(QPainter::Antialiasing);

    // Ejes del modo espejo
    if (m_mirrorV || m_mirrorH) {
        QPen axisPen(m_accent, 2, Qt::DashLine);
        p.setPen(axisPen);
        if (m_mirrorV) {
            const double x = std::round(toWidget({m_axisX, 0}).x()) + 0.5;
            p.drawLine(QPointF(x, 0), QPointF(x, height()));
        }
        if (m_mirrorH) {
            const double y = std::round(toWidget({0, m_axisY}).y()) + 0.5;
            p.drawLine(QPointF(0, y), QPointF(width(), y));
        }
    }

    // Imagen flotante: la imagen, un marco punteado y una manija grande en cada esquina
    if (m_floating) {
        const QRectF r = floatWidgetRect();
        p.save();
        p.translate(r.center());   // todo (imagen, marco y manijas) gira alrededor del centro
        p.rotate(m_floatAngle);
        p.translate(-r.center());
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(r, m_floatImage);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(m_accent, 2, Qt::DashLine));
        p.drawRect(r);
        p.setPen(QPen(m_accent, 2.5));
        p.setBrush(m_handleFill);
        for (const QPointF& c : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
            p.drawRoundedRect(QRectF(c.x() - kHandleSize / 2, c.y() - kHandleSize / 2, kHandleSize, kHandleSize), 6, 6);
        p.restore();
    }

    // Selección: relleno suave + borde blanco con trazo oscuro punteado (se ve sobre cualquier fondo)
    if (!m_doc->selection.isEmpty() && !m_floating) {
        QTransform toWidgetSpace;
        toWidgetSpace.scale(m_zoom, m_zoom);
        toWidgetSpace.translate(-m_origin.x(), -m_origin.y());
        const QPainterPath outline = toWidgetSpace.map(m_doc->selection);
        QColor tint = m_accent;
        tint.setAlpha(36);
        p.setPen(Qt::NoPen);
        p.setBrush(tint);
        p.drawPath(outline);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white, 3));
        p.drawPath(outline);
        QPen dashed(QColor(30, 30, 30), 1.5);
        dashed.setDashPattern({4, 4});
        dashed.setDashOffset(m_antsOffset);   // el borde "camina" despacio
        p.setPen(dashed);
        p.drawPath(outline);
    }

    // Vista previa de la línea recta
    if (m_drag == Drag::Line) {
        const QColor c = m_erasing ? QColor(200, 200, 200, 160) : m_color;
        p.setPen(QPen(c, 2.0 * dabRadius(m_linePressure) * m_zoom, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(toWidget(m_lineStart), toWidget(m_lineEnd));
    }

    // Vista previa de la forma
    if (m_drag == Drag::Shape) {
        p.save();
        p.scale(m_zoom, m_zoom);
        p.translate(-m_origin.x(), -m_origin.y());
        paintShape(p, m_shapeStart, m_shapeEndPos);
        p.restore();
    }

    if (m_tool == Tool::Eyedropper && m_hoverValid && !m_floating && m_drag == Drag::None && !m_spaceHeld)
        drawLoupe(p);

    // Contorno del pincel
    const bool painting = (m_tool == Tool::Brush || m_tool == Tool::Eraser) && !m_floating;
    if (m_hoverValid && painting && !m_spaceHeld && (m_drag == Drag::None || m_drag == Drag::Paint)) {
        const bool erasing = m_drag == Drag::Paint ? m_erasing : m_tool == Tool::Eraser;
        const int size = erasing ? m_eraserSize : m_brushSize;
        const double r = size / 2.0 * m_zoom;
        if (r > 3.0) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, 200), 3));
            p.drawEllipse(m_hoverPos, r, r);
            p.setPen(QPen(QColor(40, 40, 40, 220), 1));
            p.drawEllipse(m_hoverPos, r, r);
        }
    }
}

// ---------------------------------------------------------------- pincel

double Canvas::dabRadius(double pressure) const {
    // La goma borra siempre del tamaño del círculo que se ve (sin depender de la presión):
    // si no, con un toque suave borraba la mitad y había que pasar varias veces.
    if (m_erasing)
        return std::max(m_eraserSize / 2.0, 0.5);
    // Curva de presión: p^gamma. Con gamma < 1 se llega al grosor completo apretando menos.
    // Sensibilidad 0.5 → lineal (gamma 1); 1 → gamma ≈ 0.35; 0 → gamma ≈ 2.8.
    const double gamma = std::pow(2.0, (0.5 - m_pressureSensitivity) * 3.0);
    const double curved = std::pow(std::clamp(pressure, 0.0, 1.0), gamma);
    // La presión va de un mínimo (trazo fino) al tamaño completo.
    constexpr double minFactor = 0.12;
    const double r = m_brushSize / 2.0 * (minFactor + (1.0 - minFactor) * curved);
    return std::max(r, 0.5);
}

// Estampa círculos ("dabs") a lo largo del segmento a→b, interpolando la presión.
void Canvas::stampSegment(QPointF a, double pa, QPointF b, double pb) {
    struct Dab { QPointF center; double radius; };
    std::vector<Dab> dabs;

    const double dist = QLineF(a, b).length();
    double d = m_nextDabDistance;
    while (d <= dist) {
        const double t = dist > 0.0 ? d / dist : 0.0;
        const double r = dabRadius(pa + (pb - pa) * t);
        dabs.push_back({a + (b - a) * t, r});
        d += std::max(0.5, r * 0.15);
    }
    m_nextDabDistance = d - dist;
    if (dabs.empty())
        return;

    auto paintDabs = [&](const std::vector<Dab>& dabs) {
    QRectF area;
    for (const Dab& dab : dabs)
        area |= QRectF(dab.center.x() - dab.radius, dab.center.y() - dab.radius,
                       2 * dab.radius, 2 * dab.radius);
    const QRect pixels = area.toAlignedRect().adjusted(-1, -1, 1, 1);
    const TileKey t0 = tileAt(pixels.topLeft());
    const TileKey t1 = tileAt(pixels.bottomRight());

    Layer& layer = m_doc->currentLayer();
    for (int ty = t0.y; ty <= t1.y; ++ty) {
        for (int tx = t0.x; tx <= t1.x; ++tx) {
            const TileKey key{tx, ty};
            const QRectF tr = tileRect(key);
            const bool hit = std::any_of(dabs.begin(), dabs.end(), [&](const Dab& dab) {
                return tr.adjusted(-dab.radius - 1, -dab.radius - 1, dab.radius + 1, dab.radius + 1)
                    .contains(dab.center);
            });
            if (!hit || (m_erasing && !layer.tile(key)))
                continue;

            m_doc->touchTile(key);   // guarda el estado previo para deshacer
            QImage& img = layer.tileOrCreate(key);
            QPainter p(&img);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            if (m_erasing) {
                p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                p.setBrush(Qt::black);
            } else {
                p.setBrush(m_color);
            }
            if (!m_doc->selection.isEmpty())
                p.setClipPath(m_doc->selection.translated(-tr.topLeft()));   // solo se pinta adentro de la selección
            p.translate(-tr.topLeft());
            for (const Dab& dab : dabs)
                p.drawEllipse(dab.center, dab.radius, dab.radius);
        }
    }

    update(QRectF(toWidget(area.topLeft()), toWidget(area.bottomRight()))
               .toAlignedRect().adjusted(-3, -3, 3, 3));
    };

    // Con el modo espejo se pinta además una copia reflejada por cada eje (y una más si hay los dos).
    auto reflected = [&](bool flipX, bool flipY) {
        std::vector<Dab> copy = dabs;
        for (Dab& d : copy) {
            if (flipX)
                d.center.setX(2 * m_axisX - d.center.x());
            if (flipY)
                d.center.setY(2 * m_axisY - d.center.y());
        }
        return copy;
    };
    paintDabs(dabs);
    if (m_mirrorV)
        paintDabs(reflected(true, false));
    if (m_mirrorH)
        paintDabs(reflected(false, true));
    if (m_mirrorV && m_mirrorH)
        paintDabs(reflected(true, true));
}

// Modo smooth. El pincel persigue al lápiz con un filtro que se mide en DISTANCIA y no en
// tiempo: por cada píxel que avanza el lápiz, el pincel recorre una parte fija del camino
// que le falta. Así el atraso queda acotado a unos pocos píxeles (`kMaxLagPx` × suavizado)
// sin importar la velocidad: escribiendo rápido las letras no se deforman, y escribiendo
// despacio igual se filtra el temblor de la mano. Un término de tiempo hace que, con el
// lápiz quieto, el pincel termine de alcanzarlo.
void Canvas::smoothStep() {
    const double dtMs = m_smoothClock.nsecsElapsed() / 1e6;
    m_smoothClock.restart();
    const double moved = QLineF(m_lastRaw, m_raw).length() * m_zoom;   // px de pantalla desde el paso anterior
    m_lastRaw = m_raw;

    double alpha = 1.0;
    if (!m_erasing && m_smoothing > 0.0) {   // la goma sigue al lápiz sin atraso
        const double lag = m_smoothing * kMaxLagPx;
        alpha = 1.0 - std::exp(-moved / lag - dtMs / kCatchUpMs);
    }
    m_smooth += (m_raw - m_smooth) * alpha;
    // La presión se suaviza poco y por tiempo, para que no "salte" pero responda enseguida.
    const double pressureTau = 6.0 + 20.0 * m_smoothing;
    m_smoothPressure += (m_rawPressure - m_smoothPressure) * (1.0 - std::exp(-dtMs / pressureTau));
    addStrokePoint(m_smooth, m_smoothPressure);
}

// Los puntos suavizados se unen con una curva (Catmull-Rom centrípeta) en vez de con
// rectas: en las curvas cerradas de las letras no quedan "facetas". La curva entre dos
// puntos necesita conocer también el anterior y el siguiente, así que se dibuja con un
// punto de atraso (4 ms).
void Canvas::addStrokePoint(QPointF p, double pressure) {
    if (!m_points.empty() && QLineF(m_points.back().pos, p).length() * m_zoom < 0.4) {
        m_points.back().pressure = std::max(m_points.back().pressure, pressure);   // casi sin moverse
        return;
    }
    m_points.push_back({p, pressure});
    if (m_points.size() == 3 && !m_firstCurveDone) {
        drawCurve(0);   // primer tramo (no hay punto anterior: se inventa uno en línea recta)
        m_firstCurveDone = true;
    } else if (m_points.size() == 4) {
        drawCurve(1);
        m_points.erase(m_points.begin());
    }
}

// Al levantar el lápiz: el pincel va hasta donde quedó el lápiz y se dibujan los tramos pendientes.
void Canvas::finishStroke() {
    addStrokePoint(m_raw, m_smoothPressure);
    const size_t n = m_points.size();
    if (n == 2) {
        stampSegment(m_points[0].pos, m_points[0].pressure, m_points[1].pos, m_points[1].pressure);
    } else if (n >= 3) {
        if (!m_firstCurveDone)
            drawCurve(0);
        drawCurve(int(n) - 2);   // último tramo (el siguiente punto se inventa en línea recta)
    }
    m_points.clear();
}

void Canvas::drawCurve(int from) {
    const int n = int(m_points.size());
    const StrokePoint& s1 = m_points[from];
    const StrokePoint& s2 = m_points[from + 1];
    const QPointF p1 = s1.pos, p2 = s2.pos;
    const QPointF p0 = from > 0 ? m_points[from - 1].pos : p1 + (p1 - p2);
    const QPointF p3 = from + 2 < n ? m_points[from + 2].pos : p2 + (p2 - p1);

    // Parametrización centrípeta: el "tiempo" entre puntos es la raíz de la distancia.
    // Evita rulos y puntas raras cuando los puntos están a distancias muy distintas.
    auto knot = [](QPointF a, QPointF b) { return std::max(1e-4, std::sqrt(QLineF(a, b).length())); };
    const double t0 = 0.0, t1 = t0 + knot(p0, p1), t2 = t1 + knot(p1, p2), t3 = t2 + knot(p2, p3);
    auto at = [&](double t) {
        const QPointF a1 = (t1 - t) / (t1 - t0) * p0 + (t - t0) / (t1 - t0) * p1;
        const QPointF a2 = (t2 - t) / (t2 - t1) * p1 + (t - t1) / (t2 - t1) * p2;
        const QPointF a3 = (t3 - t) / (t3 - t2) * p2 + (t - t2) / (t3 - t2) * p3;
        const QPointF b1 = (t2 - t) / (t2 - t0) * a1 + (t - t0) / (t2 - t0) * a2;
        const QPointF b2 = (t3 - t) / (t3 - t1) * a2 + (t - t1) / (t3 - t1) * a3;
        return (t2 - t) / (t2 - t1) * b1 + (t - t1) / (t2 - t1) * b2;
    };

    // Se recorre la curva en pasitos de ~1.5 px de pantalla.
    const int steps = std::max(1, int(std::ceil(QLineF(p1, p2).length() * m_zoom / 1.5)));
    QPointF prev = p1;
    double prevPressure = s1.pressure;
    for (int i = 1; i <= steps; ++i) {
        const double u = double(i) / steps;
        const QPointF cur = i == steps ? p2 : at(t1 + (t2 - t1) * u);
        const double pressure = s1.pressure + (s2.pressure - s1.pressure) * u;
        stampSegment(prev, prevPressure, cur, pressure);
        prev = cur;
        prevPressure = pressure;
    }
}

QPointF Canvas::snappedLineEnd(QPointF c) const {
    const QPointF v = c - m_lineStart;
    const double len = std::hypot(v.x(), v.y());
    const double step = kSnapDegrees * std::numbers::pi / 180.0;
    const double angle = std::round(std::atan2(v.y(), v.x()) / step) * step;
    return m_lineStart + QPointF(std::cos(angle), std::sin(angle)) * len;
}

// ---------------------------------------------------------------- formas

QPointF Canvas::shapeEnd(QPointF c, bool constrain) const {
    if (!constrain)
        return c;
    const QPointF v = c - m_shapeStart;
    if (m_shapeKind == ShapeKind::Line || m_shapeKind == ShapeKind::Arrow) {
        // Ángulos de a 15°, igual que la línea recta del pincel.
        const double step = kSnapDegrees * std::numbers::pi / 180.0;
        const double angle = std::round(std::atan2(v.y(), v.x()) / step) * step;
        return m_shapeStart + QPointF(std::cos(angle), std::sin(angle)) * std::hypot(v.x(), v.y());
    }
    // Rectángulo / elipse: cuadrado / círculo.
    const double side = std::max(std::abs(v.x()), std::abs(v.y()));
    return m_shapeStart + QPointF(v.x() < 0 ? -side : side, v.y() < 0 ? -side : side);
}

// Dibuja la forma de a→b. El painter ya viene en coordenadas del lienzo
// (la vista previa y el resultado final usan esta misma función).
void Canvas::paintShape(QPainter& p, QPointF a, QPointF b) const {
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(m_color, m_shapeSize, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const bool fill = m_shapeFilled && (m_shapeKind != ShapeKind::Line);
    p.setBrush(fill ? QBrush(m_color) : QBrush(Qt::NoBrush));
    switch (m_shapeKind) {
    case ShapeKind::Line:
        p.drawLine(a, b);
        break;
    case ShapeKind::Rectangle:
        p.drawRect(QRectF(a, b).normalized());
        break;
    case ShapeKind::Ellipse:
        p.drawEllipse(QRectF(a, b).normalized());
        break;
    case ShapeKind::Arrow: {
        p.drawLine(a, b);
        const QPointF v = b - a;
        const double len = std::hypot(v.x(), v.y());
        if (len < 1.0)
            break;
        // Dos trazos hacia atrás desde la punta (o un triángulo, si está activado "Filled").
        const double head = std::max(14.0, 4.0 * m_shapeSize);
        const double base = std::atan2(v.y(), v.x()) + std::numbers::pi;
        const double spread = 28.0 * std::numbers::pi / 180.0;
        const QPointF left = b + QPointF(std::cos(base + spread), std::sin(base + spread)) * head;
        const QPointF right = b + QPointF(std::cos(base - spread), std::sin(base - spread)) * head;
        if (m_shapeFilled) {
            p.drawPolygon(QPolygonF({b, left, right}));
        } else {
            p.drawLine(b, left);
            p.drawLine(b, right);
        }
        break;
    }
    }
}

bool Canvas::layerLocked() {
    if (!m_doc->currentLayer().locked)
        return false;
    emit message(T("This layer is locked."));
    return true;
}

void Canvas::commitShape() {
    if (QLineF(m_shapeStart, m_shapeEndPos).length() * m_zoom < 2.0)
        return;   // un toque sin arrastrar no dibuja nada
    const double margin = m_shapeSize + std::max(14.0, 4.0 * m_shapeSize) + 2.0;
    const QRect area = QRectF(m_shapeStart, m_shapeEndPos).normalized()
                           .adjusted(-margin, -margin, margin, margin).toAlignedRect();
    QImage img(area.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    {
        QPainter p(&img);
        p.translate(-area.topLeft());
        paintShape(p, m_shapeStart, m_shapeEndPos);
    }
    compositeOntoLayer(img, area.topLeft(), QPainter::CompositionMode_SourceOver);
}

// ---------------------------------------------------------------- relleno

// Cubeta: rellena la zona del mismo color (con tolerancia) que rodea al toque. Mira
// lo que se ve en pantalla (todas las capas) pero pinta en la capa actual, DEBAJO de
// lo que ya hay: así los trazos conservan sus bordes suaves. Si la zona no está
// cerrada (el relleno llega al borde de lo visible) no hace nada y avisa.
// Lo visible en pantalla (máx. 4096×4096 alrededor del toque). Nulo si el toque queda afuera.
QRect Canvas::searchArea(QPoint click) const {
    constexpr int kMaxSide = 4096;
    QRect area = QRectF(toCanvas(QPointF(0, 0)), toCanvas(QPointF(width(), height()))).toAlignedRect();
    if (area.width() > kMaxSide || area.height() > kMaxSide)
        area = QRect(click.x() - kMaxSide / 2, click.y() - kMaxSide / 2, kMaxSide, kMaxSide);
    if (!area.contains(click) || area.width() < 3 || area.height() < 3)
        return {};
    return area;
}

// Varita mágica: selecciona el "objeto" bajo el toque, es decir todo lo dibujado que está conectado
// en la capa actual (o, si se toca un lugar vacío, esa zona vacía cerrada).
void Canvas::wandSelect(QPointF widgetPos, Qt::KeyboardModifiers mods) {
    const QPoint click(int(std::floor(toCanvas(widgetPos).x())), int(std::floor(toCanvas(widgetPos).y())));
    const QRect area = searchArea(click);
    if (area.isNull())
        return;

    // Solo importa si hay algo o no: se aplana la capa a "opaco / transparente".
    QImage layerImg(area.size(), QImage::Format_ARGB32_Premultiplied);
    layerImg.fill(Qt::transparent);
    {
        QPainter p(&layerImg);
        for (const auto& [key, tile] : m_doc->currentLayer().tiles)
            if (tileRect(key).intersects(area))
                p.drawImage(tileRect(key).topLeft() - area.topLeft(), tile);
    }
    layerImg = layerImg.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < layerImg.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(layerImg.scanLine(y));
        for (int x = 0; x < layerImg.width(); ++x)
            line[x] = qAlpha(line[x]) > 8 ? 0xFF000000 : 0x00000000;
    }
    const QPoint seed = click - area.topLeft();
    const bool onEmpty = qAlpha(layerImg.pixel(seed)) == 0;
    const FloodResult region = floodRegion(layerImg, seed, 0);
    if (region.empty())
        return;
    if (onEmpty && region.touchesBorder) {
        emit message(T("This area isn't closed (or doesn't fit on screen)."));
        return;
    }

    QImage bits(region.w, region.h, QImage::Format_Mono);
    bits.setColorCount(2);
    bits.setColor(0, qRgb(255, 255, 255));   // 0 = fuera del objeto
    bits.setColor(1, qRgb(0, 0, 0));         // 1 = dentro (el negro es el "bit encendido" de un QBitmap)
    bits.fill(0);
    for (int y = region.minY; y <= region.maxY; ++y)
        for (int x = region.minX; x <= region.maxX; ++x)
            if (region.at(x, y))
                bits.setPixel(x, y, 1);
    QPainterPath shape;
    shape.addRegion(QRegion(QBitmap::fromImage(bits)));
    shape = shape.simplified();   // une los rectángulos de la región en un solo contorno (si no, el borde animado se ve lleno de rayas)
    shape.translate(area.topLeft());

    m_selMode = (mods & Qt::ShiftModifier) ? SelectMode::Add
              : (mods & Qt::AltModifier) ? SelectMode::Subtract : SelectMode::Replace;
    m_selBase = m_selMode == SelectMode::Replace ? QPainterPath() : m_doc->selection;
    const QPainterPath before = m_doc->selection;
    m_doc->selection = combinedSelection(shape);
    if (m_doc->selection != before)
        m_doc->pushSelectionChange(before);
    update();
}

QPainterPath Canvas::combinedSelection(const QPainterPath& shape) const {
    switch (m_selMode) {
    case SelectMode::Add: return m_selBase.united(shape);
    case SelectMode::Subtract: return m_selBase.subtracted(shape);
    case SelectMode::Replace: break;
    }
    return shape;
}

void Canvas::floodFill(QPointF widgetPos) {
    const QPoint click(int(std::floor(toCanvas(widgetPos).x())), int(std::floor(toCanvas(widgetPos).y())));
    const QRect area = searchArea(click);
    if (area.isNull())
        return;

    const QImage img = m_doc->render(area, m_paper).convertToFormat(QImage::Format_ARGB32);
    const FloodResult region = floodRegion(img, click - area.topLeft(), int(m_fillTolerance * 255.0));
    const int w = region.w, h = region.h;
    const auto& mask = region.mask;
    const int minX = region.minX, minY = region.minY, maxX = region.maxX, maxY = region.maxY;
    const bool leaks = region.touchesBorder;
    if (leaks) {
        emit message(T("This area isn't closed (or doesn't fit on screen)."));
        return;
    }

    // Dos capas de relleno: el "núcleo" (la zona exacta) reemplaza lo que haya, así volver a
    // rellenar cambia el color; y un anillo de 1 px más, pero DEBAJO de lo dibujado, que tapa
    // los bordes suaves (antialiasing) del trazo sin pisarlo.
    const QRect box(minX - 1, minY - 1, maxX - minX + 3, maxY - minY + 3);
    QImage out(box.size(), QImage::Format_ARGB32_Premultiplied);
    QImage core(box.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    core.fill(Qt::transparent);
    const QRgb color = m_color.rgba();
    auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && mask[size_t(y) * w + x]; };
    for (int y = 0; y < box.height(); ++y) {
        auto* dst = reinterpret_cast<QRgb*>(out.scanLine(y));
        auto* mid = reinterpret_cast<QRgb*>(core.scanLine(y));
        for (int x = 0; x < box.width(); ++x) {
            const int mx = box.x() + x, my = box.y() + y;
            if (filled(mx, my))
                mid[x] = qPremultiply(color);
            if (filled(mx, my) || filled(mx - 1, my) || filled(mx + 1, my) || filled(mx, my - 1) || filled(mx, my + 1))
                dst[x] = qPremultiply(color);
        }
    }
    compositeOntoLayer(out, area.topLeft() + box.topLeft(), QPainter::CompositionMode_DestinationOver, &core);
}

void Canvas::compositeOntoLayer(const QImage& image, QPoint topLeft, QPainter::CompositionMode mode,
                                const QImage* over) {
    Layer& layer = m_doc->currentLayer();
    const QRect target(topLeft, image.size());
    const TileKey t0 = tileAt(target.topLeft());
    const TileKey t1 = tileAt(target.bottomRight());
    m_doc->beginStroke();
    for (int ty = t0.y; ty <= t1.y; ++ty) {
        for (int tx = t0.x; tx <= t1.x; ++tx) {
            const TileKey key{tx, ty};
            const QRect tr = tileRect(key);
            m_doc->touchTile(key);
            QPainter p(&layer.tileOrCreate(key));
            p.setRenderHint(QPainter::Antialiasing);
            if (!m_doc->selection.isEmpty())
                p.setClipPath(m_doc->selection.translated(-tr.topLeft()));
            p.setCompositionMode(mode);
            p.drawImage(target.topLeft() - tr.topLeft(), image);
            if (over) {
                p.setCompositionMode(QPainter::CompositionMode_SourceOver);
                p.drawImage(target.topLeft() - tr.topLeft(), *over);
            }
        }
    }
    m_doc->endStroke();
    update();
}

void Canvas::pickColor(QPointF widgetPos) {
    const QPointF c = toCanvas(widgetPos);
    m_color = m_doc->sampleColor(QPoint(int(std::floor(c.x())), int(std::floor(c.y()))), m_paper);
    emit colorPicked(m_color);
    if (m_tool == Tool::Eyedropper)
        setTool(m_prevTool);   // vuelve a la herramienta anterior, como Leonardo
}

// ---------------------------------------------------------------- entrada genérica

void Canvas::pointerDown(QPointF pos, double pressure, Qt::MouseButton button,
                         Qt::KeyboardModifiers mods, bool eraserTip) {
    if (m_drag != Drag::None)
        return;
    if (!hasFocus() && !QApplication::activePopupWidget())
        setFocus();

    m_pressPos = pos;
    const bool ctrl = mods & Qt::ControlModifier;

    if (m_spaceHeld && ctrl) {
        m_drag = Drag::Zoom;
        m_dragAnchor = toCanvas(pos);
        m_dragStartZoom = m_zoom;
    } else if (m_spaceHeld || m_tool == Tool::Hand || button == Qt::MiddleButton) {
        m_drag = Drag::Pan;
        m_dragAnchor = toCanvas(pos);
    } else if (m_floating && button == Qt::LeftButton) {
        const Grab grab = floatHit(pos);
        if (grab == Grab::None) {
            commitFloating();   // tocar afuera confirma la imagen
        } else {
            m_drag = Drag::Float;
            m_floatGrab = grab;
            m_floatPress = toCanvas(pos);
            m_floatStartRect = m_floatRect;
            m_floatStartAngle = m_floatAngle;
        }
    } else if (button == Qt::LeftButton && (m_axisGrab = axisHit(pos)) != 0
               && (m_tool == Tool::Brush || m_tool == Tool::Eraser)) {
        m_drag = Drag::Axis;   // se arrastra el eje de simetría
    } else if (button == Qt::RightButton || m_tool == Tool::Eyedropper) {
        pickColor(pos);
    } else if (button == Qt::LeftButton && (m_tool == Tool::Select || m_tool == Tool::Lasso)) {
        m_drag = Drag::Select;
        m_selAnchor = toCanvas(pos);
        m_lasso = QPolygonF() << m_selAnchor;
        m_selBefore = m_doc->selection;
        // Sin teclas, una selección nueva reemplaza la anterior; con Shift se le suma y con Alt se le resta.
        m_selMode = (mods & Qt::ShiftModifier) ? SelectMode::Add
                  : (mods & Qt::AltModifier) ? SelectMode::Subtract : SelectMode::Replace;
        m_selBase = m_selMode == SelectMode::Replace ? QPainterPath() : m_selBefore;
        m_doc->selection = m_selBase;
    } else if (button == Qt::LeftButton && m_tool == Tool::Wand) {
        wandSelect(pos, mods);
    } else if (button == Qt::LeftButton && (m_tool == Tool::Brush || m_tool == Tool::Eraser || m_tool == Tool::Fill
                                            || m_tool == Tool::Shapes) && layerLocked()) {
        // capa bloqueada: no se dibuja
    } else if (button == Qt::LeftButton && m_tool == Tool::Fill) {
        floodFill(pos);
    } else if (button == Qt::LeftButton && m_tool == Tool::Shapes) {
        m_drag = Drag::Shape;
        m_shapeStart = m_shapeEndPos = toCanvas(pos);
    } else if (button == Qt::LeftButton) {
        m_erasing = m_tool == Tool::Eraser || eraserTip;
        const QPointF c = toCanvas(pos);
        if (mods & Qt::ShiftModifier) {
            m_drag = Drag::Line;
            m_lineStart = m_lineEnd = c;
            m_linePressure = pressure;
        } else {
            m_drag = Drag::Paint;
            m_doc->beginStroke();
            m_raw = m_smooth = m_lastRaw = c;
            m_rawPressure = m_smoothPressure = pressure;
            m_nextDabDistance = 0.0;
            m_points = {{c, pressure}};
            m_firstCurveDone = false;
            stampSegment(c, pressure, c, pressure);
            m_smoothClock.start();
            m_smoothTimer.start();
        }
    }
    updateCursor();
    update();
}

void Canvas::pointerMove(QPointF pos, double pressure) {
    switch (m_drag) {
    case Drag::Paint:
        m_raw = toCanvas(pos);
        m_rawPressure = pressure;
        if (m_smoothing <= 0.0 || m_erasing)
            smoothStep();   // sin suavizado: dibujar ya, sin esperar al timer
        break;
    case Drag::Line:
        m_lineEnd = snappedLineEnd(toCanvas(pos));
        m_linePressure = std::max(m_linePressure, pressure);
        update();
        break;
    case Drag::Shape:
        m_shapeEndPos = shapeEnd(toCanvas(pos), QApplication::keyboardModifiers() & Qt::ShiftModifier);
        update();
        break;
    case Drag::Axis:
        if (m_axisGrab == 1)
            m_axisX = std::round(toCanvas(pos).x());
        else
            m_axisY = std::round(toCanvas(pos).y());
        update();
        break;
    case Drag::Pan:
        m_origin = m_dragAnchor - pos / m_zoom;
        update();
        break;
    case Drag::Zoom: {
        // Derecha o arriba acerca; izquierda o abajo aleja. Anclado donde se hizo clic.
        const QPointF d = pos - m_pressPos;
        m_zoom = std::clamp(m_dragStartZoom * std::exp((d.x() - d.y()) * 0.01), kMinZoom, kMaxZoom);
        m_origin = m_dragAnchor - m_pressPos / m_zoom;
        update();
        emit zoomChanged(m_zoom);
        break;
    }
    case Drag::Float: {
        const QPointF cur = toCanvas(pos);
        const QPointF c0 = m_floatStartRect.center();
        const bool shift = QApplication::keyboardModifiers() & Qt::ShiftModifier;
        if (m_floatGrab == Grab::Move) {
            m_floatRect = m_floatStartRect.translated(cur - m_floatPress);
        } else if (m_floatGrab == Grab::Rotate) {
            // El ángulo cambia lo que el puntero giró alrededor del centro (Shift: de a 15°).
            const double a0 = std::atan2(m_floatPress.y() - c0.y(), m_floatPress.x() - c0.x());
            const double a1 = std::atan2(cur.y() - c0.y(), cur.x() - c0.x());
            double degrees = m_floatStartAngle + (a1 - a0) * 180.0 / std::numbers::pi;
            if (shift)
                degrees = std::round(degrees / kSnapDegrees) * kSnapDegrees;
            m_floatAngle = degrees;
        } else {
            // Se escala desde la esquina opuesta, que queda fija en pantalla aunque la imagen esté girada.
            const double sx = (m_floatGrab == Grab::TopRight || m_floatGrab == Grab::BottomRight) ? 1 : -1;
            const double sy = (m_floatGrab == Grab::BottomLeft || m_floatGrab == Grab::BottomRight) ? 1 : -1;
            const QSizeF s0 = m_floatStartRect.size();
            QTransform rot;
            rot.rotate(m_floatStartAngle);
            const QPointF anchor = c0 + rot.map(QPointF(-sx * s0.width() / 2, -sy * s0.height() / 2));
            const QPointF v = rot.inverted().map(cur - anchor);   // el puntero, en el marco de la imagen
            double w = std::max(8.0, sx * v.x());
            double h = std::max(8.0, sy * v.y());
            if (!shift) {
                // Mantiene la proporción (con Shift se deforma libremente).
                const double s = std::max(w / s0.width(), h / s0.height());
                w = s0.width() * s;
                h = s0.height() * s;
            }
            const QPointF center = anchor + rot.map(QPointF(sx * w / 2, sy * h / 2));
            m_floatRect = QRectF(center.x() - w / 2, center.y() - h / 2, w, h);
        }
        update();
        break;
    }
    case Drag::Select: {
        const QPointF cur = toCanvas(pos);
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        if (m_tool == Tool::Select) {
            path.addRect(QRectF(m_selAnchor, cur).normalized());
        } else {
            m_lasso << cur;
            path.addPolygon(m_lasso);
            path.closeSubpath();
        }
        m_doc->selection = combinedSelection(path);
        update();
        break;
    }
    case Drag::None:
        break;
    }
}

void Canvas::pointerUp() {
    if (m_drag == Drag::Paint) {
        m_smoothTimer.stop();
        finishStroke();
        m_doc->endStroke();
    } else if (m_drag == Drag::Line) {
        m_doc->beginStroke();
        m_nextDabDistance = 0.0;
        stampSegment(m_lineStart, m_linePressure, m_lineEnd, m_linePressure);
        m_doc->endStroke();
    }
    if (m_drag == Drag::Shape)
        commitShape();
    if (m_drag == Drag::Select) {
        const QRectF r = m_doc->selection.boundingRect();
        if (r.width() * m_zoom < 4 || r.height() * m_zoom < 4)
            m_doc->selection = m_selMode == SelectMode::Replace ? QPainterPath()   // un toque sin arrastrar quita la selección
                                                                : m_selBefore;
        if (m_doc->selection != m_selBefore)
            m_doc->pushSelectionChange(m_selBefore);
    }
    m_drag = Drag::None;
    updateCursor();
    update();
}

void Canvas::updateCursor() {
    if (m_drag == Drag::Pan)
        setCursor(Qt::ClosedHandCursor);
    else if (m_drag == Drag::Zoom || (m_spaceHeld && (QApplication::keyboardModifiers() & Qt::ControlModifier)))
        setCursor(Qt::SizeHorCursor);
    else if (m_spaceHeld || m_tool == Tool::Hand)
        setCursor(Qt::OpenHandCursor);
    else
        setCursor(Qt::CrossCursor);
}

// La lupa va arriba a la izquierda del puntero; si no entra, pasa al otro lado.
QRect Canvas::loupeRect() const {
    const int off = kLoupeSize / 2 + 26;
    int cx = int(m_hoverPos.x()) - off, cy = int(m_hoverPos.y()) - off;
    if (cx < kLoupeSize / 2 + 4)
        cx = int(m_hoverPos.x()) + off;
    if (cy < kLoupeSize / 2 + 4)
        cy = int(m_hoverPos.y()) + off;
    return QRect(cx - kLoupeSize / 2, cy - kLoupeSize / 2, kLoupeSize, kLoupeSize);
}

// Lupa: muestra ampliados los píxeles alrededor del puntero y el color del del medio
// (el que va a tomar el cuentagotas), con su código hex.
void Canvas::drawLoupe(QPainter& p) {
    const QPointF c = toCanvas(m_hoverPos);
    const QPoint center(int(std::floor(c.x())), int(std::floor(c.y())));
    const int half = kLoupeCells / 2;
    const QImage pixels = m_doc->render(QRect(center.x() - half, center.y() - half, kLoupeCells, kLoupeCells), m_paper)
                              .convertToFormat(QImage::Format_RGB32);
    const QRect box = loupeRect();
    const double cell = double(kLoupeSize) / kLoupeCells;

    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    QPainterPath circle;
    circle.addEllipse(box);
    p.setClipPath(circle);
    for (int y = 0; y < kLoupeCells; ++y)
        for (int x = 0; x < kLoupeCells; ++x)
            p.fillRect(QRectF(box.x() + x * cell, box.y() + y * cell, cell + 1, cell + 1), QColor(pixels.pixel(x, y)));
    p.setClipping(false);

    // El píxel del medio, resaltado, y el aro de la lupa (blanco por fuera, oscuro por dentro).
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF mid(box.x() + half * cell, box.y() + half * cell, cell, cell);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 3));
    p.drawRect(mid);
    p.setPen(QPen(QColor(30, 30, 30), 1.2));
    p.drawRect(mid);
    p.setPen(QPen(Qt::white, 4));
    p.drawEllipse(box);
    p.setPen(QPen(QColor(30, 30, 30), 1.5));
    p.drawEllipse(box);

    // Etiqueta con el código del color, debajo de la lupa.
    const QColor picked(pixels.pixel(half, half));
    const QString label = picked.name().toUpper();
    QFont font = p.font();
    font.setPixelSize(14);
    p.setFont(font);
    const QRect text(box.center().x() - 42, box.bottom() + 6, 84, 24);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(30, 30, 30, 220));
    p.drawRoundedRect(text, 8, 8);
    p.setPen(Qt::white);
    p.drawText(text, Qt::AlignCenter, label);
    p.restore();
}

// Zona de pantalla que ocupa el contorno del pincel alrededor del puntero.
QRect Canvas::ringRect() const {
    if (m_tool == Tool::Eyedropper)
        return loupeRect().adjusted(-8, -8, 8, 36);   // la lupa y su etiqueta
    const bool erasing = m_drag == Drag::Paint ? m_erasing : m_tool == Tool::Eraser;
    const double r = (erasing ? m_eraserSize : m_brushSize) / 2.0 * m_zoom + 4.0;
    return QRectF(m_hoverPos.x() - r, m_hoverPos.y() - r, 2 * r, 2 * r).toAlignedRect();
}

// Mueve el contorno del pincel y repinta SOLO donde estaba y donde queda.
// El widget no se borra solo entre repintados (WA_OpaquePaintEvent), así que si
// no se invalida la posición vieja, el círculo queda "pegado" en pantalla.
void Canvas::setHover(QPointF pos, bool valid) {
    QRect dirty = m_hoverValid ? ringRect() : QRect();
    m_hoverPos = pos;
    m_hoverValid = valid;
    if (valid)
        dirty |= ringRect();
    if (!dirty.isNull())
        update(dirty);
    if (valid && !m_floating && m_drag == Drag::None && (m_mirrorV || m_mirrorH)
        && (m_tool == Tool::Brush || m_tool == Tool::Eraser) && !m_spaceHeld) {
        const int hit = axisHit(pos);
        if (hit)
            setCursor(hit == 1 ? Qt::SizeHorCursor : Qt::SizeVerCursor);
        else
            updateCursor();
    }
    if (valid && m_floating && m_drag == Drag::None) {
        switch (floatHit(pos)) {
        case Grab::TopLeft:
        case Grab::BottomRight: setCursor(Qt::SizeFDiagCursor); break;
        case Grab::TopRight:
        case Grab::BottomLeft: setCursor(Qt::SizeBDiagCursor); break;
        case Grab::Move: setCursor(Qt::SizeAllCursor); break;
        case Grab::Rotate: setCursor(rotateCursor()); break;
        case Grab::None: setCursor(Qt::CrossCursor); break;
        }
    }
}

QRectF Canvas::floatWidgetRect() const {
    return QRectF(toWidget(m_floatRect.topLeft()), toWidget(m_floatRect.bottomRight()));
}

// Esquinas primero (con un radio grande, pensado para el lápiz), después el interior.
Canvas::Grab Canvas::floatHit(QPointF w) const {
    const QRectF r = floatWidgetRect();
    // El punto se pasa al marco de la imagen sin rotar: así las cuentas son las de siempre.
    const QPointF local = r.center() + QTransform().rotate(-m_floatAngle).map(w - r.center());
    const std::pair<Grab, QPointF> corners[] = {
        {Grab::TopLeft, r.topLeft()}, {Grab::TopRight, r.topRight()},
        {Grab::BottomLeft, r.bottomLeft()}, {Grab::BottomRight, r.bottomRight()},
    };
    // En imágenes chicas el radio se achica, para que quede centro por donde agarrarlas y moverlas.
    const double radius = std::clamp(0.35 * std::min(r.width(), r.height()), 6.0, kHandleHit);
    Grab best = Grab::None;
    double bestDist = radius;
    double nearest = 1e9;
    for (const auto& [grab, corner] : corners) {
        const double d = QLineF(local, corner).length();
        nearest = std::min(nearest, d);
        if (d < bestDist) {
            bestDist = d;
            best = grab;
        }
    }
    if (best != Grab::None)
        return best;
    if (r.contains(local))
        return Grab::Move;
    // Un poco más afuera de una esquina: rotar.
    return nearest < radius + kRotateRing ? Grab::Rotate : Grab::None;
}

// ---------------------------------------------------------------- eventos Qt

void Canvas::tabletEvent(QTabletEvent* event) {
    // Sobre un panel flotante el lápiz no es para dibujar: se ignora el evento
    // para que Qt lo convierta en un clic de mouse y el botón lo reciba.
    // (Si ya hay un trazo en curso, se sigue dibujando aunque pase sobre un panel.)
    // Un toque que empezó sobre un panel (por ejemplo arrastrando un slider) sigue
    // siendo del panel hasta que se levanta el lápiz, aunque se salga de él.
    const bool overPanel = childAt(event->position().toPoint()) != nullptr;
    if (m_tabletOnPanel || (m_drag == Drag::None && !m_tabletDown && overPanel)) {
        if (event->type() == QEvent::TabletPress)
            m_tabletOnPanel = true;
        else if (event->type() == QEvent::TabletRelease && event->buttons() == Qt::NoButton)
            m_tabletOnPanel = false;
        setHover(m_hoverPos, false);
        event->ignore();
        return;
    }

    const bool eraserTip = event->pointerType() == QPointingDevice::PointerType::Eraser;
    setHover(event->position(), true);

    switch (event->type()) {
    case QEvent::TabletPress:
        if (m_drag == Drag::None) {
            m_tabletDown = true;
            pointerDown(event->position(), event->pressure(), event->button(), event->modifiers(), eraserTip);
        }
        break;
    case QEvent::TabletMove:
        if (m_drag != Drag::None)
            pointerMove(event->position(), event->pressure());
        break;
    case QEvent::TabletRelease:
        if (event->buttons() == Qt::NoButton) {
            pointerUp();
            m_tabletDown = false;
        }
        break;
    default:
        break;
    }
    event->accept();   // aceptado: Qt no genera además eventos de mouse
}

void Canvas::mousePressEvent(QMouseEvent* event) {
    if (!m_tabletDown)
        pointerDown(event->position(), 1.0, event->button(), event->modifiers(), false);
}

void Canvas::mouseMoveEvent(QMouseEvent* event) {
    if (m_tabletDown)
        return;
    setHover(event->position(), true);
    if (m_drag != Drag::None)
        pointerMove(event->position(), 1.0);
}

void Canvas::mouseReleaseEvent(QMouseEvent* event) {
    if (!m_tabletDown && event->buttons() == Qt::NoButton)
        pointerUp();
}

void Canvas::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        setZoomAt(m_zoom * std::pow(1.0015, event->angleDelta().y()), event->position());
    } else {
        const QPointF delta = !event->pixelDelta().isNull() ? QPointF(event->pixelDelta())
                                                            : QPointF(event->angleDelta()) / 2.0;
        m_origin -= delta / m_zoom;
        update();
    }
    event->accept();
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    if (!m_floating && hasSelection()) {
        if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
            deleteSelection();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            deselect();
            event->accept();
            return;
        }
    }
    if (m_floating && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        commitFloating();
        event->accept();
        return;
    }
    if (m_floating && event->key() == Qt::Key_Escape) {
        cancelFloating();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space) {
        if (!event->isAutoRepeat()) {
            m_spaceHeld = true;
            updateCursor();
            update();
        }
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Control)
        updateCursor();
    QWidget::keyPressEvent(event);
}

void Canvas::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space) {
        if (!event->isAutoRepeat()) {
            m_spaceHeld = false;
            updateCursor();
            update();
        }
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Control)
        updateCursor();
    QWidget::keyReleaseEvent(event);
}

void Canvas::enterEvent(QEnterEvent* event) {
    if (!QApplication::activePopupWidget() && !(QApplication::focusWidget()
            && QApplication::focusWidget()->inherits("QLineEdit")))
        setFocus();
    QWidget::enterEvent(event);
}

void Canvas::leaveEvent(QEvent* event) {
    setHover(m_hoverPos, false);
    QWidget::leaveEvent(event);
}

void Canvas::focusOutEvent(QFocusEvent* event) {
    // Si se pierde el foco con espacio apretado nunca llega el "soltar".
    m_spaceHeld = false;
    updateCursor();
    QWidget::focusOutEvent(event);
}

// ---------------------------------------------------------------- acciones

void Canvas::pasteImage(const QImage& source) {
    commitFloating();   // si ya había una imagen flotando, se confirma antes
    m_floatImage = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    // Entra en pantalla: como mucho el 80% de la vista, centrada. Se conserva la
    // imagen original, así que al agrandarla después no se pierde calidad.
    QSizeF size = m_floatImage.size();
    const QSizeF maxSize = QSizeF(this->size()) / m_zoom * 0.8;
    if (size.width() > maxSize.width() || size.height() > maxSize.height())
        size.scale(maxSize, Qt::KeepAspectRatio);
    const QPointF center = toCanvas(QRectF(rect()).center());
    m_floatRect = QRectF(center.x() - size.width() / 2, center.y() - size.height() / 2, size.width(), size.height());
    m_floating = true;
    emit floatingChanged(true);
    update();
}

void Canvas::clearFloating() {
    m_floating = false;
    m_floatImage = QImage();
    m_floatTarget.reset();
    m_floatAngle = 0.0;
    m_floatSelection = QPainterPath();
    if (m_drag == Drag::Float)
        m_drag = Drag::None;
    updateCursor();
    emit floatingChanged(false);
    update();
}

void Canvas::cancelFloating() {
    if (!m_floating)
        return;
    if (m_floatTarget)
        m_doc->abortStroke();   // era una transformación: la capa vuelve a como estaba
    clearFloating();
}

// ---- selección

void Canvas::deselect() {
    if (m_doc->selection.isEmpty() || m_floating || m_drag != Drag::None)
        return;
    const QPainterPath before = m_doc->selection;
    m_doc->selection = QPainterPath();
    m_doc->pushSelectionChange(before);   // se puede deshacer
    update();
}

// Ctrl+A: selecciona todo lo que hay dibujado en la capa actual (para moverlo, borrarlo,
// copiarlo…). No es lo mismo que Ctrl+T: eso transforma; esto solo selecciona.
void Canvas::selectAll() {
    if (m_floating || m_drag != Drag::None)
        return;
    const QRect bounds = Document::layerBounds(m_doc->currentLayer());
    if (bounds.isNull())
        return;
    const QPainterPath before = m_doc->selection;
    QPainterPath all;
    all.addRect(bounds);
    m_doc->selection = all;
    m_doc->pushSelectionChange(before);
    update();
}

QRect Canvas::selectionWidgetRect() const {
    const QRectF b = m_doc->selection.boundingRect();
    return QRectF(toWidget(b.topLeft()), toWidget(b.bottomRight())).toAlignedRect().adjusted(-4, -4, 4, 4);
}

QRect Canvas::selectionContentBounds(const Layer& layer) const {
    return m_doc->selection.boundingRect().toAlignedRect().intersected(Document::layerBounds(layer));
}

// Copia los píxeles de la capa que caen dentro de la selección. El borde se suaviza
// usando la forma de la selección como máscara (DestinationIn).
QImage Canvas::liftSelection(const Layer& layer, const QRect& bounds) const {
    QImage img(bounds.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    for (const auto& [key, tile] : layer.tiles)
        p.drawImage(tileRect(key).topLeft() - bounds.topLeft(), tile);
    // La máscara es una imagen con la selección dibujada en blanco (con bordes suaves).
    // Hay que aplicarla sobre TODA la imagen: una operación de composición solo afecta
    // lo que se dibuja, así que con un simple fillPath lo de afuera de la selección quedaría.
    QImage mask(bounds.size(), QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    {
        QPainter mp(&mask);
        mp.setRenderHint(QPainter::Antialiasing);
        mp.fillPath(m_doc->selection.translated(-bounds.topLeft()), Qt::white);
    }
    p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    p.drawImage(0, 0, mask);
    return img;
}

// Borra de la capa lo que está dentro de la selección. Hay que llamarlo con un
// trazo de deshacer abierto (beginStroke): cada tile se guarda antes de tocarlo.
void Canvas::eraseSelection(Layer& layer, const QRect& bounds) {
    const TileKey t0 = tileAt(bounds.topLeft());
    const TileKey t1 = tileAt(bounds.bottomRight());
    for (int ty = t0.y; ty <= t1.y; ++ty) {
        for (int tx = t0.x; tx <= t1.x; ++tx) {
            const TileKey key{tx, ty};
            if (!layer.tile(key))
                continue;
            m_doc->touchTile(key);
            QPainter p(&layer.tileOrCreate(key));
            p.setRenderHint(QPainter::Antialiasing);
            p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            p.fillPath(m_doc->selection.translated(-tileRect(key).topLeft()), Qt::black);
        }
    }
}

QImage Canvas::copySelection() {
    const Layer& layer = m_doc->currentLayer();
    if (m_doc->selection.isEmpty()) {
        // Sin selección se copia toda la capa (para pegarla en otra parte o en otro documento).
        const QRect all = Document::layerBounds(layer);
        if (all.isNull())
            return {};
        QImage img(all.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        for (const auto& [key, tile] : layer.tiles)
            p.drawImage(tileRect(key).topLeft() - all.topLeft(), tile);
        return img;
    }
    const QRect bounds = selectionContentBounds(layer);
    return bounds.isNull() ? QImage() : liftSelection(layer, bounds);
}

// Espeja lo seleccionado (o toda la capa si no hay selección) en su lugar. Reusa la
// transformación libre: se levanta, se da vuelta la imagen y se confirma, en un solo paso de deshacer.
void Canvas::flipFloating(bool horizontal) {
    if (!m_floating || m_drag != Drag::None)
        return;
    m_floatImage = m_floatImage.mirrored(horizontal, !horizontal);
    m_floatAngle = -m_floatAngle;   // un espejo en pantalla invierte también el giro
    if (!m_floatSelection.isEmpty()) {
        const QPointF c = m_floatOrigRect.center();
        QTransform flip;
        flip.translate(c.x(), c.y());
        flip.scale(horizontal ? -1 : 1, horizontal ? 1 : -1);
        flip.translate(-c.x(), -c.y());
        m_floatSelection = flip.map(m_floatSelection);
    }
    update();
}

void Canvas::flipSelection(bool horizontal) {
    if (m_floating || m_drag != Drag::None)
        return;
    transformLayer();
    if (!m_floating)
        return;   // no había nada
    m_floatImage = m_floatImage.mirrored(horizontal, !horizontal);
    if (!m_floatSelection.isEmpty()) {
        const QPointF c = m_floatOrigRect.center();
        QTransform flip;
        flip.translate(c.x(), c.y());
        flip.scale(horizontal ? -1 : 1, horizontal ? 1 : -1);
        flip.translate(-c.x(), -c.y());
        m_floatSelection = flip.map(m_floatSelection);   // la selección se espeja junto con los píxeles
    }
    commitFloating();
}

void Canvas::deleteSelection() {
    if (m_doc->selection.isEmpty() || m_floating || m_drag != Drag::None || layerLocked())
        return;
    Layer& layer = m_doc->currentLayer();
    const QRect bounds = selectionContentBounds(layer);
    if (bounds.isNull())
        return;
    m_doc->beginStroke();
    eraseSelection(layer, bounds);
    m_doc->endStroke();
    update();
}

// Ctrl+T: levanta el contenido de la capa actual como imagen flotante: solo lo que
// está dentro de la selección, o todo si no hay selección.
// Mientras flota, ese contenido ya no está en la capa y el trazo de deshacer sigue
// abierto: al confirmar se vuelve a pintar en la misma capa y todo cuenta como UN paso.
void Canvas::transformLayer() {
    if (m_floating || m_drag != Drag::None || layerLocked())
        return;
    const std::shared_ptr<Layer> layer = m_doc->layers[m_doc->current];
    const bool partial = !m_doc->selection.isEmpty();
    const QRect bounds = partial ? selectionContentBounds(*layer) : Document::layerBounds(*layer);
    if (bounds.isNull())
        return;   // no hay nada que transformar

    QImage img;
    if (partial) {
        img = liftSelection(*layer, bounds);
    } else {
        img = QImage(bounds.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        for (const auto& [key, tile] : layer->tiles)
            p.drawImage(tileRect(key).topLeft() - bounds.topLeft(), tile);
    }

    m_doc->beginStroke();
    if (partial) {
        eraseSelection(*layer, bounds);
        m_floatSelection = m_doc->selection;   // la selección acompaña a la transformación
    } else {
        for (const auto& entry : layer->tiles)
            m_doc->touchTile(entry.first);   // guarda el original de cada tile
        layer->tiles.clear();
    }

    m_floatTarget = layer;
    m_floatImage = img;
    m_floatRect = bounds;
    m_floatOrigRect = bounds;
    m_floating = true;
    emit floatingChanged(true);
    update();
}

// Pasa la imagen flotante a píxeles: en una capa nueva si venía del portapapeles, o
// de vuelta en su capa si se estaba transformando.
void Canvas::commitFloating() {
    if (!m_floating)
        return;
    QRect target;
    QImage img;
    if (std::abs(m_floatAngle) < 0.01) {
        target = QRect(qRound(m_floatRect.x()), qRound(m_floatRect.y()),
                       std::max(1, qRound(m_floatRect.width())), std::max(1, qRound(m_floatRect.height())));
        img = m_floatImage.size() == target.size()
            ? m_floatImage
            : m_floatImage.scaled(target.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    } else {
        // Girada: se dibuja sobre una imagen del tamaño del rectángulo que la contiene.
        const QPointF c = m_floatRect.center();
        const QRectF local(-m_floatRect.width() / 2, -m_floatRect.height() / 2, m_floatRect.width(), m_floatRect.height());
        QTransform rot;
        rot.translate(c.x(), c.y());
        rot.rotate(m_floatAngle);
        target = rot.mapRect(local).toAlignedRect();
        img = QImage(target.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.translate(c - target.topLeft());
        p.rotate(m_floatAngle);
        p.drawImage(local, m_floatImage);
    }
    // Si se transformaba una selección, la selección se mueve/escala/gira igual que la imagen.
    QPainterPath movedSelection;
    if (!m_floatSelection.isEmpty()) {
        QTransform tr;
        tr.translate(m_floatRect.center().x(), m_floatRect.center().y());
        tr.rotate(m_floatAngle);
        tr.scale(m_floatRect.width() / m_floatOrigRect.width(), m_floatRect.height() / m_floatOrigRect.height());
        tr.translate(-m_floatOrigRect.center().x(), -m_floatOrigRect.center().y());
        movedSelection = tr.map(m_floatSelection);
    }
    std::shared_ptr<Layer> layer = m_floatTarget;
    clearFloating();
    const QPainterPath selectionBefore = m_doc->selection;
    if (!movedSelection.isEmpty())
        m_doc->selection = movedSelection;   // limpia el estado flotante (y avisa a la interfaz)

    if (!layer) {
        m_doc->addLayer(T("Image"), false);   // pegar se deshace de a un paso: quita los píxeles
        m_doc->beginStroke();
        layer = m_doc->layers[m_doc->current];
    }
    const TileKey t0 = tileAt(target.topLeft());
    const TileKey t1 = tileAt(target.bottomRight());
    for (int ty = t0.y; ty <= t1.y; ++ty) {
        for (int tx = t0.x; tx <= t1.x; ++tx) {
            const TileKey key{tx, ty};
            m_doc->touchTile(key);
            QPainter p(&layer->tileOrCreate(key));
            p.drawImage(target.topLeft() - tileRect(key).topLeft(), img);
        }
    }
    m_doc->endStroke(movedSelection.isEmpty() ? nullptr : &selectionBefore);
    emit layersChanged();
    update();
}

void Canvas::undo() {
    if (m_drag == Drag::None && !m_floating && m_doc->undo()) {
        emit layersChanged();   // por si se deshizo agregar/borrar una capa
        update();
    }
}

void Canvas::redo() {
    if (m_drag == Drag::None && !m_floating && m_doc->redo()) {
        emit layersChanged();
        update();
    }
}

void Canvas::exportPng(const QString& path) {
    const QRect bounds = m_doc->bounds();
    if (bounds.isNull())
        return;
    m_doc->render(bounds.adjusted(-20, -20, 20, 20), m_paper).save(path, "PNG");
}

// PDF de una sola página, del tamaño de lo dibujado (más un margen), con el fondo liso del tema.
// Cada píxel del lienzo es 1/96 de pulgada: 100% de zoom se ve del mismo tamaño que en pantalla.
bool Canvas::exportPdf(const QString& path) {
    const QRect bounds = m_doc->bounds();
    if (bounds.isNull())
        return false;
    const QRect area = bounds.adjusted(-20, -20, 20, 20);
    const QImage img = m_doc->render(area, m_paper);

    QPdfWriter pdf(path);
    pdf.setResolution(96);
    pdf.setPageSize(QPageSize(QSizeF(area.width(), area.height()) * 25.4 / 96.0, QPageSize::Millimeter));
    pdf.setPageMargins(QMarginsF(0, 0, 0, 0));
    pdf.setTitle(QStringLiteral("Tintarella"));
    pdf.setCreator(QStringLiteral("Tintarella"));
    QPainter p(&pdf);
    if (!p.isActive())
        return false;
    p.drawImage(QRect(0, 0, pdf.width(), pdf.height()), img);
    return p.end();
}
