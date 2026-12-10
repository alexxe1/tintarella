#include "Canvas.h"

#include "I18n.h"

#include <QApplication>
#include <QMessageBox>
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
constexpr double kSnapDegrees = 15.0;          // angle steps for shapes and rotation (Shift)
constexpr double kLineSnapDegrees = 45.0;      // angle steps of the brush's Shift line
constexpr double kMaxLagPx = 16.0;             // how far (screen px) the brush may lag behind the pen at maximum smoothing
constexpr double kCatchUpMs = 90.0;            // with the pen still, the brush catches up in about this time
constexpr double kHandleHit = 30.0;            // radius (screen px) to grab a corner
constexpr double kHandleSize = 22.0;
constexpr int kShapeBody = 100;               // "handle" index meaning: move the whole shape
constexpr double kRotateRing = 56.0;           // width of the rotation zone, just outside each corner

// Rotation cursor: a curved arrow (white outside, dark inside, so it shows on any background).
QCursor rotateCursor() {
    static const QCursor cursor = [] {
        QPixmap pm(32, 32);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF arc(7, 7, 18, 18);
        const QPointF end(16 + 9 * std::cos(310 * std::numbers::pi / 180), 16 - 9 * std::sin(310 * std::numbers::pi / 180));
        const QPointF dir(0.766, -0.643), perp(0.643, 0.766);   // direction of the arc at its end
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
constexpr double kAxisHit = 20.0;               // how close (px) a touch must be to grab a mirror axis
constexpr int kLoupeSize = 132;                // diameter of the eyedropper magnifier
constexpr int kLoupeCells = 11;                // pixels it shows (11x11)
constexpr double kPatternSpacing = 32.0;       // background pattern spacing (canvas px)

// Result of a flood fill: the mask (1 = belongs to the area) and its bounding box.
struct FloodResult {
    std::vector<unsigned char> mask;
    int w = 0, h = 0;
    int minX = 0, minY = 0, maxX = -1, maxY = -1;
    bool touchesBorder = false;   // the area reaches the image border (it is not closed)
    bool empty() const { return maxX < 0; }
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && mask[size_t(y) * w + x]; }
};

// Scanline fill: horizontal runs are stacked instead of single pixels.
// A pixel belongs to the area if no channel (alpha included) differs from the seed by more than `tol`.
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
            bool inRun = false;   // one starting point per run of the neighboring row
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

    // Smoothing advances at a fixed rate, independent of how many events the tablet sends.
    // This way the brush keeps catching up with the pen even when it stops.
    m_smoothTimer.setTimerType(Qt::PreciseTimer);
    m_smoothTimer.setInterval(4);
    connect(&m_smoothTimer, &QTimer::timeout, this, &Canvas::smoothStep);

    m_origin = QPointF(-200, -150);

    // Subtle animation of the selection border (only the selection area is repainted).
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

// ---------------------------------------------------------------- tools

void Canvas::setTool(Tool tool) {
    if (tool != Tool::Shapes && tool != Tool::Text)
        commitFloating();   // a pending shape (or floating image) is confirmed when the tool changes
    if (tool != Tool::Text)
        commitText();
    if (tool != Tool::Shapes && m_shapePending)
        commitShape();
    if (tool == Tool::Eyedropper && m_tool != Tool::Eyedropper)
        m_prevTool = m_tool;
    m_tool = tool;
    updateCursor();
    update();
    emit toolChanged(tool);
}

void Canvas::setColor(const QColor& color) {
    m_color = color;
    if (m_textEditing && m_textBox.color != color) {
        m_textBox.color = color;
        m_doc->updateText(m_textBox);
        update();
    }
}

// ---------------------------------------------------------------- text

void Canvas::setTextSize(int px) {
    m_textSize = std::clamp(px, 6, 400);
    if (m_textEditing) {
        m_textBox.size = m_textSize;
        m_doc->updateText(m_textBox);
        update();
    }
}

QString Canvas::textFamily() const {
    const QString family = m_textEditing ? m_textBox.family : m_textFamily;
    return family.isEmpty() ? QFont().family() : family;
}

void Canvas::setTextFamily(const QString& family) {
    m_textFamily = family;
    if (m_textEditing && m_textBox.family != family) {
        m_textBox.family = family;
        m_doc->updateText(m_textBox);
        update();
    }
}

void Canvas::setEditedText(const QString& text) {
    if (!m_textEditing || m_textBox.text == text)
        return;
    m_textBox.text = text;
    m_doc->updateText(m_textBox);
    update();
}

QRect Canvas::editedTextRect() const {
    const QRectF r = Document::textBounds(m_textBox);
    return QRectF(toWidget(r.topLeft()), toWidget(r.bottomRight())).toAlignedRect();
}

std::shared_ptr<Layer> Canvas::textLayerAt(QPointF widgetPos) const {
    const QPointF c = toCanvas(widgetPos);
    const double pad = 8.0 / m_zoom;
    for (auto it = m_doc->layers.rbegin(); it != m_doc->layers.rend(); ++it) {
        const auto& layer = *it;
        if (layer->visible && !layer->locked && layer->text
            && Document::textBounds(*layer->text).adjusted(-pad, -pad, pad, pad).contains(c))
            return layer;
    }
    return nullptr;
}

// A tap on a text edits it, dragging moves it; a tap elsewhere starts a new text there.
void Canvas::textPress(QPointF widgetPos) {
    const auto hit = textLayerAt(widgetPos);
    if (m_textEditing && hit != m_textLayer)
        commitText();   // tapping away confirms the text being edited
    if (hit) {
        m_drag = Drag::TextMove;
        m_textLayer = hit;
        m_textMoved = false;
        m_textGrabPress = toCanvas(widgetPos);
        m_textGrabPos = hit->text->pos;
        return;
    }
    // New text layer, above the current one.
    const int index = m_doc->addLayer(T("Text"), false);
    const auto layer = m_doc->layers[index];
    TextBox box;
    box.pos = toCanvas(widgetPos) - QPointF(0, m_textSize * 0.5);   // the first line sits on the tap
    box.size = m_textSize;
    box.color = m_color;
    box.family = m_textFamily;
    layer->text = box;
    m_doc->beginTextEdit(layer);
    startTextEdit(layer, true);
}

void Canvas::startTextEdit(const std::shared_ptr<Layer>& layer, bool isNew) {
    m_textLayer = layer;
    m_textNew = isNew;
    m_textEditing = true;
    m_textBox = *layer->text;
    m_textBefore = m_textBox.text;
    if (!isNew)
        m_doc->beginTextEdit(layer);   // a new one already began when it was created
    m_doc->current = int(std::find(m_doc->layers.begin(), m_doc->layers.end(), layer) - m_doc->layers.begin());
    emit layersChanged();
    emit textEditStarted(m_textBox.text, qRound(m_textBox.size));
    emit floatingChanged(true);   // shows the confirm / cancel buttons
    update();
}

void Canvas::commitText() {
    if (!m_textEditing)
        return;
    m_textEditing = false;
    const auto layer = std::exchange(m_textLayer, nullptr);
    if (m_textBox.text.trimmed().isEmpty()) {
        // Nothing written: the layer goes away (a new one leaves no trace in the history).
        m_doc->abortTextEdit();
        if (m_textNew) {
            m_doc->removeLayerWithoutUndo(layer);
        } else {
            const auto it = std::find(m_doc->layers.begin(), m_doc->layers.end(), layer);
            if (it != m_doc->layers.end())
                m_doc->removeLayer(int(it - m_doc->layers.begin()));
        }
    } else {
        // The layer is named after its first line (unless the user renamed it).
        auto nameFor = [](const QString& text) {
            QString name = text.section(QLatin1Char('\n'), 0, 0).trimmed();
            return name.size() > 24 ? name.left(23) + QStringLiteral("…") : name;
        };
        if (m_textNew || layer->name == nameFor(m_textBefore))
            layer->name = nameFor(m_textBox.text);
        m_doc->endTextEdit(m_textNew);
    }
    emit textEditEnded();
    emit floatingChanged(false);
    emit layersChanged();
    update();
}

void Canvas::cancelText() {
    if (!m_textEditing)
        return;
    m_textEditing = false;
    const auto layer = std::exchange(m_textLayer, nullptr);
    m_doc->abortTextEdit();
    if (m_textNew)
        m_doc->removeLayerWithoutUndo(layer);
    emit textEditEnded();
    emit floatingChanged(false);
    emit layersChanged();
    update();
}

void Canvas::setBrushSize(int px) { m_brushSize = std::clamp(px, 1, 500); update(); }
void Canvas::setEraserSize(int px) { m_eraserSize = std::clamp(px, 1, 500); update(); }
void Canvas::setSmoothing(double amount) { m_smoothing = std::clamp(amount, 0.0, 1.0); }
void Canvas::setPressureSensitivity(double amount) { m_pressureSensitivity = std::clamp(amount, 0.0, 1.0); }
void Canvas::setMirror(bool vertical, bool horizontal) {
    // When turned on, the axis appears at the center of the view.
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

// ---------------------------------------------------------------- view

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

// ---------------------------------------------------------------- drawing on screen

void Canvas::drawBackground(QPainter& p, const QRectF& area) {
    if (m_background == Background::Plain)
        return;

    // If the pattern gets too tight when zooming out, the spacing is doubled.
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

    // Each tile is drawn into a whole-pixel rectangle computed from its corners,
    // so neighboring tiles share an edge and no hairline gaps appear.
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

    // Mirror mode axes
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

    // Floating image: the image, a dashed frame and a big handle on each corner
    if (m_floating) {
        const QRectF r = floatWidgetRect();
        p.save();
        p.translate(r.center());   // everything (image, frame and handles) rotates around the center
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

    // Selection: soft fill + white border with a dashed dark stroke (visible on any background)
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
        dashed.setDashOffset(m_antsOffset);   // the border slowly "walks"
        p.setPen(dashed);
        p.drawPath(outline);
    }

    // Shift held before touching: a cross through the pointer (horizontal and vertical guides)
    if (shiftGuideVisible()) {
        p.save();
        QPen guide(m_accent, 1.5, Qt::DashLine);
        guide.setDashPattern({6, 5});
        p.setPen(guide);
        p.drawLine(QPointF(0, m_hoverPos.y()), QPointF(width(), m_hoverPos.y()));
        p.drawLine(QPointF(m_hoverPos.x(), 0), QPointF(m_hoverPos.x(), height()));
        p.restore();
    }
    // Straight line: a thin guide across the whole view, so you see where the line is heading
    if (m_drag == Drag::Line) {
        const QPointF a = toWidget(m_lineStart), b = toWidget(m_lineEnd);
        const QPointF d = b - a;
        const double len = std::hypot(d.x(), d.y());
        if (len > 2.0) {
            const QPointF reach = d / len * std::hypot(width(), height()) * 2.0;   // longer than the view
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            QPen guide(m_accent, 1.5, Qt::DashLine);
            guide.setDashPattern({6, 5});
            p.setPen(guide);
            p.drawLine(a - reach, a + reach);
            p.restore();
        }
    }
    // Straight line preview
    if (m_drag == Drag::Line) {
        const QColor c = m_erasing ? QColor(200, 200, 200, 160) : m_color;
        p.setPen(QPen(c, 2.0 * dabRadius(m_linePressure) * m_zoom, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(toWidget(m_lineStart), toWidget(m_lineEnd));
    }

    // Shape preview
    if (m_drag == Drag::Shape || m_drag == Drag::ShapeEdit || m_shapePending) {
        p.save();
        p.scale(m_zoom, m_zoom);
        p.translate(-m_origin.x(), -m_origin.y());
        paintShape(p, m_shapeStart, m_shapeEndPos);
        p.restore();
    }
    // Text being edited: a dashed frame around it
    if (m_textEditing) {
        const QRectF r = QRectF(toWidget(Document::textBounds(m_textBox).topLeft()),
                                toWidget(Document::textBounds(m_textBox).bottomRight())).adjusted(-6, -6, 6, 6);
        p.save();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(m_accent, 2, Qt::DashLine));
        p.drawRoundedRect(r, 4, 4);
        p.restore();
    }
    // A pending shape can still be adjusted: a big handle on each corner / end.
    if (m_shapePending && m_drag != Drag::Shape) {
        p.setRenderHint(QPainter::Antialiasing);
        if (m_shapeKind == ShapeKind::Rectangle || m_shapeKind == ShapeKind::Ellipse) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(m_accent, 2, Qt::DashLine));
            p.drawRect(QRectF(toWidget(m_shapeStart), toWidget(m_shapeEndPos)).normalized());
        }
        p.setPen(QPen(m_accent, 2.5));
        p.setBrush(m_handleFill);
        for (const QPointF& hp : shapeHandles()) {
            const QPointF w = toWidget(hp);
            p.drawRoundedRect(QRectF(w.x() - kHandleSize / 2, w.y() - kHandleSize / 2, kHandleSize, kHandleSize), 6, 6);
        }
    }

    if (m_tool == Tool::Eyedropper && m_hoverValid && !m_floating && m_drag == Drag::None && !m_spaceHeld)
        drawLoupe(p);

    // Brush outline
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

// ---------------------------------------------------------------- brush

double Canvas::dabRadius(double pressure) const {
    // The eraser always erases the size of the visible circle (independent of pressure);
    // otherwise a light touch erased half and it took several passes.
    if (m_erasing)
        return std::max(m_eraserSize / 2.0, 0.5);
    // Pressure curve: p^gamma. With gamma < 1 full width is reached with less pressure.
    // Sensitivity 0.5 = linear (gamma 1); 1 = gamma ~0.35; 0 = gamma ~2.8.
    const double gamma = std::pow(2.0, (0.5 - m_pressureSensitivity) * 3.0);
    const double curved = std::pow(std::clamp(pressure, 0.0, 1.0), gamma);
    // Pressure goes from a minimum (thin stroke) to full size.
    constexpr double minFactor = 0.12;
    const double r = m_brushSize / 2.0 * (minFactor + (1.0 - minFactor) * curved);
    return std::max(r, 0.5);
}

// Stamps circles ("dabs") along the segment a->b, interpolating pressure.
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

            m_doc->touchTile(key);   // saves the previous state for undo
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
                p.setClipPath(m_doc->selection.translated(-tr.topLeft()));   // only paint inside the selection
            p.translate(-tr.topLeft());
            for (const Dab& dab : dabs)
                p.drawEllipse(dab.center, dab.radius, dab.radius);
        }
    }

    update(QRectF(toWidget(area.topLeft()), toWidget(area.bottomRight()))
               .toAlignedRect().adjusted(-3, -3, 3, 3));
    };

    // With mirror mode a reflected copy is also painted for each axis (and one more if both are on).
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

