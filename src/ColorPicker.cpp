#include "ColorPicker.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpressionValidator>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

// ---------------------------------------------------------------- rueda de color

// Aro con los tonos y, adentro, un cuadrado: saturación hacia la derecha y valor
// (brillo) hacia arriba. Es grande a propósito: se maneja con el lápiz.
class ColorWheel : public QWidget {
public:
    static constexpr int kSize = 260;
    static constexpr double kOuter = 127.0;   // radio exterior del aro
    static constexpr double kInner = 92.0;    // radio interior: el aro mide 35 px de grosor
    static constexpr double kSquare = 126.0;  // lado del cuadrado (entra justo dentro del aro)

    explicit ColorWheel(QWidget* parent) : QWidget(parent) {
        setFixedSize(kSize, kSize);
        setFocusPolicy(Qt::NoFocus);
    }

    void setHsv(double h, double s, double v) {
        m_h = h;
        m_s = s;
        m_v = v;
        update();
    }

    std::function<void(double, double, double)> onChange;   // lo avisa cuando el usuario lo mueve

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPointF c = center();

        // Aro de tonos: un degradé cónico (empieza a las 3 en punto y gira en contra del reloj).
        QConicalGradient hues(c, 0);
        for (int i = 0; i <= 6; ++i)
            hues.setColorAt(i / 6.0, QColor::fromHsvF(float(std::fmod(i / 6.0, 1.0)), 1.0f, 1.0f));
        QPainterPath ring;
        ring.addEllipse(c, kOuter, kOuter);
        QPainterPath hole;
        hole.addEllipse(c, kInner, kInner);
        p.fillPath(ring.subtracted(hole), QBrush(hues));

        // Cuadrado: blanco → tono puro hacia la derecha, y transparente → negro hacia abajo.
        const QRectF sq = square();
        const QColor pure = QColor::fromHsvF(float(m_h), 1.0f, 1.0f);
        QLinearGradient sat(sq.topLeft(), sq.topRight());
        sat.setColorAt(0, Qt::white);
        sat.setColorAt(1, pure);
        QLinearGradient val(sq.topLeft(), sq.bottomLeft());
        val.setColorAt(0, QColor(0, 0, 0, 0));
        val.setColorAt(1, Qt::black);
        QPainterPath squarePath;
        squarePath.addRoundedRect(sq, 6, 6);
        p.fillPath(squarePath, sat);
        p.fillPath(squarePath, val);

        // Marcadores: aro blanco con sombra oscura, se ven sobre cualquier color.
        auto marker = [&](QPointF pos, const QColor& fill) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(0, 0, 0, 150), 5.5));
            p.drawEllipse(pos, 13, 13);
            p.setBrush(fill);
            p.setPen(QPen(Qt::white, 3));
            p.drawEllipse(pos, 13, 13);
        };
        const double angle = m_h * 2 * std::numbers::pi;
        const double mid = (kOuter + kInner) / 2;
        marker(c + QPointF(mid * std::cos(angle), -mid * std::sin(angle)), pure);
        marker(QPointF(sq.left() + m_s * sq.width(), sq.top() + (1 - m_v) * sq.height()),
               QColor::fromHsvF(float(m_h), float(m_s), float(m_v)));
    }

    void mousePressEvent(QMouseEvent* e) override {
        const QPointF p = e->position();
        const double d = QLineF(p, center()).length();
        if (d >= kInner - 8 && d <= kOuter + 8)
            m_mode = Mode::Hue;
        else if (square().adjusted(-10, -10, 10, 10).contains(p))
            m_mode = Mode::SatVal;
        else
            m_mode = Mode::None;
        apply(p);
    }
    void mouseMoveEvent(QMouseEvent* e) override { apply(e->position()); }
    void mouseReleaseEvent(QMouseEvent*) override { m_mode = Mode::None; }

