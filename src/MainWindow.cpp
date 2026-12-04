#include "MainWindow.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QEvent>
#include <QCloseEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QFile>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kButtonSize = 52;   // grandes, para acertarles con el lápiz
constexpr int kIconSize = 30;
constexpr int kMargin = 12;

// Plantilla de la hoja de estilo: los @nombres@ se reemplazan por los colores del tema.
const char* kStyleTemplate = R"(
QFrame#panel { background: @panel@; border: 2px solid @border@; border-radius: 14px; }
QFrame#panel QLabel { color: @ink@; background: transparent; border: none; font-size: 15px; }
QToolButton { background: @panel@; color: @ink@; border: 2px solid @border@; border-radius: 10px; }
QToolButton:hover { background: @hover@; }
QToolButton:pressed { background: @pressed@; }
QToolButton:checked { background: @accent@; }
QToolButton:disabled { border-color: @disabled@; }
QToolButton#round { border-radius: 26px; }
QListWidget { background: @panel@; color: @ink@; border: none; outline: none; font-size: 16px; }
QListWidget QLineEdit { background: @panel@; color: @ink@; border: 2px solid @border@; border-radius: 6px; }
QSlider { min-height: 32px; }
)";

QString styleSheetFor(const Theme& t) {
    QString s = QString::fromLatin1(kStyleTemplate);
    const std::pair<const char*, QColor> tokens[] = {
        {"@panel@", t.panel}, {"@ink@", t.ink}, {"@border@", t.border}, {"@hover@", t.hover},
        {"@pressed@", t.pressed}, {"@accent@", t.accent}, {"@disabled@", t.disabled},
    };
    for (const auto& [token, color] : tokens)
        s.replace(QLatin1String(token), color.name());
    return s;
}

// Paleta para menús, diálogos y todo lo que no tiene estilo propio.
QPalette paletteFor(const Theme& t) {
    QPalette p(t.panel, t.window);
    p.setColor(QPalette::Window, t.window);
    p.setColor(QPalette::WindowText, t.ink);
    p.setColor(QPalette::Base, t.panel);
    p.setColor(QPalette::AlternateBase, t.hover);
    p.setColor(QPalette::Text, t.ink);
    p.setColor(QPalette::Button, t.panel);
    p.setColor(QPalette::ButtonText, t.ink);
    p.setColor(QPalette::ToolTipBase, t.panel);
    p.setColor(QPalette::ToolTipText, t.ink);
    p.setColor(QPalette::PlaceholderText, t.muted);
    p.setColor(QPalette::Highlight, t.accent);
    p.setColor(QPalette::HighlightedText, t.ink);
    p.setColor(QPalette::Link, t.dark ? QColor("#b7a6ff") : QColor("#6a4de0"));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, t.disabled);
    return p;
}

// Los íconos son SVG negros (#222): se les cambia el color según el tema.
QIcon themedIcon(const QString& name, const QColor& color) {
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray svg = file.readAll();
    svg.replace("#222", color.name().toLatin1());
    QSvgRenderer renderer(svg);
    QPixmap pixmap(kIconSize * 2, kIconSize * 2);   // al doble para que se vea nítido en pantallas HiDPI
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(2.0);
    return QIcon(pixmap);
}

} // namespace

