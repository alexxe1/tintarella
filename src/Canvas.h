#pragma once

#include "Document.h"
#include "Theme.h"

#include <QColor>
#include <QPainter>
#include <vector>
#include <QPainterPath>
#include <QPolygonF>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

enum class Tool { Brush, Eraser, Eyedropper, Hand, Select, Lasso, Fill, Shapes, Wand, Text };
enum class Background { Plain, Dots, Grid, Lines };
// How a new selection combines with the existing one (Shift adds, Alt subtracts).
enum class SelectMode { Replace, Add, Subtract };
enum class ShapeKind { Line, Rectangle, Ellipse, Arrow, Axes };

// Axes with a scale (ShapeKind::Axes): the range shown on each axis and the distance between
// marks. The axes cross at 0; if 0 is out of the range they go along the edge.
struct AxesOptions {
    int xMin = -5, xMax = 5;
    int yMin = -5, yMax = 5;
    int stepX = 1, stepY = 1;   // distance between marks on each axis
    bool grid = false;
};

// Default option values of each tool (what "Reset to defaults" goes back to).
namespace defaults {
constexpr int brushSize = 4;
constexpr int eraserSize = 30;
constexpr double smoothing = 0.35;
constexpr int shapeSize = 4;
constexpr double fillTolerance = 0.20;
constexpr double pressureSensitivity = 0.65;   // 0.5 = linear; higher = thicker with less pressure
} // namespace defaults

// Canvas widget: shows the document, handles pan/zoom and turns pen (or mouse) input into strokes.
class Canvas : public QWidget {
    Q_OBJECT

public:
    explicit Canvas(Document* doc, QWidget* parent = nullptr);

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);

    QColor color() const { return m_color; }
    void setColor(const QColor& color);   // also recolors the text being edited

    // Text tool: each text lives on its own text layer and can be edited again any time
    // (tap it with the Text tool). While editing, these change it live.
    bool editingText() const { return m_textEditing; }
    QRect editedTextRect() const;   // where the text being edited is, in widget coordinates
    int textSize() const { return m_textSize; }
    void setTextSize(int px);
    void setEditedText(const QString& text);
    QString textFamily() const;                    // font of the text being edited (or of new texts)
    void setTextFamily(const QString& family);     // empty = the application's font
    void commitText();   // one undo step; an empty text removes its layer
    void cancelText();

    int brushSize() const { return m_brushSize; }
    void setBrushSize(int px);
    int eraserSize() const { return m_eraserSize; }
    void setEraserSize(int px);
    double smoothing() const { return m_smoothing; }
    void setSmoothing(double amount);   // 0 = no smoothing, 1 = maximum
    double pressureSensitivity() const { return m_pressureSensitivity; }
    void setPressureSensitivity(double amount);

    int shapeSize() const { return m_shapeSize; }
    void setShapeSize(int px);
    ShapeKind shapeKind() const { return m_shapeKind; }
    void setShapeKind(ShapeKind kind) { m_shapeKind = kind; }
    bool shapeFilled() const { return m_shapeFilled; }
    void setShapeFilled(bool filled) { m_shapeFilled = filled; }
    const AxesOptions& axesOptions() const { return m_axes; }
    void setAxesOptions(const AxesOptions& options) { m_axes = options; update(); }
    double fillTolerance() const { return m_fillTolerance; }
    void setFillTolerance(double amount);   // 0 = exact same color only, 1 = anything

    // Mirror mode: what the brush or eraser draws is repeated symmetrically across a vertical axis
    // (left/right) and/or a horizontal one (up/down). The axes can be dragged.
    void setMirror(bool vertical, bool horizontal);

    Background background() const { return m_background; }
    void setBackground(Background bg);
    void setTheme(const Theme& theme);   // paper color and dotted/grid background colors
    double zoom() const { return m_zoom; }
    void zoomStep(int direction);       // +1 zooms in, -1 zooms out (centered)
    void resetZoom();
    void fitContent();                  // centers the view on the drawing (or resets it if empty)

    // A pasted image "floats": it can be moved and scaled. Only when it is confirmed
    // (Enter, tapping outside or the check button) does it become pixels on a new layer.
    void pasteImage(const QImage& image);
    bool hasFloating() const { return m_floating; }
    void commitFloating();
    void cancelFloating();
    // Selection (rectangle or lasso). While a selection is active the brush and eraser only
    // work inside it, and Ctrl+T transforms only the selected part.
    bool hasSelection() const { return !m_doc->selection.isEmpty(); }
    void deselect();
    void selectAll();          // selects everything drawn on the current layer
    void flipFloating(bool horizontal);    // mirrors the floating image (buttons of the transform panel)
    void flipSelection(bool horizontal);   // mirrors the selection (or the whole layer) in place
    void deleteSelection();    // erases the selected pixels of the current layer
    QImage copySelection();    // selected pixels of the current layer (null if none)
    void transformLayer();   // lifts the current layer's content so it can be moved/scaled
    void undo();
    void redo();
    // Both export only the selection when there is one.
    bool exportPng(const QString& path);
    bool exportPdf(const QString& path);   // a single page the size of the drawing

