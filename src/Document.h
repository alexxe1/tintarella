#pragma once

#include <QColor>
#include <QImage>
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

    void clear();
    Layer& currentLayer() { return *layers[current]; }
    int addLayer(const QString& name = {});   // la inserta arriba de la actual
    void removeLayer(int index);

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
    void endStroke();
    bool undo();
    bool redo();

private:
    struct UndoStep {
        std::weak_ptr<Layer> layer;   // si la capa se borró, el paso se descarta
        TileMap tiles;                // QImage nula = el tile no existía
    };
    static bool swapStep(UndoStep& step);

    unsigned long long m_revision = 0;
    std::optional<UndoStep> m_pending;
    std::vector<UndoStep> m_undo;
    std::vector<UndoStep> m_redo;
};
