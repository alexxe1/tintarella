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

// Color picker: hue ring + saturation/value square, and below it three ways to fine-tune
// (HSV, RGB or Hex code) and a row of quick colors.
// It is a plain panel (not a dialog or popup) that lives inside the window.
class ColorPicker : public QFrame {
    Q_OBJECT

public:
    explicit ColorPicker(QWidget* parent = nullptr);

    void setPresets(const QList<QColor>& colors);
    void setColor(const QColor& color);   // does not emit colorChanged
    QColor color() const { return QColor::fromHsvF(float(m_h), float(m_s), float(m_v)); }

signals:
    void colorChanged(const QColor& color);

private:
    void setMode(int mode);               // 0 = HSV, 1 = RGB, 2 = Hex
    void fromColor(const QColor& color);  // updates H, S and V (keeps the hue if the color is gray)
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

    // The color is stored as H, S, V (0..1) rather than a QColor: a gray has no hue,
    // so keeping it here stops the hue from "jumping" when saturation goes back up.
    double m_h = 0.0, m_s = 0.0, m_v = 0.0;
    int m_mode = 0;
    bool m_syncing = false;
};
