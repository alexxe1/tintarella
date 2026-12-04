#include "Document.h"

#include <QPainter>

#include <algorithm>

namespace {

constexpr std::size_t kMaxUndo = 200;

// Rectángulo (en coordenadas del tile) que contiene píxeles no transparentes.
QRect opaqueBounds(const QImage& img) {
    int minX = img.width(), minY = img.height(), maxX = -1, maxY = -1;
    for (int y = 0; y < img.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(row[x]) != 0) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
    }
    return maxX < 0 ? QRect() : QRect(QPoint(minX, minY), QPoint(maxX, maxY));
}

} // namespace

const QImage* Layer::tile(TileKey k) const {
    const auto it = tiles.find(k);
    return it == tiles.end() ? nullptr : &it->second;
}

QImage& Layer::tileOrCreate(TileKey k) {
    if (auto it = tiles.find(k); it != tiles.end())
        return it->second;
    QImage img(kTileSize, kTileSize, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    // unordered_map no invalida referencias al crecer: es seguro devolverla.
    return tiles.emplace(k, std::move(img)).first->second;
}

Document::Document() {
    clear();
}

void Document::clear() {
    layers.clear();
    current = -1;
    addLayer();
    m_undo.clear();
    m_redo.clear();
    m_pending.reset();
}

int Document::addLayer(const QString& name) {
    auto layer = std::make_shared<Layer>();
    layer->name = name;
    // Nombre automático: el número más bajo que no esté en uso (Capa 1, Capa 2…).
    // Así, al borrar una capa su número se reutiliza en vez de seguir de largo.
    for (int n = 1; layer->name.isEmpty(); ++n) {
        const QString candidate = QStringLiteral("Capa %1").arg(n);
        const bool used = std::any_of(layers.begin(), layers.end(),
                                      [&](const auto& l) { return l->name == candidate; });
        if (!used)
            layer->name = candidate;
    }
    const int index = current + 1;
    layers.insert(layers.begin() + index, std::move(layer));
    current = index;
    return index;
}

void Document::removeLayer(int index) {
    if (layers.size() <= 1 || index < 0 || index >= static_cast<int>(layers.size()))
        return;
    layers.erase(layers.begin() + index);
    if (current >= index && current > 0)
        --current;
}

QColor Document::sampleColor(QPoint p, const QColor& paper) const {
    double r = paper.redF(), g = paper.greenF(), b = paper.blueF();
    const TileKey key = tileAt(p);
    const QPoint local = p - tileRect(key).topLeft();
    for (const auto& layer : layers) {
        if (!layer->visible)
            continue;
        const QImage* tile = layer->tile(key);
        if (!tile)
            continue;
        // Los tiles están premultiplicados: color "encima" = src + dst * (1 - alfa)
        const QRgb px = reinterpret_cast<const QRgb*>(tile->constScanLine(local.y()))[local.x()];
        const double op = layer->opacity;
        const double a = qAlpha(px) / 255.0 * op;
        r = qRed(px) / 255.0 * op + r * (1.0 - a);
        g = qGreen(px) / 255.0 * op + g * (1.0 - a);
        b = qBlue(px) / 255.0 * op + b * (1.0 - a);
    }
    return QColor::fromRgbF(float(r), float(g), float(b));
}

QRect Document::bounds() const {
    QRect result;
    for (const auto& layer : layers) {
        if (!layer->visible)
            continue;
        for (const auto& [key, img] : layer->tiles) {
            const QRect local = opaqueBounds(img);
            if (!local.isNull())
                result |= local.translated(tileRect(key).topLeft());
        }
    }
    return result;
}

QImage Document::render(const QRect& area, const QColor& paper) const {
    QImage out(area.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(paper);
    QPainter p(&out);
    for (const auto& layer : layers) {
        if (!layer->visible)
            continue;
        p.setOpacity(layer->opacity);
        for (const auto& [key, img] : layer->tiles) {
            const QRect r = tileRect(key);
            if (r.intersects(area))
                p.drawImage(r.topLeft() - area.topLeft(), img);
        }
    }
    return out;
}

void Document::beginStroke() {
    m_pending = UndoStep{layers[current], {}};
}

void Document::touchTile(TileKey k) {
    if (!m_pending || m_pending->tiles.contains(k))
        return;
    const auto layer = m_pending->layer.lock();
    const QImage* tile = layer ? layer->tile(k) : nullptr;
    m_pending->tiles.emplace(k, tile ? tile->copy() : QImage());
}

void Document::endStroke() {
    if (m_pending && !m_pending->tiles.empty()) {
        m_undo.push_back(std::move(*m_pending));
        if (m_undo.size() > kMaxUndo)
            m_undo.erase(m_undo.begin());
        m_redo.clear();
    }
    m_pending.reset();
}

bool Document::swapStep(UndoStep& step) {
    const auto layer = step.layer.lock();
    if (!layer)
        return false;
    for (auto& [key, saved] : step.tiles) {
        QImage currentImg;
        if (auto it = layer->tiles.find(key); it != layer->tiles.end()) {
            currentImg = std::move(it->second);
            if (saved.isNull())
                layer->tiles.erase(it);
            else
                it->second = std::move(saved);
        } else if (!saved.isNull()) {
            layer->tiles.emplace(key, std::move(saved));
        }
        saved = std::move(currentImg);
    }
    return true;
}

bool Document::undo() {
    while (!m_undo.empty()) {
        UndoStep step = std::move(m_undo.back());
        m_undo.pop_back();
        if (swapStep(step)) {
            m_redo.push_back(std::move(step));
            return true;
        }
    }
    return false;
}

bool Document::redo() {
    while (!m_redo.empty()) {
        UndoStep step = std::move(m_redo.back());
        m_redo.pop_back();
        if (swapStep(step)) {
            m_undo.push_back(std::move(step));
            return true;
        }
    }
    return false;
}
