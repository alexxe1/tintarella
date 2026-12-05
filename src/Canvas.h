#pragma once

#include "Document.h"
#include "Theme.h"

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

enum class Tool { Brush, Eraser, Eyedropper, Hand, Select, Lasso, Fill, Shapes, Wand };
enum class Background { Plain, Dots, Grid, Lines };
// Cómo se combina una selección nueva con la que ya había (Shift suma, Alt resta).
enum class SelectMode { Replace, Add, Subtract };
enum class ShapeKind { Line, Rectangle, Ellipse, Arrow };

// Valores por defecto de las opciones de cada herramienta (a esto vuelve "Reset to defaults").
namespace defaults {
constexpr int brushSize = 4;
constexpr int eraserSize = 30;
constexpr double smoothing = 0.35;
constexpr int shapeSize = 4;
constexpr double fillTolerance = 0.20;
constexpr double pressureSensitivity = 0.65;   // 0.5 = lineal; más = se engrosa con menos presión
} // namespace defaults

// Widget del lienzo: muestra el documento, maneja pan/zoom y convierte la
// entrada del lápiz (o del mouse) en trazos.
class Canvas : public QWidget {
    Q_OBJECT

public:
    explicit Canvas(Document* doc, QWidget* parent = nullptr);

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);

    QColor color() const { return m_color; }
    void setColor(const QColor& color) { m_color = color; }

    int brushSize() const { return m_brushSize; }
    void setBrushSize(int px);
    int eraserSize() const { return m_eraserSize; }
    void setEraserSize(int px);
    double smoothing() const { return m_smoothing; }
    void setSmoothing(double amount);   // 0 = sin suavizado, 1 = máximo
    double pressureSensitivity() const { return m_pressureSensitivity; }
    void setPressureSensitivity(double amount);   // 0..1

    int shapeSize() const { return m_shapeSize; }
    void setShapeSize(int px);
    ShapeKind shapeKind() const { return m_shapeKind; }
    void setShapeKind(ShapeKind kind) { m_shapeKind = kind; }
    bool shapeFilled() const { return m_shapeFilled; }
    void setShapeFilled(bool filled) { m_shapeFilled = filled; }
    double fillTolerance() const { return m_fillTolerance; }
    void setFillTolerance(double amount);   // 0 = solo el mismo color, 1 = cualquiera

    // Modo espejo: lo que se dibuja con el pincel o la goma se repite simétrico respecto de un eje
    // vertical (izquierda/derecha) y/o uno horizontal (arriba/abajo). Los ejes se arrastran.
    void setMirror(bool vertical, bool horizontal);

    Background background() const { return m_background; }
    void setBackground(Background bg);
    void setTheme(const Theme& theme);   // color del papel y del fondo punteado/cuadriculado
    double zoom() const { return m_zoom; }
    void zoomStep(int direction);       // +1 acerca, -1 aleja (centrado)
    void resetZoom();
    void fitContent();                  // centra la vista en lo dibujado (o la reinicia si está vacío)

    // La imagen pegada queda "flotando": se puede mover y escalar. Recién al
    // confirmarla (Enter, tocar afuera o el botón ✓) se pasa a píxeles en una capa nueva.
    void pasteImage(const QImage& image);
    bool hasFloating() const { return m_floating; }
    void commitFloating();
    void cancelFloating();
    // Selección (rectángulo o lazo). Con una selección activa el pincel y la goma solo
    // actúan adentro, y Ctrl+T transforma solo lo seleccionado.
    bool hasSelection() const { return !m_doc->selection.isEmpty(); }
    void deselect();
    void selectAll();          // selecciona todo lo dibujado en la capa actual
    void flipFloating(bool horizontal);    // espeja la imagen flotante (botones del panel de transformar)
    void flipSelection(bool horizontal);   // espeja lo seleccionado (o toda la capa) en su lugar
    void deleteSelection();    // borra los píxeles seleccionados de la capa actual
    QImage copySelection();    // píxeles seleccionados de la capa actual (nula si no hay)
    void transformLayer();   // levanta el contenido de la capa actual para moverlo/escalarlo
    void undo();
    void redo();
    void exportPng(const QString& path);
    bool exportPdf(const QString& path);   // una sola página del tamaño de lo dibujado