// Dibuja cada fila de la lista de capas: ojo (visible / oculta) + nombre.
// La visibilidad se guarda en Qt::UserRole; tocar el ojo la alterna.
class LayerDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void setTheme(const Theme& theme, const QIcon& eyeOn, const QIcon& eyeOff) {
        m_theme = theme;
        m_eyeOn = eyeOn;
        m_eyeOff = eyeOff;
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return {0, 52};
    }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& index) const override {
        const QRect row = opt.rect.adjusted(0, 2, 0, -2);
        const bool visible = index.data(Qt::UserRole).toBool();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (opt.state & QStyle::State_Selected) {
            p->setPen(Qt::NoPen);
            p->setBrush(m_theme.accent);
            p->drawRoundedRect(row, 9, 9);
        } else if (opt.state & QStyle::State_MouseOver) {
            p->setPen(Qt::NoPen);
            p->setBrush(m_theme.hover);
            p->drawRoundedRect(row, 9, 9);
        }
        (visible ? m_eyeOn : m_eyeOff).paint(p, eyeRect(row));
        p->setPen(visible ? m_theme.ink : m_theme.muted);
        p->setFont(opt.font);
        const QRect text = textRect(row);
        p->drawText(text, Qt::AlignVCenter | Qt::AlignLeft,
                    opt.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        p->restore();
    }

    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& opt,
                     const QModelIndex& index) override {
        if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick) {
            const auto* me = static_cast<QMouseEvent*>(event);
            if (eyeRect(opt.rect.adjusted(0, 2, 0, -2)).contains(me->position().toPoint())) {
                if (event->type() == QEvent::MouseButtonRelease)
                    model->setData(index, !index.data(Qt::UserRole).toBool(), Qt::UserRole);
                return true;   // sobre el ojo no se renombra ni se selecciona
            }
        }
        return QStyledItemDelegate::editorEvent(event, model, opt, index);
    }

    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt,
                              const QModelIndex&) const override {
        editor->setGeometry(textRect(opt.rect.adjusted(0, 2, 0, -2)));
    }

private:
    static QRect eyeRect(const QRect& row) {
        return QRect(row.left() + 8, row.top() + (row.height() - 34) / 2, 34, 34);
    }
    static QRect textRect(const QRect& row) { return row.adjusted(54, 4, -8, -4); }

    Theme m_theme = lightTheme();
    QIcon m_eyeOn, m_eyeOff;
};

void SwatchButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // El color activo crece y el otro se achica. No hay marco ni fondo.
    const double size = m_active ? 42.0 : 26.0;
    const QRectF r(QPointF((width() - size) / 2.0, (height() - size) / 2.0), QSizeF(size, size));
    p.setPen(Qt::NoPen);
    p.setBrush(m_color);
    // Un color casi igual al del panel (el blanco, por ejemplo) se perdería:
    // solo en ese caso se le dibuja un filo fino.
    if (std::abs(m_color.lightnessF() - m_panel.lightnessF()) < 0.2) {
        QColor edge = m_edge;
        edge.setAlpha(110);
        p.setPen(QPen(edge, 1.5));
    }
    p.drawRoundedRect(r, 9, 9);
}

MainWindow::MainWindow(bool systemDark) {
    setWindowTitle(QStringLiteral("Tintarella"));
    resize(1280, 820);
    m_systemDark = systemDark;
    m_mode = static_cast<ThemeMode>(QSettings().value(QStringLiteral("theme"), 0).toInt());
    m_theme = resolveTheme();
    m_colors[0] = m_theme.defaultInk;
    m_colors[1] = m_theme.defaultSecondary;

    m_canvas = new Canvas(&m_doc, this);
    setCentralWidget(m_canvas);
    m_canvas->installEventFilter(this);

    buildMenus();
    buildOverlays();

    connect(m_canvas, &Canvas::toolChanged, this, [this](Tool tool) {
        for (auto& [t, button] : m_toolButtons)
            button->setChecked(t == tool);
    });
    connect(m_canvas, &Canvas::colorPicked, this, [this](const QColor& color) {
        m_colors[m_active] = color;   // el cuentagotas reemplaza el color activo
        refreshSwatches();
    });
    connect(m_canvas, &Canvas::zoomChanged, this, [this](double zoom) {
        m_zoomLabel->setText(QStringLiteral("%1%").arg(qRound(zoom * 100)));
        m_zoomPanel->adjustSize();
    });

    applyTheme(m_theme);
    refreshLayers();
    m_canvas->setFocus();

    m_savedRevision = m_doc.revision();
    auto* titleTimer = new QTimer(this);
    connect(titleTimer, &QTimer::timeout, this, &MainWindow::updateTitle);
    titleTimer->start(500);
    updateTitle();
}

