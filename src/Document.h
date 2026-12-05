#pragma once

#include <QColor>
#include <QImage>
#include <QPainterPath>
#include <QRect>
#include <QString>

#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

// El lienzo infinito se divide en tiles cuadrados. Solo existen los tiles
// donde se dibujó algo, así que el lienzo no tiene límites ni gasta memoria
// en zonas vacías.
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

// División que redondea hacia -infinito (la de C++ trunca hacia 0, y eso
// rompe con coordenadas negativas).
inline int floorDiv(int a, int b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}
inline TileKey tileAt(QPoint p) {
    return {floorDiv(p.x(), kTileSize), floorDiv(p.y(), kTileSize)};
}
inline QRect tileRect(TileKey k) {
    return {k.x * kTileSize, k.y * kTileSize, kTileSize, kTileSize};
}

struct Layer {
    QString name;
    bool visible = true;
    double opacity = 1.0;
    bool locked = false;   // una capa bloqueada no se puede pintar, borrar ni transformar
    TileMap tiles;

    const QImage* tile(TileKey k) const;
    QImage& tileOrCreate(TileKey k);
};

class Document {
public:
    Document();

    // Índice 0 = capa de abajo.
    std::vector<std::shared_ptr<Layer>> layers;
    int current = 0;
    QPainterPath selection;   // en coordenadas del lienzo; vacía = no hay selección

    void clear();
    Layer& currentLayer() { return *layers[current]; }
    // addLayer la inserta arriba de la actual. Si `undoable` es true, Deshacer la quita.
    int addLayer(const QString& name = {}, bool undoable = true);
    void removeLayer(int index);               // Deshacer la trae de vuelta, con todo su contenido
    // Une las capas indicadas en la más baja de ellas (solo suma lo visible). Un solo paso de deshacer.
    bool mergeLayers(std::vector<int> indices);
    int duplicateLayer(int index);             // copia la capa justo arriba de sí misma
    bool moveLayer(int from, int to);          // cambia el orden (0 = abajo)
    static QRect layerBounds(const Layer& layer);   // área con píxeles no transparentes de una capa

    QColor sampleColor(QPoint canvasPos, const QColor& paper) const;
    // Guardado en un archivo propio (.tnt): las capas con sus tiles en PNG.
    bool save(const QString& path, QString* error = nullptr) const;
    bool load(const QString& path, QString* error = nullptr);

    // Sube cada vez que cambia algo que vale la pena guardar. Comparando con el
    // valor que tenía al guardar se sabe si hay cambios sin guardar.
    unsigned long long revision() const { return m_revision; }
    void markChanged() { ++m_revision; }

    QRect bounds() const;                      // área con píxeles no transparentes
    QImage render(const QRect& area, const QColor& paper) const;

    // Deshacer: antes de modificar un tile durante un trazo se guarda una
    // copia. Deshacer/rehacer intercambia esas copias con el contenido actual.
    void beginStroke();
    void touchTile(TileKey k);
    // Si el trazo también cambió la selección, se pasa cómo estaba antes: Deshacer la
    // devuelve junto con los píxeles, en un solo paso.
    void endStroke(const QPainterPath* selectionBefore = nullptr);
    // Registra un cambio de selección (ya aplicado a `selection`) para poder deshacerlo.
    void pushSelectionChange(const QPainterPath& before);
    void abortStroke();   // descarta el trazo en curso y devuelve los tiles a como estaban
    bool undo();
    bool redo();

private:
    // Un paso de deshacer es de uno de dos tipos:
    //  - cambio de píxeles: `layer` + copias de los tiles tocados (QImage nula = no existía)
    //  - agregar/borrar una capa: `held` guarda la capa (así sigue viva aunque no esté en
    //    la lista) y `index` su posición. Aplicarlo alterna: si la capa está, se saca; si no, se pone.
    struct UndoStep {
        std::weak_ptr<Layer> layer;
        TileMap tiles;
        std::shared_ptr<Layer> held;
        int index = 0;
        // Selección: en un paso de solo-selección (`isSelection`) o junto a un cambio de
        // píxeles (`hasSel`) se guarda la selección "de la otra punta", y aplicar el paso la intercambia.
        bool isMove = false;   // cambio de orden: `moveFrom` y `moveTo` se intercambian al aplicarlo
        int moveFrom = 0, moveTo = 0;
        int group = 0;   // pasos con el mismo grupo (≠ 0) se deshacen y rehacen juntos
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