signals:
    void toolChanged(Tool tool);
    void colorPicked(const QColor& color);
    void zoomChanged(double zoom);
    void floatingChanged(bool active);   // aparece o desaparece una imagen flotante
    void layersChanged();                // se creó una capa desde el lienzo
    void message(const QString& text);   // aviso corto para mostrar al usuario

protected:
    void paintEvent(QPaintEvent* event) override;
    void tabletEvent(QTabletEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;

private:
    enum class Drag { None, Paint, Line, Pan, Zoom, Float, Select, Shape, Axis };
    enum class Grab { None, Move, TopLeft, TopRight, BottomLeft, BottomRight, Rotate };

    // Vista: widget = (lienzo - origen) * zoom
    QPointF toCanvas(QPointF w) const { return w / m_zoom + m_origin; }
    QPointF toWidget(QPointF c) const { return (c - m_origin) * m_zoom; }
    void setZoomAt(double zoom, QPointF widgetAnchor);

    void pointerDown(QPointF pos, double pressure, Qt::MouseButton button,
                     Qt::KeyboardModifiers mods, bool eraserTip);
    void pointerMove(QPointF pos, double pressure);
    void pointerUp();
    void smoothStep();
    void addStrokePoint(QPointF p, double pressure);   // punto ya suavizado → curva
    void finishStroke();
    void drawCurve(int from);   // tramo pts[from]→pts[from+1] como curva Catmull-Rom
    void stampSegment(QPointF a, double pa, QPointF b, double pb);
    double dabRadius(double pressure) const;
    QPointF snappedLineEnd(QPointF canvasPos) const;
    QPointF shapeEnd(QPointF canvasPos, bool constrain) const;   // extremo de la forma (Shift = cuadrado/círculo o 15°)
    void paintShape(QPainter& p, QPointF a, QPointF b) const;     // dibuja la forma en coordenadas del lienzo
    bool layerLocked();   // si la capa actual está bloqueada: avisa y devuelve true
    void commitShape();
    void wandSelect(QPointF widgetPos, Qt::KeyboardModifiers mods);
    QRect searchArea(QPoint click) const;   // zona de la vista donde buscan la cubeta y la varita
    QPainterPath combinedSelection(const QPainterPath& shape) const;   // según m_selMode
    void floodFill(QPointF widgetPos);
    // Pinta una imagen sobre la capa actual (respeta la selección) como un solo paso de deshacer.
    // `over` (opcional, del mismo tamaño) se dibuja después, encima, en el mismo paso.
    void compositeOntoLayer(const QImage& image, QPoint topLeft, QPainter::CompositionMode mode,
                            const QImage* over = nullptr);
    void pickColor(QPointF widgetPos);
    void updateCursor();
    Grab floatHit(QPointF widgetPos) const;   // qué parte de la imagen flotante está bajo el puntero
    QRectF floatWidgetRect() const;
    QRect selectionWidgetRect() const;
    QRect selectionContentBounds(const Layer& layer) const;   // selección ∩ lo dibujado en la capa
    QImage liftSelection(const Layer& layer, const QRect& bounds) const;
    void eraseSelection(Layer& layer, const QRect& bounds);    // (dentro de un trazo de deshacer abierto)
    void clearFloating();                     // olvida la imagen flotante (sin tocar el documento)
    void setHover(QPointF pos, bool valid);
    int axisHit(QPointF widgetPos) const;   // 0 = ninguno, 1 = eje vertical, 2 = horizontal
    QRect ringRect() const;
    QRect loupeRect() const;   // lupa del cuentagotas (en coordenadas del widget)
    void drawLoupe(QPainter& p);
    void drawBackground(QPainter& p, const QRectF& canvasArea);

    Document* m_doc;
    Tool m_tool = Tool::Brush;
    Tool m_prevTool = Tool::Brush;
    QColor m_color{30, 30, 30};
    QColor m_paper = Qt::white;
    QColor m_dotColor{190, 190, 195};
    QColor m_accent{162, 139, 242};   // marco de la imagen flotante
    QColor m_handleFill = Qt::white;
    QColor m_lineColor{222, 225, 232};
    Background m_background = Background::Dots;
    int m_brushSize = defaults::brushSize;
    int m_eraserSize = defaults::eraserSize;
    double m_smoothing = defaults::smoothing;
    double m_pressureSensitivity = defaults::pressureSensitivity;
    int m_shapeSize = defaults::shapeSize;
    ShapeKind m_shapeKind = ShapeKind::Line;
    bool m_shapeFilled = false;
    bool m_mirrorV = false, m_mirrorH = false;
    double m_axisX = 0.0, m_axisY = 0.0;   // posición de los ejes (coordenadas del lienzo)
    int m_axisGrab = 0;
    double m_fillTolerance = defaults::fillTolerance;
    QPointF m_shapeStart, m_shapeEndPos;   // forma en curso (coordenadas del lienzo)

    QPointF m_origin;    // punto del lienzo que está en la esquina (0,0) del widget
    double m_zoom = 1.0;

    Drag m_drag = Drag::None;
    bool m_spaceHeld = false;
    bool m_tabletDown = false;
    bool m_tabletOnPanel = false;   // el toque actual del lápiz empezó sobre un panel flotante
    bool m_erasing = false;
    QPointF m_pressPos;
    QPointF m_dragAnchor;     // punto del lienzo que queda "pegado" al puntero
    double m_dragStartZoom = 1.0;

    // Trazo en curso (coordenadas del lienzo)
    QPointF m_raw, m_smooth, m_lastRaw;
    struct StrokePoint { QPointF pos; double pressure; };
    std::vector<StrokePoint> m_points;   // últimos puntos suavizados (para la curva)
    bool m_firstCurveDone = false;
    double m_rawPressure = 1.0, m_smoothPressure = 1.0;
    double m_nextDabDistance = 0.0;
    QTimer m_smoothTimer;
    QElapsedTimer m_smoothClock;

    // Línea recta con Shift
    QPointF m_lineStart, m_lineEnd;
    double m_linePressure = 1.0;

    // Imagen pegada que todavía se puede mover y escalar
    bool m_floating = false;
    QImage m_floatImage;
    std::shared_ptr<Layer> m_floatTarget;   // capa que se está transformando (nula = imagen pegada nueva)
    QRectF m_floatRect;          // posición y tamaño SIN rotar, en coordenadas del lienzo
    double m_floatAngle = 0.0;   // rotación en grados (horario), alrededor del centro del rectángulo
    double m_floatStartAngle = 0.0;
    QRectF m_floatStartRect;     // al empezar a arrastrar
    QPointF m_floatPress;
    Grab m_floatGrab = Grab::None;

    // Selección, en coordenadas del lienzo
    SelectMode m_selMode = SelectMode::Replace;
    QPainterPath m_selBase;     // selección sobre la que se suma o resta
    QPainterPath m_selBefore;   // selección al empezar a arrastrar (para deshacer)
    QPolygonF m_lasso;
    QPointF m_selAnchor;
    QPainterPath m_floatSelection;   // selección que se está transformando
    QRectF m_floatOrigRect;          // y el rectángulo del que salió

    QTimer m_antsTimer;          // anima el borde de la selección
    double m_antsOffset = 0.0;

    QPointF m_hoverPos;
    bool m_hoverValid = false;
};