// ---------------------------------------------------------------- menús y atajos

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(QStringLiteral("&Archivo"));
    file->addAction(QStringLiteral("Nuevo"), QKeySequence::New, this, &MainWindow::newDocument);
    file->addAction(QStringLiteral("Abrir…"), QKeySequence::Open, this, &MainWindow::openDocument);
    file->addAction(QStringLiteral("Guardar"), QKeySequence::Save, this, &MainWindow::saveDocument);
    file->addAction(QStringLiteral("Guardar como…"), QKeySequence::SaveAs, this, &MainWindow::saveDocumentAs);
    file->addSeparator();
    file->addAction(QStringLiteral("Exportar PNG…"), QKeySequence(QStringLiteral("Ctrl+Shift+E")),
                    this, &MainWindow::exportPng);
    file->addSeparator();
    file->addAction(QStringLiteral("Salir"), QKeySequence::Quit, this, &QWidget::close);

    QMenu* edit = menuBar()->addMenu(QStringLiteral("&Editar"));
    edit->addAction(QStringLiteral("Deshacer"), QKeySequence::Undo, m_canvas, &Canvas::undo);
    auto* redo = edit->addAction(QStringLiteral("Rehacer"), m_canvas, &Canvas::redo);
    redo->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Shift+Z")), QKeySequence(QStringLiteral("Ctrl+Y"))});
    edit->addSeparator();
    edit->addAction(QStringLiteral("Pegar imagen"), QKeySequence::Paste, this, &MainWindow::paste);

    QMenu* view = menuBar()->addMenu(QStringLiteral("&Ver"));
    QMenu* bgMenu = view->addMenu(QStringLiteral("Fondo"));
    auto* bgGroup = new QActionGroup(this);
    const std::pair<QString, Background> backgrounds[] = {
        {QStringLiteral("Liso"), Background::Plain},
        {QStringLiteral("Punteado"), Background::Dots},
        {QStringLiteral("Cuadriculado"), Background::Grid},
        {QStringLiteral("Rayado"), Background::Lines},
    };
    for (const auto& [name, bg] : backgrounds) {
        QAction* a = bgMenu->addAction(name, this, [this, bg] { m_canvas->setBackground(bg); });
        a->setCheckable(true);
        a->setChecked(bg == Background::Dots);
        bgGroup->addAction(a);
    }
    QMenu* themeMenu = view->addMenu(QStringLiteral("Tema"));
    auto* themeGroup = new QActionGroup(this);
    const std::pair<QString, ThemeMode> modes[] = {
        {QStringLiteral("Según el sistema"), ThemeMode::System},
        {QStringLiteral("Claro"), ThemeMode::Light},
        {QStringLiteral("Oscuro"), ThemeMode::Dark},
    };
    for (const auto& [name, mode] : modes) {
        QAction* a = themeMenu->addAction(name, this, [this, mode] { setThemeMode(mode); });
        a->setCheckable(true);
        a->setChecked(mode == m_mode);
        themeGroup->addAction(a);
    }
    view->addAction(QStringLiteral("Zoom 100%"), QKeySequence(QStringLiteral("Ctrl+0")),
                    m_canvas, &Canvas::resetZoom);

    QMenu* about = menuBar()->addMenu(QStringLiteral("Acerca &de"));
    about->addAction(QStringLiteral("Acerca de Tintarella"), this, [this] {
        QMessageBox::about(this, QStringLiteral("Tintarella"),
            QStringLiteral("<b>Tintarella 0.1</b><br>Cuaderno raster para tableta gráfica.<br><br>"
                           "Espacio: mover · Ctrl+Espacio: zoom · Shift: línea recta<br>"
                           "B: pincel · E: goma · I: cuentagotas · H: mano · X: alternar color activo"));
    });

    // Atajos de herramientas, activos en toda la ventana.
    auto shortcut = [this](const char* keys, auto fn) {
        auto* a = new QAction(this);
        a->setShortcut(QKeySequence(QString::fromLatin1(keys)));
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
    };
    shortcut("B", [this] { m_canvas->setTool(Tool::Brush); });
    shortcut("E", [this] { m_canvas->setTool(Tool::Eraser); });
    shortcut("I", [this] { m_canvas->setTool(Tool::Eyedropper); });
    shortcut("H", [this] { m_canvas->setTool(Tool::Hand); });
    shortcut("X", [this] { setActiveColor(1 - m_active); });
}

// ---------------------------------------------------------------- paneles flotantes

QFrame* MainWindow::makePanel() {
    auto* panel = new QFrame(m_canvas);
    panel->setObjectName(QStringLiteral("panel"));
    panel->setAttribute(Qt::WA_NoMousePropagation);   // un clic en el panel no dibuja en el lienzo
    auto* layout = new QHBoxLayout(panel);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    return panel;
}

