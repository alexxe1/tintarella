#include "Document.h"

#include <QFont>
#include <QFontMetricsF>

#include "I18n.h"

#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QPainter>
#include <QSaveFile>

#include <algorithm>

using i18n::T;

namespace {

constexpr std::size_t kMaxUndo = 200;
constexpr quint32 kMagic = 0x544E5441;   // "TNTA"
constexpr quint32 kFormatVersion = 3;   // v2 adds "locked" to each layer, v3 text layers

// Rectangle (in tile coordinates) that contains non-transparent pixels.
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
    // unordered_map does not invalidate references when it grows: returning one is safe.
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
    selection = QPainterPath();
    markChanged();
}

int Document::addLayer(const QString& name, bool undoable) {
    auto layer = std::make_shared<Layer>();
    layer->name = name;
    // Automatic name: the lowest number not in use (Layer 1, Layer 2...).
    // This way deleting a layer frees its number instead of always counting up.
    for (int n = 1; layer->name.isEmpty(); ++n) {
        const QString candidate = T("Layer %1").arg(n);
        const bool used = std::any_of(layers.begin(), layers.end(),
                                      [&](const auto& l) { return l->name == candidate; });
        if (!used)
            layer->name = candidate;
    }
    const int index = current + 1;
    if (undoable) {
        UndoStep step;
        step.held = layer;
        step.index = index;
        m_undo.push_back(std::move(step));
        m_redo.clear();
    }
    layers.insert(layers.begin() + index, std::move(layer));
    current = index;
    markChanged();
    return index;
}

void Document::removeLayer(int index) {
    if (layers.size() <= 1 || index < 0 || index >= static_cast<int>(layers.size()))
        return;
    UndoStep step;
    step.held = layers[index];   // the whole layer is kept so it can be brought back
    step.index = index;
    m_undo.push_back(std::move(step));
    m_redo.clear();
    layers.erase(layers.begin() + index);
    if (current >= index && current > 0)
        --current;
    markChanged();
}

int Document::duplicateLayer(int index) {
    if (index < 0 || index >= static_cast<int>(layers.size()))
        return -1;
    auto copy = std::make_shared<Layer>(*layers[index]);   // tiles are copied (QImage detaches when modified)
    copy->name = T("%1 copy").arg(layers[index]->name);
    copy->locked = false;
    UndoStep step;
    step.held = copy;
    step.index = index + 1;
    m_undo.push_back(std::move(step));
    m_redo.clear();
    layers.insert(layers.begin() + index + 1, std::move(copy));
    current = index + 1;
    markChanged();
    return current;
}

bool Document::moveLayer(int from, int to) {
    const int n = static_cast<int>(layers.size());
    if (from < 0 || from >= n || to < 0 || to >= n || from == to)
        return false;
    auto layer = layers[from];
    layers.erase(layers.begin() + from);
    layers.insert(layers.begin() + to, std::move(layer));
    current = to;
    UndoStep step;
    step.isMove = true;
    step.moveFrom = from;
    step.moveTo = to;
    m_undo.push_back(std::move(step));
    m_redo.clear();
    markChanged();
    return true;
}

bool Document::mergeLayers(std::vector<int> indices) {
    std::sort(indices.begin(), indices.end());
    indices.erase(std::unique(indices.begin(), indices.end()), indices.end());
    if (indices.size() < 2 || indices.front() < 0 || indices.back() >= static_cast<int>(layers.size()))
        return false;
    const int group = ++m_groupCounter;
    const std::shared_ptr<Layer> target = layers[indices.front()];
    if (target->text) {   // once other pixels land on it, it is no longer just its text
        UndoStep plain;
        plain.layer = target;
        plain.group = group;
        plain.hasText = true;
        plain.text = target->text;
        target->text.reset();
        m_undo.push_back(std::move(plain));
    }

    // 1) Draw the content of the other layers onto the lowest one (saving each tile first for undo).
    UndoStep tiles;
    tiles.layer = target;
    tiles.group = group;
    for (size_t n = 1; n < indices.size(); ++n) {
        const Layer& src = *layers[indices[n]];
        if (!src.visible)
            continue;
        for (const auto& [key, img] : src.tiles) {
            if (!tiles.tiles.contains(key)) {
                const QImage* existing = target->tile(key);
                tiles.tiles.emplace(key, existing ? existing->copy() : QImage());
            }
            QPainter p(&target->tileOrCreate(key));
            p.setOpacity(src.opacity);
            p.drawImage(0, 0, img);
        }
    }
    if (!tiles.tiles.empty())
        m_undo.push_back(std::move(tiles));

    // 2) Remove the others, from top to bottom (so Undo puts them back in place).
    for (size_t n = indices.size() - 1; n >= 1; --n) {
        UndoStep removal;
        removal.held = layers[indices[n]];
        removal.index = indices[n];
        removal.group = group;
        m_undo.push_back(std::move(removal));
        layers.erase(layers.begin() + indices[n]);
    }
    current = indices.front();
    m_redo.clear();
    markChanged();
    return true;
}