private:
    enum class Mode { None, Hue, SatVal };

    QPointF center() const { return {width() / 2.0, height() / 2.0}; }
    QRectF square() const {
        return QRectF(center().x() - kSquare / 2, center().y() - kSquare / 2, kSquare, kSquare);
    }

    void apply(QPointF p) {
        if (m_mode == Mode::Hue) {
            // Ángulo del puntero respecto al centro (contra el reloj desde las 3) → tono.
            const double angle = std::atan2(-(p.y() - center().y()), p.x() - center().x());
            m_h = std::fmod(angle / (2 * std::numbers::pi) + 1.0, 1.0);
        } else if (m_mode == Mode::SatVal) {
            const QRectF sq = square();
            m_s = std::clamp((p.x() - sq.left()) / sq.width(), 0.0, 1.0);
            m_v = 1.0 - std::clamp((p.y() - sq.top()) / sq.height(), 0.0, 1.0);
        } else {
            return;
        }
        update();
        if (onChange)
            onChange(m_h, m_s, m_v);
    }

    Mode m_mode = Mode::None;
    double m_h = 0, m_s = 0, m_v = 0;
};

// ---------------------------------------------------------------- color rápido

class ColorChip : public QToolButton {
public:
    explicit ColorChip(const QColor& color, QWidget* parent) : QToolButton(parent), m_color(color) {
        setFixedHeight(46);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFocusPolicy(Qt::NoFocus);
    }
    QColor color() const { return m_color; }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor edge = palette().buttonText().color();
        edge.setAlpha(isDown() ? 200 : 90);
        p.setPen(QPen(edge, 1.5));
        p.setBrush(m_color);
        p.drawRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 10, 10);
    }

private:
    QColor m_color;
};

// ---------------------------------------------------------------- panel

ColorPicker::ColorPicker(QWidget* parent) : QFrame(parent) {
    setObjectName(QStringLiteral("panel"));
    setAttribute(Qt::WA_NoMousePropagation);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    m_wheel = new ColorWheel(this);
    m_wheel->onChange = [this](double h, double s, double v) {
        m_h = h;
        m_s = s;
        m_v = v;
        syncControls();
        emit colorChanged(color());
    };
    root->addWidget(m_wheel, 0, Qt::AlignHCenter);

    // Modo de ajuste fino: HSV, RGB o Hex
    auto* modes = new QHBoxLayout;
    modes->setSpacing(6);
    const char* names[3] = {"HSV", "RGB", "Hex"};
    for (int i = 0; i < 3; ++i) {
        m_modeButtons[i] = new QToolButton(this);
        m_modeButtons[i]->setText(QString::fromLatin1(names[i]));
        m_modeButtons[i]->setCheckable(true);
        m_modeButtons[i]->setFixedHeight(46);
        m_modeButtons[i]->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_modeButtons[i]->setFocusPolicy(Qt::NoFocus);
        connect(m_modeButtons[i], &QToolButton::clicked, this, [this, i] { setMode(i); });
        modes->addWidget(m_modeButtons[i]);
    }
    root->addLayout(modes);

    // Página 0: tres sliders (significan H/S/V o R/G/B según el modo). Página 1: código hex.
    m_stack = new QStackedWidget(this);
    auto* sliderPage = new QWidget(m_stack);
    auto* grid = new QGridLayout(sliderPage);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(2);
    for (int i = 0; i < 3; ++i) {
        m_labels[i] = new QLabel(sliderPage);
        m_labels[i]->setMinimumWidth(16);
        m_sliders[i] = new QSlider(Qt::Horizontal, sliderPage);
        m_sliders[i]->setFocusPolicy(Qt::NoFocus);
        m_values[i] = new QLabel(sliderPage);
        m_values[i]->setMinimumWidth(48);
        m_values[i]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(m_labels[i], i, 0, Qt::AlignVCenter);
        grid->addWidget(m_sliders[i], i, 1, Qt::AlignVCenter);
        grid->addWidget(m_values[i], i, 2, Qt::AlignVCenter);
        connect(m_sliders[i], &QSlider::valueChanged, this, &ColorPicker::onSliderMoved);
    }
    auto* hexPage = new QWidget(m_stack);
    auto* hexLayout = new QVBoxLayout(hexPage);
    hexLayout->setContentsMargins(0, 0, 0, 0);
    m_hex = new QLineEdit(hexPage);
    m_hex->setMaxLength(7);
    m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9a-fA-F]{0,6}")), m_hex));
    m_hex->setAlignment(Qt::AlignCenter);
    connect(m_hex, &QLineEdit::textEdited, this, &ColorPicker::onHexEdited);
    connect(m_hex, &QLineEdit::editingFinished, m_hex, &QWidget::clearFocus);   // el foco vuelve al lienzo
    hexLayout->addWidget(m_hex);
    hexLayout->addStretch();
    m_stack->addWidget(sliderPage);
    m_stack->addWidget(hexPage);
    root->addWidget(m_stack);

    m_presetRow = new QHBoxLayout;
    m_presetRow->setSpacing(6);
    root->addLayout(m_presetRow);

    setMode(0);
}