QToolButton* MainWindow::makeButton(const QString& icon, const QString& tip, QWidget* parent) {
    auto* b = new QToolButton(parent);
    b->setIcon(themedIcon(icon, m_theme.ink));
    m_icons.emplace_back(b, icon);
    b->setIconSize(QSize(kIconSize, kIconSize));
    b->setFixedSize(kButtonSize, kButtonSize);
    b->setToolTip(tip);
    b->setFocusPolicy(Qt::NoFocus);   // el foco queda en el lienzo (para Espacio)
    parent->layout()->addWidget(b);
    return b;
}

void MainWindow::addToolButton(QWidget* panel, const QString& icon, const QString& tip, Tool tool) {
    QToolButton* b = makeButton(icon, tip, panel);
    b->setCheckable(true);
    b->setChecked(m_canvas->tool() == tool);
    m_toolButtons[tool] = b;
    connect(b, &QToolButton::clicked, this, [this, b, tool] {
        // Tocar la herramienta que ya está activa abre sus opciones.
        if (m_canvas->tool() == tool && (tool == Tool::Brush || tool == Tool::Eraser))
            showToolPopup(tool, b);
        else
            m_canvas->setTool(tool);
        b->setChecked(m_canvas->tool() == tool);
    });
}

void MainWindow::addDisabledButton(QWidget* panel, const QString& icon, const QString& tip) {
    QToolButton* b = makeButton(icon, tip + QStringLiteral(" (próximamente)"), panel);
    b->setEnabled(false);
}