// Smooth mode. The brush chases the pen with a filter measured in DISTANCE, not time:
// for every pixel the pen moves, the brush covers a fixed fraction of the remaining path.
// So the lag stays bounded to a few pixels (`kMaxLagPx` x smoothing) at any speed: letters
// keep their shape when writing fast, and hand tremor is still filtered when writing slowly.
// A time term lets the brush finish catching up when the pen is still.
void Canvas::smoothStep() {
    const double dtMs = m_smoothClock.nsecsElapsed() / 1e6;
    m_smoothClock.restart();
    const double moved = QLineF(m_lastRaw, m_raw).length() * m_zoom;   // screen px since the previous step
    m_lastRaw = m_raw;

    double alpha = 1.0;
    if (!m_erasing && m_smoothing > 0.0) {   // the eraser follows the pen without lag
        const double lag = m_smoothing * kMaxLagPx;
        alpha = 1.0 - std::exp(-moved / lag - dtMs / kCatchUpMs);
    }
    m_smooth += (m_raw - m_smooth) * alpha;
    // Pressure is smoothed little and by time, so it does not "jump" but still responds quickly.
    const double pressureTau = 6.0 + 20.0 * m_smoothing;
    m_smoothPressure += (m_rawPressure - m_smoothPressure) * (1.0 - std::exp(-dtMs / pressureTau));
    addStrokePoint(m_smooth, m_smoothPressure);
}

