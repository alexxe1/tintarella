#pragma once

#include <QColor>
#include <QFrame>
#include <QList>

class ColorWheel;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QSlider;
class QStackedWidget;
class QToolButton;

// Selector de color: aro de tono + cuadrado de saturación/valor, y debajo tres
// formas de ajustarlo (HSV, RGB o código Hex) y una fila de colores rápidos.
// Es un panel común (no un diálogo ni un popup): vive dentro de la ventana.
class ColorPicker : public QFrame {
    Q_OBJECT

public:
    explicit ColorPicker(QWidget* parent = nullptr);

    void setPresets(const QList<QColor>& colors);
    void setColor(const QColor& color);   // no emite colorChanged
    QColor color() const { return QColor::fromHsvF(float(m_h), float(m_s), float(m_v)); }

signals:
    void colorChanged(const QColor& color);

private:
    void setMode(int mode);               // 0 = HSV, 1 = RGB, 2 = Hex
    void fromColor(const QColor& color);  // actualiza H, S y V (conserva el tono si el color es gris)
    void syncControls(bool skipSliders = false, bool skipHex = false);
    void onSliderMoved();
    void onHexEdited(const QString& text);
    void chooseColor(const QColor& color);

    ColorWheel* m_wheel = nullptr;
    QToolButton* m_modeButtons[3] = {};
    QStackedWidget* m_stack = nullptr;
    QLabel* m_labels[3] = {};
    QSlider* m_sliders[3] = {};
    QLabel* m_values[3] = {};
    QLineEdit* m_hex = nullptr;
    QHBoxLayout* m_presetRow = nullptr;

    // El color se guarda como H, S, V (0..1) y no como QColor: en un gris el tono
    // se pierde, y así no "salta" al volver a subir la saturación.
    double m_h = 0.0, m_s = 0.0, m_v = 0.0;
    int m_mode = 0;
    bool m_syncing = false;
};