QRect Document::layerBounds(const Layer& layer) {
    QRect result;
    for (const auto& [key, img] : layer.tiles) {
        const QRect local = opaqueBounds(img);
        if (!local.isNull())
            result |= local.translated(tileRect(key).topLeft());
    }
    return result;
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
        // Tiles are premultiplied: color "on top" = src + dst * (1 - alpha)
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

// ---------------------------------------------------------------- text layers

namespace {
QFont textFont(const TextBox& box) {
    QFont font = box.family.isEmpty() ? QFont() : QFont(box.family);
    font.setPixelSize(std::max(1, qRound(box.size)));
    return font;
}
constexpr int kTextFlags = Qt::AlignLeft | Qt::AlignTop;
} // namespace

QRectF Document::textBounds(const TextBox& box) {
    const QFontMetricsF fm(textFont(box));
    if (box.text.isEmpty())   // still empty: room for the first letter
        return QRectF(box.pos, QSizeF(box.size * 0.6, fm.height()));
    return fm.boundingRect(QRectF(box.pos, QSizeF(1e6, 1e6)), kTextFlags, box.text);
}

void Document::renderText(Layer& layer) {
    layer.tiles.clear();
    if (!layer.text || layer.text->text.isEmpty())
        return;
    const TextBox& box = *layer.text;
    const QRect area = textBounds(box).adjusted(-2, -2, 2, 2).toAlignedRect();
    const TileKey t0 = tileAt(area.topLeft()), t1 = tileAt(area.bottomRight());
    for (int ty = t0.y; ty <= t1.y; ++ty) {
        for (int tx = t0.x; tx <= t1.x; ++tx) {
            const TileKey key{tx, ty};
            QPainter p(&layer.tileOrCreate(key));
            p.setRenderHint(QPainter::TextAntialiasing);
            p.setRenderHint(QPainter::Antialiasing);
            p.translate(-tileRect(key).topLeft());
            p.setFont(textFont(box));
            p.setPen(box.color);
            p.drawText(QRectF(box.pos, QSizeF(1e6, 1e6)), kTextFlags, box.text);
        }
    }
}

void Document::beginTextEdit(const std::shared_ptr<Layer>& layer) {
    UndoStep step;
    step.layer = layer;
    step.hasText = true;
    step.text = layer->text;
    m_pending = std::move(step);
    for (const auto& entry : layer->tiles)
        touchTile(entry.first);   // the whole layer as it was
}

void Document::updateText(const TextBox& box) {
    const auto layer = m_pending ? m_pending->layer.lock() : nullptr;
    if (!layer)
        return;
    // Tiles the new text will cover are saved too (they may not exist yet).
    const QRect area = textBounds(box).adjusted(-2, -2, 2, 2).toAlignedRect();
    const TileKey t0 = tileAt(area.topLeft()), t1 = tileAt(area.bottomRight());
    for (int ty = t0.y; ty <= t1.y; ++ty)
        for (int tx = t0.x; tx <= t1.x; ++tx)
            touchTile({tx, ty});
    layer->text = box;
    renderText(*layer);
    markChanged();
}

void Document::endTextEdit(bool layerIsNew) {
    if (!m_pending)
        return;
    const auto layer = m_pending->layer.lock();
    if (layer && layerIsNew) {
        // Creating the layer and writing in it are undone together.
        const int group = ++m_groupCounter;
        UndoStep created;
        created.held = layer;
        created.index = int(std::find(layers.begin(), layers.end(), layer) - layers.begin());
        created.group = group;
        m_undo.push_back(std::move(created));
        m_pending->group = group;
    }
    m_undo.push_back(std::move(*m_pending));
    m_pending.reset();
    m_redo.clear();
    markChanged();
}

void Document::abortTextEdit() {
    abortStroke();
}

void Document::rasterizeText(const std::shared_ptr<Layer>& layer) {
    if (!layer->text)
        return;
    UndoStep step;
    step.layer = layer;
    step.hasText = true;
    step.text = layer->text;
    layer->text.reset();   // the pixels stay as they are
    m_undo.push_back(std::move(step));
    m_redo.clear();
    markChanged();
}

void Document::removeLayerWithoutUndo(const std::shared_ptr<Layer>& layer) {
    const auto it = std::find(layers.begin(), layers.end(), layer);
    if (it == layers.end() || layers.size() <= 1)
        return;
    const int index = int(it - layers.begin());
    layers.erase(it);
    if (current >= index && current > 0)
        --current;
    markChanged();
}

void Document::beginStroke() {
    UndoStep step;
    step.layer = layers[current];
    m_pending = std::move(step);
}

void Document::touchTile(TileKey k) {
    if (!m_pending || m_pending->tiles.contains(k))
        return;
    const auto layer = m_pending->layer.lock();
    const QImage* tile = layer ? layer->tile(k) : nullptr;
    m_pending->tiles.emplace(k, tile ? tile->copy() : QImage());
}

void Document::endStroke(const QPainterPath* selectionBefore) {
    if (m_pending && !m_pending->tiles.empty()) {
        if (selectionBefore) {
            m_pending->hasSel = true;
            m_pending->sel = *selectionBefore;
        }
        m_undo.push_back(std::move(*m_pending));
        if (m_undo.size() > kMaxUndo)
            m_undo.erase(m_undo.begin());
        m_redo.clear();
        markChanged();
    }
    m_pending.reset();
}

void Document::abortStroke() {
    if (m_pending) {
        swapStep(*m_pending);   // puts the saved copies back into the layer
        m_pending.reset();
    }
}

void Document::pushSelectionChange(const QPainterPath& before) {
    if (before == selection)
        return;
    UndoStep step;
    step.isSelection = true;
    step.sel = before;
    m_undo.push_back(std::move(step));
    if (m_undo.size() > kMaxUndo)
        m_undo.erase(m_undo.begin());
    m_redo.clear();
}

bool Document::applyStep(UndoStep& step) {
    if (step.isSelection) {
        std::swap(selection, step.sel);
        return true;
    }
    if (step.isMove) {
        auto layer = layers[step.moveTo];
        layers.erase(layers.begin() + step.moveTo);
        layers.insert(layers.begin() + step.moveFrom, std::move(layer));
        current = step.moveFrom;
        std::swap(step.moveFrom, step.moveTo);
        return true;
    }
    if (!step.held) {
        const bool ok = swapStep(step);
        if (ok && step.hasSel)
            std::swap(selection, step.sel);   // the selection comes back together with the pixels
        return ok;
    }

    const auto it = std::find(layers.begin(), layers.end(), step.held);
    if (it != layers.end()) {
        if (layers.size() <= 1)
            return false;
        layers.erase(it);
        if (current >= step.index && current > 0)
            --current;
        current = std::clamp(current, 0, int(layers.size()) - 1);
    } else {
        const int index = std::clamp(step.index, 0, int(layers.size()));
        layers.insert(layers.begin() + index, step.held);
        current = index;
    }
    return true;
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
    if (step.hasText)
        std::swap(layer->text, step.text);
    return true;
}

bool Document::undo() {
    while (!m_undo.empty()) {
        UndoStep step = std::move(m_undo.back());
        m_undo.pop_back();
        if (applyStep(step)) {
            const bool selectionOnly = step.isSelection;
            const int group = step.group;
            m_redo.push_back(std::move(step));
            while (group != 0 && !m_undo.empty() && m_undo.back().group == group) {   // the rest of the group
                UndoStep rest = std::move(m_undo.back());
                m_undo.pop_back();
                applyStep(rest);
                m_redo.push_back(std::move(rest));
            }
            if (!selectionOnly)
                markChanged();   // changing the selection is not a modification of the document
            return true;
        }
    }
    return false;
}

bool Document::redo() {
    while (!m_redo.empty()) {
        UndoStep step = std::move(m_redo.back());
        m_redo.pop_back();
        if (applyStep(step)) {
            const bool selectionOnly = step.isSelection;
            const int group = step.group;
            m_undo.push_back(std::move(step));
            while (group != 0 && !m_redo.empty() && m_redo.back().group == group) {
                UndoStep rest = std::move(m_redo.back());
                m_redo.pop_back();
                applyStep(rest);
                m_undo.push_back(std::move(rest));
            }
            if (!selectionOnly)
                markChanged();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- save and open
//
// .tnt format (QDataStream, Qt 6.0):
//   magic, version, layer count, current layer
//   per layer: name, visible, opacity, locked (v2+),
//              has text (v3+) and then text, position, size, color, font, tile count,
//              and per tile: x, y, 256x256 PNG image
// Only tiles with something drawn are saved.

bool Document::save(const QString& path, QString* error) const {
    auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };

    // QSaveFile writes to a temporary file and only replaces the original at the end:
    // if anything fails halfway, the old file stays intact.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(file.errorString());

    QDataStream out(&file);
    out.setVersion(QDataStream::Qt_6_0);
    out << kMagic << kFormatVersion << qint32(layers.size()) << qint32(current);
    for (const auto& layer : layers) {
        std::vector<std::pair<TileKey, QByteArray>> encoded;
        for (const auto& [key, img] : layer->tiles) {
            if (opaqueBounds(img).isNull())
                continue;   // tile erased with the eraser: no need to save it
            QByteArray png;
            QBuffer buffer(&png);
            buffer.open(QIODevice::WriteOnly);
            img.save(&buffer, "PNG");
            encoded.emplace_back(key, std::move(png));
        }
        out << layer->name << layer->visible << layer->opacity << layer->locked;
        out << bool(layer->text);
        if (layer->text)
            out << layer->text->text << layer->text->pos << layer->text->size << layer->text->color << layer->text->family;
        out << qint32(encoded.size());
        for (const auto& [key, png] : encoded)
            out << qint32(key.x) << qint32(key.y) << png;
    }

    if (out.status() != QDataStream::Ok)
        return fail(T("Error writing the data."));
    if (!file.commit())
        return fail(file.errorString());
    return true;
}

bool Document::load(const QString& path, QString* error) {
    auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(file.errorString());

    QDataStream in(&file);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0, version = 0;
    qint32 layerCount = 0, currentLayer = 0;
    in >> magic >> version >> layerCount >> currentLayer;
    if (in.status() != QDataStream::Ok || magic != kMagic)
        return fail(T("Not a Tintarella file."));
    if (version > kFormatVersion)
        return fail(T("The file was made with a newer version of Tintarella."));
    if (layerCount < 1 || layerCount > 10000)
        return fail(T("The file is damaged."));

    // Everything is read into a separate list: if it fails, the current document is untouched.
    std::vector<std::shared_ptr<Layer>> loaded;
    for (qint32 i = 0; i < layerCount; ++i) {
        auto layer = std::make_shared<Layer>();
        qint32 tileCount = 0;
        in >> layer->name >> layer->visible >> layer->opacity;
        if (version >= 2)
            in >> layer->locked;
        bool hasText = false;
        if (version >= 3)
            in >> hasText;
        if (hasText) {
            TextBox box;
            in >> box.text >> box.pos >> box.size >> box.color >> box.family;
            layer->text = box;
        }
        in >> tileCount;
        if (in.status() != QDataStream::Ok || tileCount < 0)
            return fail(T("The file is damaged."));
        for (qint32 t = 0; t < tileCount; ++t) {
            qint32 x = 0, y = 0;
            QByteArray png;
            in >> x >> y >> png;
            QImage img;
            if (in.status() != QDataStream::Ok || !img.loadFromData(png, "PNG")
                || img.size() != QSize(kTileSize, kTileSize))
                return fail(T("The file is damaged."));
            layer->tiles.emplace(TileKey{x, y}, img.convertToFormat(QImage::Format_ARGB32_Premultiplied));
        }
        loaded.push_back(std::move(layer));
    }

    layers = std::move(loaded);
    current = std::clamp<int>(currentLayer, 0, int(layers.size()) - 1);
    m_undo.clear();
    m_redo.clear();
    m_pending.reset();
    selection = QPainterPath();
    markChanged();
    return true;
}