void ColorPicker::setPresets(const QList<QColor>& colors) {
    while (QLayoutItem* item = m_presetRow->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const QColor& c : colors) {
        auto* chip = new ColorChip(c, this);
        connect(chip, &QToolButton::clicked, this, [this, c] { chooseColor(c); });
        m_presetRow->addWidget(chip);
    }
}

void ColorPicker::chooseColor(const QColor& color) {
    fromColor(color);
    syncControls();
    emit colorChanged(this->color());
}

void ColorPicker::setColor(const QColor& color) {
    fromColor(color);
    syncControls();
}

void ColorPicker::fromColor(const QColor& c) {
    const double hue = c.hsvHueF();
    if (hue >= 0 && c.hsvSaturationF() > 0 && c.valueF() > 0)
        m_h = hue;   // en un gris el tono no está definido: se conserva el anterior
    m_s = c.hsvSaturationF();
    m_v = c.valueF();
}

void ColorPicker::setMode(int mode) {
    m_mode = mode;
    m_syncing = true;
    for (int i = 0; i < 3; ++i)
        m_modeButtons[i]->setChecked(i == mode);
    const bool hsv = mode == 0;
    const char* labels[2][3] = {{"H", "S", "V"}, {"R", "G", "B"}};
    const int maxima[2][3] = {{359, 100, 100}, {255, 255, 255}};
    for (int i = 0; i < 3; ++i) {
        m_labels[i]->setText(QString::fromLatin1(labels[hsv ? 0 : 1][i]));
        m_sliders[i]->setRange(0, maxima[hsv ? 0 : 1][i]);
    }
    m_stack->setCurrentIndex(mode == 2 ? 1 : 0);
    m_syncing = false;
    syncControls();
}

// Pone cada control en el valor actual. Se puede saltear el que originó el cambio,
// para que no se mueva solo mientras se lo arrastra.
void ColorPicker::syncControls(bool skipSliders, bool skipHex) {
    m_syncing = true;
    const QColor c = color();
    m_wheel->setHsv(m_h, m_s, m_v);

    const bool hsv = m_mode == 0;
    const int values[3] = {
        hsv ? std::min(359, int(std::lround(m_h * 360))) : c.red(),
        hsv ? int(std::lround(m_s * 100)) : c.green(),
        hsv ? int(std::lround(m_v * 100)) : c.blue(),
    };
    const char* suffix[3] = {hsv ? "°" : "", hsv ? "%" : "", hsv ? "%" : ""};
    for (int i = 0; i < 3; ++i) {
        if (!skipSliders)
            m_sliders[i]->setValue(values[i]);
        m_values[i]->setText(QString::number(values[i]) + QString::fromUtf8(suffix[i]));
    }
    if (!skipHex)
        m_hex->setText(c.name());
    m_syncing = false;
}

void ColorPicker::onSliderMoved() {
    if (m_syncing)
        return;
    if (m_mode == 0) {
        m_h = m_sliders[0]->value() / 360.0;
        m_s = m_sliders[1]->value() / 100.0;
        m_v = m_sliders[2]->value() / 100.0;
    } else {
        fromColor(QColor(m_sliders[0]->value(), m_sliders[1]->value(), m_sliders[2]->value()));
    }
    syncControls(true);
    emit colorChanged(color());
}

void ColorPicker::onHexEdited(const QString& text) {
    const QString code = text.startsWith(QLatin1Char('#')) ? text : QStringLiteral("#") + text;
    if (code.size() != 7)
        return;   // todavía está escribiendo
    const QColor c(code);
    if (!c.isValid())
        return;
    fromColor(c);
    syncControls(false, true);
    emit colorChanged(color());
}