// Smoothed points are joined with a curve (centripetal Catmull-Rom) instead of straight
// segments, so tight curves in letters get no facets. A curve between two points needs
// the previous and the next one too, so drawing runs one point behind (4 ms).
void Canvas::addStrokePoint(QPointF p, double pressure) {
    if (!m_points.empty() && QLineF(m_points.back().pos, p).length() * m_zoom < 0.4) {
        m_points.back().pressure = std::max(m_points.back().pressure, pressure);   // barely moving
        return;
    }
    m_points.push_back({p, pressure});
    if (m_points.size() == 3 && !m_firstCurveDone) {
        drawCurve(0);   // first segment (no previous point: one is made up in a straight line)
        m_firstCurveDone = true;
    } else if (m_points.size() == 4) {
        drawCurve(1);
        m_points.erase(m_points.begin());
    }
}

// When the pen is lifted: the brush goes to where the pen ended and pending segments are drawn.
void Canvas::finishStroke() {
    addStrokePoint(m_raw, m_smoothPressure);
    const size_t n = m_points.size();
    if (n == 2) {
        stampSegment(m_points[0].pos, m_points[0].pressure, m_points[1].pos, m_points[1].pressure);
    } else if (n >= 3) {
        if (!m_firstCurveDone)
            drawCurve(0);
        drawCurve(int(n) - 2);   // last segment (the next point is made up in a straight line)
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

    // Centripetal parametrization: the "time" between points is the square root of the distance.
    // Avoids loops and odd corners when points are at very different distances.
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

    // The curve is walked in steps of ~1.5 screen px.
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
    const double step = kLineSnapDegrees * std::numbers::pi / 180.0;
    const double angle = std::round(std::atan2(v.y(), v.x()) / step) * step;
    return m_lineStart + QPointF(std::cos(angle), std::sin(angle)) * len;
}

// ---------------------------------------------------------------- shapes

QPointF Canvas::shapeEnd(QPointF c, bool constrain) const {
    if (!constrain)
        return c;
    const QPointF v = c - m_shapeStart;
    if (m_shapeKind == ShapeKind::Line || m_shapeKind == ShapeKind::Arrow) {
        // 15 degree steps, like the brush's straight line.
        const double step = kSnapDegrees * std::numbers::pi / 180.0;
        const double angle = std::round(std::atan2(v.y(), v.x()) / step) * step;
        return m_shapeStart + QPointF(std::cos(angle), std::sin(angle)) * std::hypot(v.x(), v.y());
    }
    // Rectangle / ellipse: square / circle.
    const double side = std::max(std::abs(v.x()), std::abs(v.y()));
    return m_shapeStart + QPointF(v.x() < 0 ? -side : side, v.y() < 0 ? -side : side);
}

// Draws the shape from a to b. The painter is already in canvas coordinates
// (the preview and the final result use this same function).
void Canvas::paintShape(QPainter& p, QPointF a, QPointF b) const {
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(m_color, m_shapeSize, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const bool fill = m_shapeFilled && m_shapeKind != ShapeKind::Line && m_shapeKind != ShapeKind::Axes;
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
    case ShapeKind::Axes:
        paintAxes(p, QRectF(a, b).normalized());
        break;
    case ShapeKind::Arrow: {
        p.drawLine(a, b);
        const QPointF v = b - a;
        const double len = std::hypot(v.x(), v.y());
        if (len < 1.0)
            break;
        // Two strokes back from the tip (or a triangle, if "Filled" is on).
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

// Axes with marks and numbers inside the rectangle r (canvas coordinates). The arrows and
// the numbers stick out of the rectangle a little.
void Canvas::paintAxes(QPainter& p, const QRectF& r) const {
    if (r.width() < 2 || r.height() < 2)
        return;
    const AxesOptions& o = m_axes;
    const double xmin = o.xMin, xmax = std::max(o.xMax, o.xMin + 1);
    const double ymin = o.yMin, ymax = std::max(o.yMax, o.yMin + 1);
    const int stepXv = std::max(1, o.stepX), stepYv = std::max(1, o.stepY);   // in axis units
    auto X = [&](double v) { return r.left() + (v - xmin) / (xmax - xmin) * r.width(); };
    auto Y = [&](double v) { return r.bottom() - (v - ymin) / (ymax - ymin) * r.height(); };
    const double axisX = X(std::clamp(0.0, xmin, xmax));   // where the vertical axis goes
    const double axisY = Y(std::clamp(0.0, ymin, ymax));   // where the horizontal one goes
    const double stepX = stepXv * r.width() / (xmax - xmin);   // screen distance between marks
    const double stepY = stepYv * r.height() / (ymax - ymin);

    // The multiples of the step inside [from, to].
    auto marks = [](double from, double to, int step) {
        std::vector<int> values;
        for (int v = int(std::ceil(from / step)) * step; v <= to; v += step)
            values.push_back(v);
        return values;
    };

    // Optional grid: thin and faded, one line per mark.
    if (o.grid) {
        QColor faint = m_color;
        faint.setAlphaF(0.3);
        p.setPen(QPen(faint, std::max(1.0, m_shapeSize * 0.35)));
        for (int v : marks(xmin, xmax, stepXv))
            p.drawLine(QPointF(X(v), r.top()), QPointF(X(v), r.bottom()));
        for (int v : marks(ymin, ymax, stepYv))
            p.drawLine(QPointF(r.left(), Y(v)), QPointF(r.right(), Y(v)));
    }

    // The two axes, each with an arrow at its positive end, a bit beyond the rectangle.
    const double head = std::max(10.0, 3.0 * m_shapeSize);
    p.setPen(QPen(m_color, m_shapeSize, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(m_color);
    const QPointF xEnd(r.right() + head * 1.5, axisY), yEnd(axisX, r.top() - head * 1.5);
    p.drawLine(QPointF(r.left(), axisY), xEnd);
    p.drawLine(QPointF(axisX, r.bottom()), yEnd);
    const double w = head * 0.45;
    p.drawPolygon(QPolygonF({xEnd + QPointF(head * 0.3, 0), xEnd + QPointF(-head * 0.7, -w), xEnd + QPointF(-head * 0.7, w)}));
    p.drawPolygon(QPolygonF({yEnd + QPointF(0, -head * 0.3), yEnd + QPointF(-w, head * 0.7), yEnd + QPointF(w, head * 0.7)}));

    // Numbers: their size follows the distance between marks (so they do not overlap).
    QFont font = p.font();
    font.setPixelSize(int(std::clamp(std::min(stepX, stepY) * 0.45, 9.0, 40.0)));
    p.setFont(font);
    const QFontMetricsF fm(font);
    const double tick = std::max(5.0, 1.5 * m_shapeSize + 3.0);
    const double gap = tick + 3.0;
    // If even so they do not fit, only every n-th number is written.
    const double widest = std::max(fm.horizontalAdvance(QString::number(int(xmin))),
                                   fm.horizontalAdvance(QString::number(int(xmax))));
    const int everyX = std::max(1, int(std::ceil((widest + 6.0) / std::max(1.0, stepX))));
    const int everyY = std::max(1, int(std::ceil((fm.height() + 2.0) / std::max(1.0, stepY))));
    const bool crossInside = xmin < 0 && xmax > 0 && ymin < 0 && ymax > 0;

    p.setBrush(Qt::NoBrush);
    for (int v : marks(xmin, xmax, stepXv)) {
        if (v == 0 && axisX > r.left() && axisX < r.right())
            continue;   // 0 is where the other axis is
        const double x = X(v);
        p.drawLine(QPointF(x, axisY - tick), QPointF(x, axisY + tick));
        if ((v / stepXv) % everyX == 0) {
            if (std::abs(x - axisX) < 1.0)   // on the vertical axis: written just to its left
                p.drawText(QRectF(x - 124, axisY + gap, 120, fm.height()), Qt::AlignRight | Qt::AlignTop, QString::number(v));
            else
                p.drawText(QRectF(x - 60, axisY + gap, 120, fm.height()), Qt::AlignHCenter | Qt::AlignTop, QString::number(v));
        }
    }
    for (int v : marks(ymin, ymax, stepYv)) {
        if (v == 0 && axisY > r.top() && axisY < r.bottom())
            continue;
        const double y = Y(v);
        p.drawLine(QPointF(axisX - tick, y), QPointF(axisX + tick, y));
        if ((v / stepYv) % everyY == 0 && !(v == 0 && xmin == 0))   // the x axis already wrote that 0
            p.drawText(QRectF(axisX - gap - 120, y - fm.height() / 2, 120, fm.height()),
                       Qt::AlignRight | Qt::AlignVCenter, QString::number(v));
    }
    if (crossInside)   // a single 0 at the origin, below and to the left
        p.drawText(QRectF(axisX - gap - 120, axisY + 2, 120, fm.height()), Qt::AlignRight | Qt::AlignTop,
                   QStringLiteral("0"));

    // Axis names next to the arrows.
    font.setItalic(true);
    p.setFont(font);
    p.drawText(QRectF(xEnd.x() + head * 0.4, axisY - fm.height() - 2, 60, fm.height()), Qt::AlignLeft | Qt::AlignBottom,
               QStringLiteral("x"));
    p.drawText(QRectF(axisX + head * 0.6, yEnd.y() - fm.height() / 2, 60, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("y"));
}

bool Canvas::layerLocked(bool fromPointer) {
    const auto layer = m_doc->layers[m_doc->current];
    if (layer->locked) {
        emit message(T("This layer is locked."));
        return true;
    }
    if (!layer->text)
        return false;
    const auto answer = QMessageBox::question(this, T("Text layer"),
        T("This is a text layer. Turn it into pixels so you can paint on it? The text will no longer be editable."));
    if (answer != QMessageBox::Yes)
        return true;
    m_doc->rasterizeText(layer);
    emit layersChanged();
    if (fromPointer) {
        emit message(T("Turned into pixels: you can paint on it now."));
        return true;   // the dialog took this touch
    }
    return false;
}

void Canvas::commitShape() {
    const bool wasPending = m_shapePending;
    m_shapePending = false;
    if (wasPending)
        emit floatingChanged(false);
    if (QLineF(m_shapeStart, m_shapeEndPos).length() * m_zoom < 2.0) {
        update();
        return;   // a tap without dragging draws nothing
    }
    // Room for what sticks out of the shape: arrow heads, and the numbers and names of the axes.
    double margin = m_shapeSize + std::max(14.0, 4.0 * m_shapeSize) + 2.0;
    if (m_shapeKind == ShapeKind::Axes)
        margin += 200.0;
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
    update();
}

void Canvas::cancelShape() {
    if (!m_shapePending)
        return;
    m_shapePending = false;
    emit floatingChanged(false);
    update();
}

// Rectangle / ellipse: the four corners (clockwise from top left). Line / arrow: both ends.
std::vector<QPointF> Canvas::shapeHandles() const {
    if (m_shapeKind == ShapeKind::Line || m_shapeKind == ShapeKind::Arrow)
        return {m_shapeStart, m_shapeEndPos};
    const QRectF r = QRectF(m_shapeStart, m_shapeEndPos).normalized();
    return {r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()};
}

// Handles first (generous radius for the pen), then the body of the shape.
int Canvas::shapeHit(QPointF widgetPos) const {
    const std::vector<QPointF> hs = shapeHandles();
    for (int i = 0; i < int(hs.size()); ++i)
        if (QLineF(toWidget(hs[i]), widgetPos).length() <= kHandleHit)
            return i;
    const QPointF a = toWidget(m_shapeStart), b = toWidget(m_shapeEndPos);
    if (hs.size() == 2) {
        // distance from the point to the segment
        const QPointF v = b - a, w = widgetPos - a;
        const double len2 = v.x() * v.x() + v.y() * v.y();
        const double t = len2 > 0 ? std::clamp((w.x() * v.x() + w.y() * v.y()) / len2, 0.0, 1.0) : 0.0;
        return QLineF(a + v * t, widgetPos).length() <= kHandleHit ? kShapeBody : -1;
    }
    return QRectF(a, b).normalized().adjusted(-12, -12, 12, 12).contains(widgetPos) ? kShapeBody : -1;
}

// ---------------------------------------------------------------- fill

// Bucket: fills the area of the same color (with tolerance) around the tap. It looks at
// what is on screen (all layers) but paints on the current layer, UNDER what is already
// there so strokes keep their soft edges. If the area is not closed (the fill reaches
// the edge of the visible area) it does nothing and warns.
// What is visible on screen (max 4096x4096 around the tap). Null if the tap is outside.
QRect Canvas::searchArea(QPoint click) const {
    constexpr int kMaxSide = 4096;
    QRect area = QRectF(toCanvas(QPointF(0, 0)), toCanvas(QPointF(width(), height()))).toAlignedRect();
    if (area.width() > kMaxSide || area.height() > kMaxSide)
        area = QRect(click.x() - kMaxSide / 2, click.y() - kMaxSide / 2, kMaxSide, kMaxSide);
    if (!area.contains(click) || area.width() < 3 || area.height() < 3)
        return {};
    return area;
}

// Magic wand: selects the "object" under the tap, i.e. everything drawn that is connected
// on the current layer (or, if an empty spot is tapped, that closed empty area).
void Canvas::wandSelect(QPointF widgetPos, Qt::KeyboardModifiers mods) {
    const QPoint click(int(std::floor(toCanvas(widgetPos).x())), int(std::floor(toCanvas(widgetPos).y())));
    const QRect area = searchArea(click);
    if (area.isNull())
        return;

    // Only presence matters: the layer is flattened to "opaque / transparent".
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
    bits.setColor(0, qRgb(255, 255, 255));   // 0 = outside the object
    bits.setColor(1, qRgb(0, 0, 0));         // 1 = inside (black is the "set bit" of a QBitmap)
    bits.fill(0);
    for (int y = region.minY; y <= region.maxY; ++y)
        for (int x = region.minX; x <= region.maxX; ++x)
            if (region.at(x, y))
                bits.setPixel(x, y, 1);
    QPainterPath shape;
    shape.addRegion(QRegion(QBitmap::fromImage(bits)));
    shape = shape.simplified();   // merge the region's rectangles into one outline (otherwise the animated border is full of lines)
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

    // Two fill layers: the "core" (the exact area) replaces what is there, so filling again
    // changes the color; and a 1 px ring, but UNDER what is drawn, covers the soft edges
    // (antialiasing) of the surrounding stroke without covering it.
    const QRect box(minX - 1, minY - 1, maxX - minX + 3, maxY - minY + 3);
    QImage out(box.size(), QImage::Format_ARGB32_Premultiplied);
    QImage core(box.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    core.fill(Qt::transparent);
    const QRgb color = m_color.rgba();
    const QRgb seedColor = img.pixel(click - area.topLeft());
    auto sameAsSeed = [&](QRgb p) {
        return std::abs(qRed(p) - qRed(seedColor)) <= 2 && std::abs(qGreen(p) - qGreen(seedColor)) <= 2
            && std::abs(qBlue(p) - qBlue(seedColor)) <= 2 && std::abs(qAlpha(p) - qAlpha(seedColor)) <= 2;
    };
    auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < w && y < h && mask[size_t(y) * w + x]; };
    for (int y = 0; y < box.height(); ++y) {
        auto* dst = reinterpret_cast<QRgb*>(out.scanLine(y));
        auto* mid = reinterpret_cast<QRgb*>(core.scanLine(y));
        for (int x = 0; x < box.width(); ++x) {
            const int mx = box.x() + x, my = box.y() + y;
            if (filled(mx, my)) {
                // A pixel on the edge of the region that is not exactly the seed color is a soft
                // (antialiased) pixel of the surrounding stroke: replacing it with the fill makes
                // a jagged edge, so it only gets the fill underneath (like the ring does).
                const bool inside = filled(mx - 1, my) && filled(mx + 1, my) && filled(mx, my - 1) && filled(mx, my + 1)
                                    && filled(mx - 1, my - 1) && filled(mx + 1, my - 1)
                                    && filled(mx - 1, my + 1) && filled(mx + 1, my + 1);
                if (inside || sameAsSeed(img.pixel(mx, my)))
                    mid[x] = qPremultiply(color);
            }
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
        setTool(m_prevTool);   // go back to the previous tool
}

// ---------------------------------------------------------------- generic input

void Canvas::pointerDown(QPointF pos, double pressure, Qt::MouseButton button,
                         Qt::KeyboardModifiers mods, bool eraserTip) {
    if (m_drag != Drag::None)
        return;
    if (!hasFocus() && !QApplication::activePopupWidget())
        setFocus();

    m_pressPos = pos;
    const bool ctrl = mods & Qt::ControlModifier;

    // Tapping away from a pending shape confirms it (and a new one can start right there).
    if (m_shapePending && button == Qt::LeftButton && !m_spaceHeld && shapeHit(pos) < 0)
        commitShape();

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
            commitFloating();   // tapping outside confirms the image
        } else {
            m_drag = Drag::Float;
            m_floatGrab = grab;
            m_floatPress = toCanvas(pos);
            m_floatStartRect = m_floatRect;
            m_floatStartAngle = m_floatAngle;
        }
    } else if (m_shapePending && button == Qt::LeftButton && shapeHit(pos) >= 0) {
        // grab a handle of the pending shape (or the shape itself, to move it)
        m_drag = Drag::ShapeEdit;
        m_shapeHandle = shapeHit(pos);
        m_shapeGrabStart = m_shapeStart;
        m_shapeGrabEnd = m_shapeEndPos;
        m_shapeGrabPress = toCanvas(pos);
        if (m_shapeHandle != kShapeBody) {
            // the opposite corner (or the other end) stays fixed
            const std::vector<QPointF> hs = shapeHandles();
            m_shapeStart = hs[(m_shapeHandle + hs.size() / 2) % hs.size()];
        }
    } else if (button == Qt::LeftButton && (m_axisGrab = axisHit(pos)) != 0
               && (m_tool == Tool::Brush || m_tool == Tool::Eraser)) {
        m_drag = Drag::Axis;   // the symmetry axis is being dragged
    } else if (button == Qt::RightButton || m_tool == Tool::Eyedropper) {
        pickColor(pos);
    } else if (button == Qt::LeftButton && (m_tool == Tool::Select || m_tool == Tool::Lasso)) {
        m_drag = Drag::Select;
        m_selAnchor = toCanvas(pos);
        m_lasso = QPolygonF() << m_selAnchor;
        m_selBefore = m_doc->selection;
        // With no keys a new selection replaces the old one; Shift adds to it and Alt subtracts.
        m_selMode = (mods & Qt::ShiftModifier) ? SelectMode::Add
                  : (mods & Qt::AltModifier) ? SelectMode::Subtract : SelectMode::Replace;
        m_selBase = m_selMode == SelectMode::Replace ? QPainterPath() : m_selBefore;
        m_doc->selection = m_selBase;
    } else if (button == Qt::LeftButton && m_tool == Tool::Wand) {
        wandSelect(pos, mods);
    } else if (button == Qt::LeftButton && m_tool == Tool::Text) {
        textPress(pos);
    } else if (button == Qt::LeftButton && (m_tool == Tool::Brush || m_tool == Tool::Eraser || m_tool == Tool::Fill
                                            || m_tool == Tool::Shapes) && layerLocked(true)) {
        // locked layer: nothing is drawn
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
            smoothStep();   // no smoothing: draw now, without waiting for the timer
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
    case Drag::TextMove: {
        const QPointF delta = toCanvas(pos) - m_textGrabPress;
        if (!m_textMoved && std::hypot(delta.x(), delta.y()) * m_zoom < 4.0)
            break;   // still a tap
        if (!m_textMoved && !m_textEditing)
            m_doc->beginTextEdit(m_textLayer);   // moving a text that is not being edited: its own undo step
        m_textMoved = true;
        TextBox box = *m_textLayer->text;
        box.pos = m_textGrabPos + delta;
        if (m_textEditing)
            m_textBox = box;
        m_doc->updateText(box);
        update();
        break;
    }
    case Drag::ShapeEdit:
        if (m_shapeHandle == kShapeBody) {
            const QPointF d = toCanvas(pos) - m_shapeGrabPress;
            m_shapeStart = m_shapeGrabStart + d;
            m_shapeEndPos = m_shapeGrabEnd + d;
        } else {
            m_shapeEndPos = shapeEnd(toCanvas(pos), QApplication::keyboardModifiers() & Qt::ShiftModifier);
        }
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
        // Right or up zooms in; left or down zooms out. Anchored where the click was made.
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
            // The angle changes by how much the pointer turned around the center (Shift: 15 degree steps).
            const double a0 = std::atan2(m_floatPress.y() - c0.y(), m_floatPress.x() - c0.x());
            const double a1 = std::atan2(cur.y() - c0.y(), cur.x() - c0.x());
            double degrees = m_floatStartAngle + (a1 - a0) * 180.0 / std::numbers::pi;
            if (shift)
                degrees = std::round(degrees / kSnapDegrees) * kSnapDegrees;
            m_floatAngle = degrees;
        } else {
            // Scaling is from the opposite corner, which stays fixed on screen even if the image is rotated.
            const double sx = (m_floatGrab == Grab::TopRight || m_floatGrab == Grab::BottomRight) ? 1 : -1;
            const double sy = (m_floatGrab == Grab::BottomLeft || m_floatGrab == Grab::BottomRight) ? 1 : -1;
            const QSizeF s0 = m_floatStartRect.size();
            QTransform rot;
            rot.rotate(m_floatStartAngle);
            const QPointF anchor = c0 + rot.map(QPointF(-sx * s0.width() / 2, -sy * s0.height() / 2));
            const QPointF v = rot.inverted().map(cur - anchor);   // the pointer, in the image's frame
            double w = std::max(8.0, sx * v.x());
            double h = std::max(8.0, sy * v.y());
            if (!shift) {
                // Keeps the proportions (with Shift it deforms freely).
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
    if (m_drag == Drag::TextMove) {
        if (!m_textMoved && !m_textEditing)
            startTextEdit(m_textLayer, false);   // a tap: edit it
        else if (m_textMoved && !m_textEditing) {
            m_doc->endTextEdit(false);
            m_textLayer.reset();
        }
    }
    if (m_drag == Drag::Shape) {
        if (QLineF(m_shapeStart, m_shapeEndPos).length() * m_zoom >= 2.0) {
            m_shapePending = true;   // stays editable until confirmed
            emit floatingChanged(true);
        }
    }
    if (m_drag == Drag::Select) {
        const QRectF r = m_doc->selection.boundingRect();
        if (r.width() * m_zoom < 4 || r.height() * m_zoom < 4)
            m_doc->selection = m_selMode == SelectMode::Replace ? QPainterPath()   // a tap without dragging removes the selection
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
    else if (m_tool == Tool::Text)
        setCursor(Qt::IBeamCursor);
    else
        setCursor(Qt::CrossCursor);
}

// The magnifier sits up and to the left of the pointer; if it does not fit, it flips to the other side.
QRect Canvas::loupeRect() const {
    const int off = kLoupeSize / 2 + 26;
    int cx = int(m_hoverPos.x()) - off, cy = int(m_hoverPos.y()) - off;
    if (cx < kLoupeSize / 2 + 4)
        cx = int(m_hoverPos.x()) + off;
    if (cy < kLoupeSize / 2 + 4)
        cy = int(m_hoverPos.y()) + off;
    return QRect(cx - kLoupeSize / 2, cy - kLoupeSize / 2, kLoupeSize, kLoupeSize);
}

// Magnifier: shows the pixels around the pointer enlarged, plus the color of the middle one
// (the one the eyedropper will pick) with its hex code.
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

    // The middle pixel, highlighted, and the magnifier ring (white outside, dark inside).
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

    // Color code label, below the magnifier.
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

// Screen area taken by the brush outline around the pointer.
QRect Canvas::ringRect() const {
    if (m_tool == Tool::Eyedropper)
        return loupeRect().adjusted(-8, -8, 8, 36);   // the magnifier and its label
    const bool erasing = m_drag == Drag::Paint ? m_erasing : m_tool == Tool::Eraser;
    const double r = (erasing ? m_eraserSize : m_brushSize) / 2.0 * m_zoom + 4.0;
    return QRectF(m_hoverPos.x() - r, m_hoverPos.y() - r, 2 * r, 2 * r).toAlignedRect();
}

// Moves the brush outline and repaints ONLY where it was and where it ends up.
// The widget is not cleared between repaints (WA_OpaquePaintEvent), so if the old position
// is not invalidated the circle stays "stuck" on screen.
void Canvas::setHover(QPointF pos, bool valid) {
    QRect dirty = m_hoverValid ? ringRect() : QRect();
    m_hoverPos = pos;
    m_hoverValid = valid;
    if (valid)
        dirty |= ringRect();
    if (m_shiftHeld)
        update();   // the Shift guide crosses the whole view
    else if (!dirty.isNull())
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

// Corners first (with a big radius, meant for the pen), then the interior.
Canvas::Grab Canvas::floatHit(QPointF w) const {
    const QRectF r = floatWidgetRect();
    // The point is mapped into the unrotated image frame, so the math is the usual one.
    const QPointF local = r.center() + QTransform().rotate(-m_floatAngle).map(w - r.center());
    const std::pair<Grab, QPointF> corners[] = {
        {Grab::TopLeft, r.topLeft()}, {Grab::TopRight, r.topRight()},
        {Grab::BottomLeft, r.bottomLeft()}, {Grab::BottomRight, r.bottomRight()},
    };
    // On small images the radius shrinks, so there is a center left to grab and move them.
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
    // A little outside a corner: rotate.
    return nearest < radius + kRotateRing ? Grab::Rotate : Grab::None;
}

// ---------------------------------------------------------------- Qt events

void Canvas::tabletEvent(QTabletEvent* event) {
    // Over a floating panel the pen is not for drawing: the event is ignored so Qt turns it
    // into a mouse click and the button receives it.
    // (If a stroke is already in progress, drawing continues even over a panel.)
    // A touch that started on a panel (e.g. dragging a slider) belongs to the panel
    // until the pen is lifted, even if it leaves the panel.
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
    event->accept();   // accepted: Qt does not also generate mouse events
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

bool Canvas::shiftGuideVisible() const {
    return m_shiftHeld && m_hoverValid && m_drag == Drag::None && !m_floating && !m_spaceHeld
        && (m_tool == Tool::Brush || m_tool == Tool::Eraser);
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Shift && !event->isAutoRepeat()) {
        m_shiftHeld = true;
        update();
    }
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
    if ((m_floating || m_shapePending || m_textEditing) && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
        commitFloating();
        event->accept();
        return;
    }
    if ((m_floating || m_shapePending || m_textEditing) && event->key() == Qt::Key_Escape) {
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
    if (event->key() == Qt::Key_Shift && !event->isAutoRepeat()) {
        m_shiftHeld = false;
        update();
    }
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
    // If focus is lost with Space held, the "release" never arrives.
    m_spaceHeld = false;
    m_shiftHeld = false;
    updateCursor();
    update();
    QWidget::focusOutEvent(event);
}

// ---------------------------------------------------------------- actions

void Canvas::pasteImage(const QImage& source) {
    commitFloating();   // if an image was already floating, it is confirmed first
    m_floatImage = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    // Fits on screen: at most 80% of the view, centered. The original image is kept,
    // so enlarging it later loses no quality.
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
    cancelText();
    cancelShape();
    if (!m_floating)
        return;
    if (m_floatTarget)
        m_doc->abortStroke();   // it was a transformation: the layer goes back to how it was
    clearFloating();
}

// ---- selection

void Canvas::deselect() {
    if (m_doc->selection.isEmpty() || m_floating || m_drag != Drag::None)
        return;
    const QPainterPath before = m_doc->selection;
    m_doc->selection = QPainterPath();
    m_doc->pushSelectionChange(before);   // can be undone
    update();
}

// Ctrl+A: selects everything drawn on the current layer (to move, delete or copy it).
// Not the same as Ctrl+T: that transforms, this only selects.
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

// Copies the layer pixels that fall inside the selection. The edge is softened
// using the selection shape as a mask (DestinationIn).
QImage Canvas::liftSelection(const Layer& layer, const QRect& bounds) const {
    QImage img(bounds.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    for (const auto& [key, tile] : layer.tiles)
        p.drawImage(tileRect(key).topLeft() - bounds.topLeft(), tile);
    // The mask is an image with the selection drawn in white (soft edges). It must be applied
    // over the WHOLE image: a composition mode only affects what is drawn, so a plain fillPath
    // would leave everything outside the selection untouched.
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

// Erases what is inside the selection from the layer. Must be called with an undo stroke
// open (beginStroke): each tile is saved before it is touched.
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
    if (m_doc->selection.isEmpty())
        return {};
    const Layer& layer = m_doc->currentLayer();
    const QRect bounds = selectionContentBounds(layer);
    return bounds.isNull() ? QImage() : liftSelection(layer, bounds);
}

// Mirrors the selection (or the whole layer if there is none) in place. Reuses free transform:
// lift, flip the image and confirm, in a single undo step.
void Canvas::flipFloating(bool horizontal) {
    if (!m_floating || m_drag != Drag::None)
        return;
    m_floatImage = m_floatImage.mirrored(horizontal, !horizontal);
    m_floatAngle = -m_floatAngle;   // a mirror on screen also reverses the rotation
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
        return;   // nothing there
    m_floatImage = m_floatImage.mirrored(horizontal, !horizontal);
    if (!m_floatSelection.isEmpty()) {
        const QPointF c = m_floatOrigRect.center();
        QTransform flip;
        flip.translate(c.x(), c.y());
        flip.scale(horizontal ? -1 : 1, horizontal ? 1 : -1);
        flip.translate(-c.x(), -c.y());
        m_floatSelection = flip.map(m_floatSelection);   // the selection is mirrored together with the pixels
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

// Ctrl+T: lifts the current layer's content as a floating image: only what is inside the
// selection, or everything if there is none.
// While it floats that content is no longer on the layer and the undo stroke stays open:
// on confirm it is painted back onto the same layer and counts as ONE step.
void Canvas::transformLayer() {
    if (m_floating || m_drag != Drag::None || layerLocked())
        return;
    const std::shared_ptr<Layer> layer = m_doc->layers[m_doc->current];
    const bool partial = !m_doc->selection.isEmpty();
    const QRect bounds = partial ? selectionContentBounds(*layer) : Document::layerBounds(*layer);
    if (bounds.isNull())
        return;   // nothing to transform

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
        m_floatSelection = m_doc->selection;   // the selection travels with the transformation
    } else {
        for (const auto& entry : layer->tiles)
            m_doc->touchTile(entry.first);   // saves each tile's original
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

// Turns the floating image into pixels: on a new layer if it came from the clipboard, or
// back onto its layer if it was being transformed.
void Canvas::commitFloating() {
    commitText();
    if (m_shapePending)
        commitShape();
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
        // Rotated: drawn onto an image the size of the rectangle that contains it.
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
    // If a selection was being transformed, it moves/scales/rotates like the image.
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
        m_doc->selection = movedSelection;   // this clears the floating state (and notifies the UI)

    if (!layer) {
        m_doc->addLayer(T("Image"), false);   // pasting undoes in one step: it removes the pixels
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
    if (m_textEditing) {   // undoing while typing drops this edit
        cancelText();
        return;
    }
    if (m_shapePending) {   // undoing a shape that is not confirmed yet just drops it
        cancelShape();
        return;
    }
    if (m_drag == Drag::None && !m_floating && m_doc->undo()) {
        emit layersChanged();   // in case adding/removing a layer was undone
        update();
    }
}

void Canvas::redo() {
    if (m_textEditing)
        return;
    if (m_drag == Drag::None && !m_floating && m_doc->redo()) {
        emit layersChanged();
        update();
    }
}

// What gets exported: the drawing with a margin, or only the selection if there is one
// (in a PNG what lies outside a lasso shape stays transparent).
QImage Canvas::exportImage(QRect* area) const {
    if (hasSelection()) {
        *area = m_doc->selection.boundingRect().toAlignedRect();
        QImage img = m_doc->render(*area, m_paper);
        QImage mask(area->size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        {
            QPainter mp(&mask);
            mp.setRenderHint(QPainter::Antialiasing);
            mp.fillPath(m_doc->selection.translated(-area->topLeft()), Qt::white);
        }
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QPainter p(&img);
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.drawImage(0, 0, mask);
        return img;
    }
    const QRect bounds = m_doc->bounds();
    if (bounds.isNull())
        return {};
    *area = bounds.adjusted(-20, -20, 20, 20);
    return m_doc->render(*area, m_paper);
}

bool Canvas::exportPng(const QString& path) {
    QRect area;
    const QImage img = exportImage(&area);
    return !img.isNull() && img.save(path, "PNG");
}

// Single-page PDF the size of the drawing (plus a margin) or of the selection.
// Each canvas pixel is 1/96 inch: at 100% zoom it looks the same size as on screen.
bool Canvas::exportPdf(const QString& path) {
    QRect area;
    const QImage img = exportImage(&area);
    if (img.isNull())
        return false;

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