signals:
    void toolChanged(Tool tool);
    void colorPicked(const QColor& color);
    void zoomChanged(double zoom);
    void floatingChanged(bool active);   // an image starts or stops floating
    void layersChanged();                // a layer was created from the canvas
    void message(const QString& text);   // short notice for the user
    void textEditStarted(const QString& text, int size);   // show the box to type in
    void textEditEnded();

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
    enum class Drag { None, Paint, Line, Pan, Zoom, Float, Select, Shape, ShapeEdit, TextMove, Axis };
    enum class Grab { None, Move, TopLeft, TopRight, BottomLeft, BottomRight, Rotate };

    // View: widget = (canvas - origin) * zoom
    QPointF toCanvas(QPointF w) const { return w / m_zoom + m_origin; }
    QPointF toWidget(QPointF c) const { return (c - m_origin) * m_zoom; }
    void setZoomAt(double zoom, QPointF widgetAnchor);

    void pointerDown(QPointF pos, double pressure, Qt::MouseButton button,
                     Qt::KeyboardModifiers mods, bool eraserTip);
    void pointerMove(QPointF pos, double pressure);
    void pointerUp();
    void smoothStep();
    void addStrokePoint(QPointF p, double pressure);   // already-smoothed point, joins the curve
    void finishStroke();
    void drawCurve(int from);   // segment pts[from]->pts[from+1] as a Catmull-Rom curve
    void stampSegment(QPointF a, double pa, QPointF b, double pb);
    double dabRadius(double pressure) const;
    QPointF snappedLineEnd(QPointF canvasPos) const;
    QImage exportImage(QRect* area) const;
    bool shiftGuideVisible() const;   // the drawing (or the selection) as it will be exported
    QPointF shapeEnd(QPointF canvasPos, bool constrain) const;   // end of the shape (Shift = square/circle or 15 degrees)
    void paintShape(QPainter& p, QPointF a, QPointF b) const;
    void paintAxes(QPainter& p, const QRectF& r) const;     // draws the shape in canvas coordinates
    // If the current layer is locked: warns and returns true. A text layer is first offered to be
    // turned into pixels; when that happens from a pen press, nothing is drawn on that touch.
    bool layerLocked(bool fromPointer = false);
    std::shared_ptr<Layer> textLayerAt(QPointF widgetPos) const;   // topmost text under the pointer
    void textPress(QPointF widgetPos);
    void startTextEdit(const std::shared_ptr<Layer>& layer, bool isNew);
    void commitShape();                                   // paints the pending shape onto the layer
    void cancelShape();                                   // drops the pending shape
    std::vector<QPointF> shapeHandles() const;            // handle positions (canvas coordinates)
    int shapeHit(QPointF widgetPos) const;                // handle index, kShapeBody (move) or -1
    void wandSelect(QPointF widgetPos, Qt::KeyboardModifiers mods);
    QRect searchArea(QPoint click) const;   // area of the view where the bucket and the wand look
    QPainterPath combinedSelection(const QPainterPath& shape) const;   // according to m_selMode
    void floodFill(QPointF widgetPos);
    // Paints an image onto the current layer (respecting the selection) as a single undo step.
    // `over` (optional, same size) is drawn afterwards, on top, in the same step.
    void compositeOntoLayer(const QImage& image, QPoint topLeft, QPainter::CompositionMode mode,
                            const QImage* over = nullptr);
    void pickColor(QPointF widgetPos);
    void updateCursor();
    Grab floatHit(QPointF widgetPos) const;   // which part of the floating image is under the pointer
    QRectF floatWidgetRect() const;
    QRect selectionWidgetRect() const;
    QRect selectionContentBounds(const Layer& layer) const;   // selection intersected with what is drawn on the layer
    QImage liftSelection(const Layer& layer, const QRect& bounds) const;
    void eraseSelection(Layer& layer, const QRect& bounds);    // (inside an open undo stroke)
    void clearFloating();                     // forgets the floating image (without touching the document)
    void setHover(QPointF pos, bool valid);
    int axisHit(QPointF widgetPos) const;   // 0 = none, 1 = vertical axis, 2 = horizontal
    QRect ringRect() const;
    QRect loupeRect() const;   // eyedropper magnifier (widget coordinates)
    void drawLoupe(QPainter& p);
    void drawBackground(QPainter& p, const QRectF& canvasArea);

    Document* m_doc;
    Tool m_tool = Tool::Brush;
    Tool m_prevTool = Tool::Brush;
    QColor m_color{30, 30, 30};
    QColor m_paper = Qt::white;
    QColor m_dotColor{190, 190, 195};
    QColor m_accent{162, 139, 242};   // frame of the floating image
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
    AxesOptions m_axes;
    bool m_mirrorV = false, m_mirrorH = false;
    double m_axisX = 0.0, m_axisY = 0.0;   // axis positions (canvas coordinates)
    int m_axisGrab = 0;
    double m_fillTolerance = defaults::fillTolerance;
    QPointF m_shapeStart, m_shapeEndPos;   // shape in progress (canvas coordinates)
    // Text tool
    std::shared_ptr<Layer> m_textLayer;   // text layer being edited (or dragged)
    bool m_textEditing = false;
    bool m_textNew = false;               // the layer was created for this text
    bool m_textMoved = false;             // the current drag really moved it
    TextBox m_textBox;                    // what is being edited
    QString m_textBefore;                 // its text when editing began
    int m_textSize = 32;
    QString m_textFamily;                 // font for new texts
    QPointF m_textGrabPress, m_textGrabPos;
    bool m_shapePending = false;           // drawn but not confirmed yet: it still has handles
    int m_shapeHandle = -1;                // handle being dragged (kShapeBody = the whole shape)
    QPointF m_shapeGrabStart, m_shapeGrabEnd, m_shapeGrabPress;   // state when the drag began

    QPointF m_origin;    // canvas point at the widget's (0,0) corner
    double m_zoom = 1.0;

    Drag m_drag = Drag::None;
    bool m_spaceHeld = false;
    bool m_shiftHeld = false;   // shows the straight-line guide before touching
    bool m_tabletDown = false;
    bool m_tabletOnPanel = false;   // the current pen touch started over a floating panel
    bool m_erasing = false;
    QPointF m_pressPos;
    QPointF m_dragAnchor;     // canvas point that stays "stuck" to the pointer
    double m_dragStartZoom = 1.0;

    // Stroke in progress (canvas coordinates)
    QPointF m_raw, m_smooth, m_lastRaw;
    struct StrokePoint { QPointF pos; double pressure; };
    std::vector<StrokePoint> m_points;   // last smoothed points (for the curve)
    bool m_firstCurveDone = false;
    double m_rawPressure = 1.0, m_smoothPressure = 1.0;
    double m_nextDabDistance = 0.0;
    QTimer m_smoothTimer;
    QElapsedTimer m_smoothClock;

    // Straight line with Shift
    QPointF m_lineStart, m_lineEnd;
    double m_linePressure = 1.0;

    // Pasted image that can still be moved and scaled
    bool m_floating = false;
    QImage m_floatImage;
    std::shared_ptr<Layer> m_floatTarget;   // layer being transformed (null = new pasted image)
    QRectF m_floatRect;          // position and size WITHOUT rotation, in canvas coordinates
    double m_floatAngle = 0.0;   // rotation in degrees (clockwise) around the rectangle's center
    double m_floatStartAngle = 0.0;
    QRectF m_floatStartRect;     // when the drag started
    QPointF m_floatPress;
    Grab m_floatGrab = Grab::None;

    // Selection, in canvas coordinates
    SelectMode m_selMode = SelectMode::Replace;
    QPainterPath m_selBase;     // selection that is added to or subtracted from
    QPainterPath m_selBefore;   // selection when the drag started (for undo)
    QPolygonF m_lasso;
    QPointF m_selAnchor;
    QPainterPath m_floatSelection;   // selection being transformed
    QRectF m_floatOrigRect;          // and the rectangle it came from

    QTimer m_antsTimer;          // animates the selection border
    double m_antsOffset = 0.0;

    QPointF m_hoverPos;
    bool m_hoverValid = false;
};
