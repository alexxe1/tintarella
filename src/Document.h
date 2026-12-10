#pragma once

#include <QColor>
#include <QImage>
#include <QPainterPath>
#include <QPointF>
#include <QRect>
#include <QString>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

// The infinite canvas is split into square tiles. Tiles only exist where something was drawn,
// so the canvas has no limits and uses no memory on empty areas.
constexpr int kTileSize = 256;

struct TileKey {
    int x = 0;
    int y = 0;
    bool operator==(const TileKey&) const = default;
};

struct TileKeyHash {
    std::size_t operator()(const TileKey& k) const noexcept {
        const auto packed = (static_cast<unsigned long long>(static_cast<unsigned int>(k.x)) << 32)
                          | static_cast<unsigned int>(k.y);
        return std::hash<unsigned long long>{}(packed);
    }
};

using TileMap = std::unordered_map<TileKey, QImage, TileKeyHash>;

// Division that rounds towards -infinity (C++ truncates towards 0, which breaks with negative coordinates).
inline int floorDiv(int a, int b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}
inline TileKey tileAt(QPoint p) {
    return {floorDiv(p.x(), kTileSize), floorDiv(p.y(), kTileSize)};
}
inline QRect tileRect(TileKey k) {
    return {k.x * kTileSize, k.y * kTileSize, kTileSize, kTileSize};
}

// Text of a text layer. The layer's tiles are a drawing of it, so everything else (showing,
// exporting, merging) works the same as with any layer.
struct TextBox {
    QString text;
    QPointF pos;           // top-left corner, in canvas coordinates
    double size = 32.0;    // letter height in canvas pixels
    QColor color = Qt::black;
    QString family;        // font; empty = the application's
    bool operator==(const TextBox&) const = default;
};

struct Layer {
    QString name;
    bool visible = true;
    double opacity = 1.0;
    bool locked = false;   // a locked layer cannot be painted, erased or transformed
    std::optional<TextBox> text;   // set = text layer (editable with the Text tool)
    TileMap tiles;

    const QImage* tile(TileKey k) const;
    QImage& tileOrCreate(TileKey k);
};

class Document {
public:
    Document();

    // Index 0 = bottom layer.
    std::vector<std::shared_ptr<Layer>> layers;
    int current = 0;
    QPainterPath selection;   // in canvas coordinates; empty = no selection

    void clear();
    Layer& currentLayer() { return *layers[current]; }
    // addLayer inserts above the current one. If `undoable` is true, Undo removes it.
    int addLayer(const QString& name = {}, bool undoable = true);
    void removeLayer(int index);               // Undo brings it back with all its content
    // Merges the given layers into the lowest of them (only visible content is added). One undo step.
    bool mergeLayers(std::vector<int> indices);
    int duplicateLayer(int index);             // copies the layer just above itself
    bool moveLayer(int from, int to);          // changes the order (0 = bottom)
    static QRect layerBounds(const Layer& layer);   // area with non-transparent pixels of a layer

    // ---- text layers
    static QRectF textBounds(const TextBox& box);   // area the text takes (canvas coordinates)
    static void renderText(Layer& layer);           // redraws the layer's tiles from its text
    // Editing: begin saves the layer as it is; update can be called many times (live preview);
    // end records it all as ONE undo step (together with creating the layer, if it is new);
    // abort puts everything back.
    void beginTextEdit(const std::shared_ptr<Layer>& layer);
    void updateText(const TextBox& box);
    void endTextEdit(bool layerIsNew);
    void abortTextEdit();
    void rasterizeText(const std::shared_ptr<Layer>& layer);   // plain pixels from now on (can be undone)
    void removeLayerWithoutUndo(const std::shared_ptr<Layer>& layer);

    QColor sampleColor(QPoint canvasPos, const QColor& paper) const;
    // Saved in a format of its own (.tnt): layers with their tiles as PNG.
    bool save(const QString& path, QString* error = nullptr) const;
    bool load(const QString& path, QString* error = nullptr);

    // Goes up every time something worth saving changes. Comparing it with the value at
    // save time tells whether there are unsaved changes.
    unsigned long long revision() const { return m_revision; }
    void markChanged() { ++m_revision; }

    QRect bounds() const;                      // area with non-transparent pixels
    QImage render(const QRect& area, const QColor& paper) const;

    // Undo: before a tile is modified during a stroke a copy is saved.
    // Undo/redo swaps those copies with the current content.
    void beginStroke();
    void touchTile(TileKey k);
    // If the stroke also changed the selection, pass how it was before: Undo gives it back
    // together with the pixels, in a single step.
    void endStroke(const QPainterPath* selectionBefore = nullptr);
    // Records a selection change (already applied to `selection`) so it can be undone.
    void pushSelectionChange(const QPainterPath& before);
    void abortStroke();   // discards the stroke in progress and puts the tiles back as they were
    bool undo();
    bool redo();

private:
    // An undo step is one of these kinds:
    //  - pixel change: `layer` + copies of the touched tiles (null QImage = did not exist)
    //  - add/remove a layer: `held` keeps the layer (alive even when it is not in the list)
    //    and `index` its position. Applying it toggles: if the layer is there it is removed, otherwise inserted.
    struct UndoStep {
        std::weak_ptr<Layer> layer;
        TileMap tiles;
        std::shared_ptr<Layer> held;
        int index = 0;
        // Selection: in a selection-only step (`isSelection`) or alongside a pixel change (`hasSel`)
        // the selection from "the other end" is stored, and applying the step swaps it.
        bool isMove = false;   // order change: `moveFrom` and `moveTo` are swapped when applied
        int moveFrom = 0, moveTo = 0;
        int group = 0;   // steps with the same non-zero group are undone and redone together
        bool hasText = false;   // the layer's text is swapped too (text layers)
        std::optional<TextBox> text;
        bool isSelection = false;
        bool hasSel = false;
        QPainterPath sel;
    };
    bool applyStep(UndoStep& step);
    static bool swapStep(UndoStep& step);

    int m_groupCounter = 0;
    unsigned long long m_revision = 0;
    std::optional<UndoStep> m_pending;
    std::vector<UndoStep> m_undo;
    std::vector<UndoStep> m_redo;
};