void MainWindow::buildOverlays() {
    // Colores
    m_colorsPanel = makePanel();
    for (int i = 0; i < 2; ++i) {
        m_swatches[i] = new SwatchButton(m_colorsPanel);
        m_swatches[i]->setFixedSize(kButtonSize, kButtonSize);
        m_swatches[i]->setFocusPolicy(Qt::NoFocus);
        m_swatches[i]->setToolTip(i == 0
            ? QStringLiteral("Color principal. Tocalo para usarlo; si ya está en uso, tocalo para cambiarlo")
            : QStringLiteral("Color secundario (X alterna). Tocalo para usarlo; si ya está en uso, tocalo para cambiarlo"));
        m_colorsPanel->layout()->addWidget(m_swatches[i]);
        connect(m_swatches[i], &QToolButton::clicked, this, [this, i] {
            if (m_active == i)
                chooseColor();      // ya estaba activo: abre el selector
            else
                setActiveColor(i);  // primero se activa
        });
    }

    // Herramientas
    m_toolsPanel = makePanel();
    addDisabledButton(m_toolsPanel, QStringLiteral("select"), QStringLiteral("Selección"));
    addToolButton(m_toolsPanel, QStringLiteral("brush"), QStringLiteral("Pincel (B)"), Tool::Brush);
    addToolButton(m_toolsPanel, QStringLiteral("eraser"), QStringLiteral("Goma (E)"), Tool::Eraser);
    addDisabledButton(m_toolsPanel, QStringLiteral("fill"), QStringLiteral("Relleno"));
    addDisabledButton(m_toolsPanel, QStringLiteral("shapes"), QStringLiteral("Formas"));
    addToolButton(m_toolsPanel, QStringLiteral("eyedropper"), QStringLiteral("Cuentagotas (I)"), Tool::Eyedropper);
    addDisabledButton(m_toolsPanel, QStringLiteral("lasso"), QStringLiteral("Lazo"));
    addToolButton(m_toolsPanel, QStringLiteral("hand"), QStringLiteral("Mano (H o mantener Espacio)"), Tool::Hand);

    // Botón de capas + panel desplegable
    m_layersButtonPanel = makePanel();
    QToolButton* layersButton = makeButton(QStringLiteral("layers"), QStringLiteral("Capas"), m_layersButtonPanel);
    layersButton->setCheckable(true);

    m_layersPanel = new QFrame(m_canvas);
    m_layersPanel->setObjectName(QStringLiteral("panel"));
    m_layersPanel->setAttribute(Qt::WA_NoMousePropagation);
    auto* layersLayout = new QVBoxLayout(m_layersPanel);
    layersLayout->setContentsMargins(10, 10, 10, 10);
    auto* title = new QLabel(QStringLiteral("<b>Capas</b>"), m_layersPanel);
    title->setStyleSheet(QStringLiteral("font-size: 18px;"));
    m_layerList = new QListWidget(m_layersPanel);
    m_layerDelegate = new LayerDelegate(m_layerList);
    m_layerList->setItemDelegate(m_layerDelegate);
    m_layerList->setMouseTracking(true);   // para resaltar la fila bajo el puntero
    m_layerList->setToolTip(QStringLiteral("Doble clic para renombrar · ojo = mostrar u ocultar"));
    layersLayout->addWidget(title);
    layersLayout->addWidget(m_layerList);
    auto* layerButtons = new QWidget(m_layersPanel);
    layerButtons->setLayout(new QHBoxLayout);
    layerButtons->layout()->setContentsMargins(0, 0, 0, 0);
    QToolButton* addLayer = makeButton(QStringLiteral("plus"), QStringLiteral("Nueva capa"), layerButtons);
    QToolButton* removeLayer = makeButton(QStringLiteral("minus"), QStringLiteral("Borrar capa"), layerButtons);
    static_cast<QHBoxLayout*>(layerButtons->layout())->insertStretch(1);
    layersLayout->addWidget(layerButtons);
    m_layersPanel->hide();

    connect(layersButton, &QToolButton::toggled, m_layersPanel, &QWidget::setVisible);
    connect(addLayer, &QToolButton::clicked, this, [this] {
        m_doc.addLayer();
        refreshLayers();
    });
    connect(removeLayer, &QToolButton::clicked, this, [this] {
        m_doc.removeLayer(m_doc.current);
        refreshLayers();
        m_canvas->update();
    });
    connect(m_layerList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_refreshingLayers && row >= 0)
            m_doc.current = layerIndexForRow(row);
    });
    connect(m_layerList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (m_refreshingLayers)
            return;
        Layer& layer = *m_doc.layers[layerIndexForRow(m_layerList->row(item))];
        layer.visible = item->data(Qt::UserRole).toBool();
        layer.name = item->text();
        m_doc.markChanged();
        m_canvas->update();
    });

    // Zoom (abajo a la izquierda)
    m_zoomPanel = new QWidget(m_canvas);
    m_zoomPanel->setAttribute(Qt::WA_NoMousePropagation);
    auto* zoomLayout = new QHBoxLayout(m_zoomPanel);
    zoomLayout->setContentsMargins(0, 0, 0, 0);
    QToolButton* zoomOut = makeButton(QStringLiteral("zoom-out"), QStringLiteral("Alejar"), m_zoomPanel);
    QToolButton* zoomIn = makeButton(QStringLiteral("zoom-in"), QStringLiteral("Acercar"), m_zoomPanel);
    zoomOut->setObjectName(QStringLiteral("round"));
    zoomIn->setObjectName(QStringLiteral("round"));
    m_zoomLabel = new QLabel(QStringLiteral("100%"), m_zoomPanel);
    m_zoomLabel->setStyleSheet(QStringLiteral("color: #555; padding-left: 6px;"));
    zoomLayout->addWidget(m_zoomLabel);
    connect(zoomOut, &QToolButton::clicked, this, [this] { m_canvas->zoomStep(-1); });
    connect(zoomIn, &QToolButton::clicked, this, [this] { m_canvas->zoomStep(+1); });
}

void MainWindow::layoutOverlays() {
    const QSize s = m_canvas->size();
    for (QWidget* w : {static_cast<QWidget*>(m_colorsPanel), static_cast<QWidget*>(m_toolsPanel),
                       static_cast<QWidget*>(m_layersButtonPanel), m_zoomPanel})
        w->adjustSize();

    m_colorsPanel->move(kMargin, kMargin);
    m_toolsPanel->move((s.width() - m_toolsPanel->width()) / 2, kMargin);
    m_layersButtonPanel->move(s.width() - m_layersButtonPanel->width() - kMargin, kMargin);
    m_zoomPanel->move(kMargin, s.height() - m_zoomPanel->height() - kMargin);

    const int panelWidth = 250;
    const int top = m_layersButtonPanel->geometry().bottom() + 8;
    m_layersPanel->setGeometry(s.width() - panelWidth - kMargin, top, panelWidth,
                               std::min(360, s.height() - top - kMargin));
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_canvas && event->type() == QEvent::Resize)
        layoutOverlays();
    return QMainWindow::eventFilter(watched, event);
}

