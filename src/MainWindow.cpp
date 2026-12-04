#include "MainWindow.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QColorDialog>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kButtonSize = 52;   // grandes, para acertarles con el lápiz
constexpr int kIconSize = 30;
constexpr int kMargin = 12;

const char* kStyle = R"(
QFrame#panel { background: white; border: 2px solid #222; border-radius: 14px; }
QFrame#panel QLabel { color: #222; background: transparent; border: none; font-size: 15px; }
QToolButton { background: white; color: #222; border: 2px solid #222; border-radius: 10px; }
QToolButton:hover { background: #f2f2f2; }
QToolButton:pressed { background: #ffe3e3; }
QToolButton:checked { background: #ffd6d6; }
QToolButton:disabled { border-color: #c4c4c4; }
QToolButton#round { border-radius: 26px; }
QListWidget { background: white; color: #222; border: none; outline: none; font-size: 16px; }
QListWidget::item { min-height: 46px; margin: 2px 0; padding-left: 6px; border-radius: 9px; }
QListWidget::item:hover { background: #f3f3f3; }
QListWidget::item:selected { background: #ffd6d6; color: #222; }
QListWidget::indicator { width: 24px; height: 24px; border: 2px solid #222; border-radius: 7px; background: white; }
QListWidget::indicator:checked { background: #222; }
QListWidget QLineEdit { background: white; color: #222; border: 2px solid #222; border-radius: 6px; }
QSlider { min-height: 32px; }
)";

} // namespace

void SwatchButton::paintEvent(QPaintEvent*) {
    const QColor ink(0x22, 0x22, 0x22);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // Marco del botón: rosa y más grueso si es el color activo.
    const double frame = m_active ? 3.0 : 2.0;
    p.setPen(QPen(ink, frame));
    p.setBrush(m_active ? QColor(0xff, 0xd6, 0xd6) : QColor(Qt::white));
    p.drawRoundedRect(QRectF(rect()).adjusted(frame / 2, frame / 2, -frame / 2, -frame / 2), 10, 10);

    // Muestra de color: grande si está activo, más chica si no.
    const double inset = m_active ? 9.0 : 14.0;
    p.setPen(QPen(ink, 2));
    p.setBrush(m_color);
    p.drawRoundedRect(QRectF(rect()).adjusted(inset, inset, -inset, -inset), 6, 6);
}

MainWindow::MainWindow() {
    setWindowTitle(QStringLiteral("Tintarella"));
    resize(1280, 820);
    setStyleSheet(kStyle);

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

    refreshSwatches();
    refreshLayers();
    m_canvas->setFocus();
}

// ---------------------------------------------------------------- menús y atajos

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(QStringLiteral("&Archivo"));
    file->addAction(QStringLiteral("Nuevo"), QKeySequence::New, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Nuevo"),
                QStringLiteral("¿Descartar el lienzo actual?")) == QMessageBox::Yes) {
            m_doc.clear();
            refreshLayers();
            m_canvas->update();
        }
    });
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
    b->setIcon(QIcon(QStringLiteral(":/icons/%1.svg").arg(icon)));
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
            ? QStringLiteral("Color principal. Tocalo para usarlo; tocalo de nuevo para cambiarlo")
            : QStringLiteral("Color secundario (X alterna). Tocalo para usarlo; tocalo de nuevo para cambiarlo"));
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
    m_layerList->setToolTip(QStringLiteral("Doble clic para renombrar · casilla = visible"));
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
        layer.visible = item->checkState() == Qt::Checked;
        layer.name = item->text();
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
        m_swatches[i]->setSwatch(m_colors[i], i == m_active);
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
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
        item->setCheckState(layer.visible ? Qt::Checked : Qt::Unchecked);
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