// ---------------------------------------------------------------- opciones de herramienta

void MainWindow::showToolPopup(Tool tool, QToolButton* anchor) {
    auto* popup = new QFrame(this, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setObjectName(QStringLiteral("panel"));
    auto* form = new QFormLayout(popup);
    form->setContentsMargins(16, 14, 16, 14);
    form->setHorizontalSpacing(14);

    auto addSlider = [&](const QString& label, int min, int max, int value,
                         const QString& suffix, auto onChange) {
        auto* row = new QWidget(popup);
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        auto* slider = new QSlider(Qt::Horizontal, row);
        slider->setRange(min, max);
        slider->setValue(value);
        slider->setMinimumWidth(220);
        auto* valueLabel = new QLabel(QString::number(value) + suffix, row);
        valueLabel->setMinimumWidth(52);
        layout->addWidget(slider);
        layout->addWidget(valueLabel);
        connect(slider, &QSlider::valueChanged, popup, [valueLabel, suffix, onChange](int v) {
            valueLabel->setText(QString::number(v) + suffix);
            onChange(v);
        });
        form->addRow(label, row);
    };

    if (tool == Tool::Brush) {
        addSlider(QStringLiteral("Tamaño"), 1, 200, m_canvas->brushSize(), QStringLiteral(" px"),
                  [this](int v) { m_canvas->setBrushSize(v); });
        addSlider(QStringLiteral("Suavizado"), 0, 100, qRound(m_canvas->smoothing() * 100), QStringLiteral(" %"),
                  [this](int v) { m_canvas->setSmoothing(v / 100.0); });
    } else {
        addSlider(QStringLiteral("Tamaño"), 1, 300, m_canvas->eraserSize(), QStringLiteral(" px"),
                  [this](int v) { m_canvas->setEraserSize(v); });
    }

    popup->move(anchor->mapToGlobal(QPoint(0, anchor->height() + 12)));
    popup->show();
}

// ---------------------------------------------------------------- colores y capas

Theme MainWindow::resolveTheme() const {
    const bool dark = m_mode == ThemeMode::Dark || (m_mode == ThemeMode::System && m_systemDark);
    return dark ? darkTheme() : lightTheme();
}

void MainWindow::setThemeMode(ThemeMode mode) {
    m_mode = mode;
    QSettings().setValue(QStringLiteral("theme"), static_cast<int>(mode));
    applyTheme(resolveTheme());
}

void MainWindow::applyTheme(const Theme& t) {
    // Si los colores de dibujo siguen siendo los de fábrica, pasan a los de fábrica
    // del tema nuevo (así la tinta no queda negra sobre papel oscuro). Si el usuario
    // eligió otros, no se tocan.
    if (m_colors[0] == m_theme.defaultInk)
        m_colors[0] = t.defaultInk;
    if (m_colors[1] == m_theme.defaultSecondary)
        m_colors[1] = t.defaultSecondary;
    m_theme = t;

    QApplication::setPalette(paletteFor(t));
    setStyleSheet(styleSheetFor(t));
    m_canvas->setTheme(t);
    for (auto& [button, name] : m_icons)
        button->setIcon(themedIcon(name, t.ink));
    m_layerDelegate->setTheme(t, themedIcon(QStringLiteral("eye"), t.ink),
                              themedIcon(QStringLiteral("eye-off"), t.muted));
    m_layerList->viewport()->update();
    m_zoomLabel->setStyleSheet(QStringLiteral("color: %1; padding-left: 6px; font-size: 15px;")
                                   .arg(mixColors(t.ink, t.paper, 0.3).name()));
    m_canvas->setColor(m_colors[m_active]);
    refreshSwatches();
}

void MainWindow::setActiveColor(int slot) {
    m_active = slot;
    m_canvas->setColor(m_colors[m_active]);
    refreshSwatches();
}

// Cambia el color activo (el principal o el secundario, el que esté en uso).
void MainWindow::chooseColor() {
    const QColor c = QColorDialog::getColor(m_colors[m_active], this, QStringLiteral("Elegir color"));
    if (!c.isValid())
        return;
    m_colors[m_active] = c;
    m_canvas->setColor(c);
    refreshSwatches();
}

void MainWindow::refreshSwatches() {
    for (int i = 0; i < 2; ++i)
        m_swatches[i]->setSwatch(m_colors[i], i == m_active, m_theme.panel, m_theme.ink);
}

int MainWindow::layerIndexForRow(int row) const {
    // La lista muestra la capa de arriba primero.
    return static_cast<int>(m_doc.layers.size()) - 1 - row;
}

void MainWindow::refreshLayers() {
    m_refreshingLayers = true;
    m_layerList->clear();
    for (int i = static_cast<int>(m_doc.layers.size()) - 1; i >= 0; --i) {
        const Layer& layer = *m_doc.layers[i];
        auto* item = new QListWidgetItem(layer.name, m_layerList);
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setData(Qt::UserRole, layer.visible);
    }
    m_layerList->setCurrentRow(layerIndexForRow(m_doc.current));
    m_refreshingLayers = false;
}

void MainWindow::paste() {
    const QImage img = QApplication::clipboard()->image();
    if (img.isNull())
        return;
    m_canvas->pasteImage(img);
    refreshLayers();
}

void MainWindow::exportPng() {
    if (m_doc.bounds().isNull()) {
        QMessageBox::information(this, QStringLiteral("Exportar"), QStringLiteral("El lienzo está vacío."));
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Exportar PNG"),
                                                QStringLiteral("apunte.png"), QStringLiteral("PNG (*.png)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
        path += QStringLiteral(".png");
    m_canvas->exportPng(path);
}

// ---------------------------------------------------------------- archivos

namespace {
const QString kFileFilter = QStringLiteral("Cuaderno de Tintarella (*.tnt)");
}

void MainWindow::updateTitle() {
    const QString name = m_path.isEmpty() ? QStringLiteral("Sin título") : QFileInfo(m_path).completeBaseName();
    const bool dirty = m_doc.revision() != m_savedRevision;
    setWindowTitle(QStringLiteral("%1%2 — Tintarella").arg(dirty ? QStringLiteral("• ") : QString(), name));
}

bool MainWindow::maybeSave() {
    if (m_doc.revision() == m_savedRevision)
        return true;
    const auto answer = QMessageBox::question(
        this, QStringLiteral("Cambios sin guardar"),
        QStringLiteral("Hay cambios sin guardar. ¿Querés guardarlos?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return saveDocument();
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (maybeSave())
        event->accept();
    else
        event->ignore();
}

void MainWindow::newDocument() {
    if (!maybeSave())
        return;
    m_doc.clear();
    m_path.clear();
    m_savedRevision = m_doc.revision();
    refreshLayers();
    m_canvas->fitContent();
    updateTitle();
}

void MainWindow::openDocument() {
    if (!maybeSave())
        return;
    const QString dir = m_path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                         : QFileInfo(m_path).absolutePath();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Abrir"), dir, kFileFilter);
    if (path.isEmpty())
        return;
    QString error;
    if (!m_doc.load(path, &error)) {
        QMessageBox::warning(this, QStringLiteral("No se pudo abrir"), error);
        return;
    }
    m_path = path;
    m_savedRevision = m_doc.revision();
    refreshLayers();
    m_canvas->fitContent();
    updateTitle();
}

bool MainWindow::writeTo(const QString& path) {
    QString error;
    if (!m_doc.save(path, &error)) {
        QMessageBox::warning(this, QStringLiteral("No se pudo guardar"), error);
        return false;
    }
    m_path = path;
    m_savedRevision = m_doc.revision();
    updateTitle();
    return true;
}

bool MainWindow::saveDocument() {
    return m_path.isEmpty() ? saveDocumentAs() : writeTo(m_path);
}

bool MainWindow::saveDocumentAs() {
    const QString start = m_path.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/apunte.tnt")
        : m_path;
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Guardar como"), start, kFileFilter);
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QStringLiteral(".tnt"), Qt::CaseInsensitive))
        path += QStringLiteral(".tnt");
    return writeTo(path);
}
