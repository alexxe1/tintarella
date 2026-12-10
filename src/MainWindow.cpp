#include "MainWindow.h"

#include "ColorPicker.h"
#include "I18n.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QColorDialog>
#include <QEvent>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QProgressDialog>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QFontComboBox>
#include <QShortcut>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QGridLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTabletEvent>
#include <QPainter>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <memory>

using i18n::T;

namespace {

constexpr int kButtonSize = 52;   // big, easy to hit with the pen
constexpr int kIconSize = 30;
constexpr int kMargin = 12;

// Stylesheet template: the @names@ are replaced with the theme colors.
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
QToolButton#joinLeft { border-top-right-radius: 0; border-bottom-right-radius: 0; }
QToolButton#joinRight { border-top-left-radius: 0; border-bottom-left-radius: 0; border-left-width: 0; }
QFrame#panel QLineEdit { background: @panel@; color: @ink@; border: 2px solid @border@; border-radius: 10px; padding: 6px 10px; font-size: 18px; min-height: 30px; }
QLabel#toast { background: @panel@; color: @ink@; border: 2px solid @border@; border-radius: 12px; padding: 10px 18px; font-size: 15px; }
QSlider { min-height: 44px; }
QSlider::groove:horizontal { height: 14px; background: @track@; border-radius: 7px; }
QSlider::sub-page:horizontal { background: @accentStrong@; border-radius: 7px; }
QSlider::handle:horizontal { width: 30px; height: 30px; margin: -10px 0; border-radius: 17px; background: @panel@; border: 2px solid @border@; }
QSlider::handle:horizontal:pressed { background: @accent@; }
)";

QString styleSheetFor(const Theme& t) {
    QString s = QString::fromLatin1(kStyleTemplate);
    const std::pair<const char*, QColor> tokens[] = {
        {"@panel@", t.panel}, {"@ink@", t.ink}, {"@border@", t.border}, {"@hover@", t.hover},
        {"@pressed@", t.pressed}, {"@accent@", t.accent}, {"@disabled@", t.disabled},
        {"@track@", t.track}, {"@accentStrong@", t.accentStrong},
    };
    for (const auto& [token, color] : tokens)
        s.replace(QLatin1String(token), color.name());
    return s;
}

// Palette for menus, dialogs and everything without its own style.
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

// Icons are black SVGs (#222): they are recolored to match the theme.
QIcon themedIcon(const QString& name, const QColor& color) {
    QFile file(QStringLiteral(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QByteArray svg = file.readAll();
    svg.replace("#222", color.name().toLatin1());
    QSvgRenderer renderer(svg);
    QPixmap pixmap(kIconSize * 2, kIconSize * 2);   // double size so it looks sharp on HiDPI screens
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(2.0);
    return QIcon(pixmap);
}

// Tools with options show a small triangle and open a panel when tapped again.
bool toolHasOptions(Tool tool) {
    return tool == Tool::Brush || tool == Tool::Eraser || tool == Tool::Fill || tool == Tool::Shapes;
}

} // namespace

// Draws each row of the layer list: eye (visible / hidden) + name.
// Visibility is stored in Qt::UserRole; tapping the eye toggles it.
class LayerDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void setTheme(const Theme& theme, const QIcon& eyeOn, const QIcon& eyeOff, const QIcon& lockOn, const QIcon& lockOff) {
        m_theme = theme;
        m_eyeOn = eyeOn;
        m_eyeOff = eyeOff;
        m_lockOn = lockOn;
        m_lockOff = lockOff;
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
        const QPixmap thumb = index.data(Qt::DecorationRole).value<QPixmap>();
        if (!thumb.isNull()) {
            const QRect tr = thumbRect(row);
            p->setOpacity(visible ? 1.0 : 0.45);
            p->drawPixmap(tr, thumb);
            p->setOpacity(1.0);
            p->setBrush(Qt::NoBrush);
            p->setPen(QPen(m_theme.border, 1.5));
            p->drawRoundedRect(QRectF(tr).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
        }
        const bool locked = index.data(Qt::UserRole + 1).toBool();
        (locked ? m_lockOn : m_lockOff).paint(p, lockRect(row));
        p->setPen(visible ? m_theme.ink : m_theme.muted);
        p->setFont(opt.font);
        QRect text = textRect(row);
        // Opacity below 100%: shown small, at the right end of the name.
        const int percent = index.data(Qt::UserRole + 2).isValid() ? index.data(Qt::UserRole + 2).toInt() : 100;
        if (percent < 100) {
            const QString label = QStringLiteral("%1%").arg(percent);
            const int w = opt.fontMetrics.horizontalAdvance(label) + 6;
            p->setPen(m_theme.muted);
            p->drawText(QRect(text.right() - w, text.y(), w, text.height()), Qt::AlignVCenter | Qt::AlignRight, label);
            text.setRight(text.right() - w - 4);
            p->setPen(visible ? m_theme.ink : m_theme.muted);
        }
        p->drawText(text, Qt::AlignVCenter | Qt::AlignLeft,
                    opt.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        p->restore();
    }

    bool editorEvent(QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& opt,
                     const QModelIndex& index) override {
        if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseButtonDblClick) {
            const auto* me = static_cast<QMouseEvent*>(event);
            const QRect row = opt.rect.adjusted(0, 2, 0, -2);
            if (eyeRect(row).contains(me->position().toPoint())) {
                if (event->type() == QEvent::MouseButtonRelease)
                    model->setData(index, !index.data(Qt::UserRole).toBool(), Qt::UserRole);
                return true;   // over the eye: no renaming or selecting
            }
            if (lockRect(row).contains(me->position().toPoint())) {   // the lock toggles "locked"
                if (event->type() == QEvent::MouseButtonRelease)
                    model->setData(index, !index.data(Qt::UserRole + 1).toBool(), Qt::UserRole + 1);
                return true;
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
    static QRect thumbRect(const QRect& row) {
        return QRect(row.left() + 48, row.top() + (row.height() - 40) / 2, 40, 40);
    }
    static QRect lockRect(const QRect& row) {
        return QRect(row.right() - 8 - 34, row.top() + (row.height() - 34) / 2, 34, 34);
    }
    static QRect textRect(const QRect& row) { return row.adjusted(98, 4, -50, -4); }

    Theme m_theme = lightTheme();
    QIcon m_eyeOn, m_eyeOff, m_lockOn, m_lockOff;
};

void ToolButton::paintEvent(QPaintEvent* event) {
    QToolButton::paintEvent(event);
    if (!m_hasOptions)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(palette().buttonText());
    p.drawPolygon(QPolygonF({{8, 7}, {18, 7}, {13, 13}}));   // tiny ▼, top left
}

void SwatchButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    // The active color grows and the other shrinks. No frame or background.
    const double size = m_active ? 42.0 : 26.0;
    const QRectF r(QPointF((width() - size) / 2.0, (height() - size) / 2.0), QSizeF(size, size));
    p.setPen(Qt::NoPen);
    p.setBrush(m_color);
    // A color almost equal to the panel's (white, for example) would get lost:
    // only then is a thin outline drawn.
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

    // Saved tool preferences (defaults if there are none).
    {
        QSettings s;
        m_canvas->setBrushSize(s.value(QStringLiteral("brush/size"), defaults::brushSize).toInt());
        m_canvas->setSmoothing(s.value(QStringLiteral("brush/smoothing"), defaults::smoothing).toDouble());
        m_canvas->setPressureSensitivity(s.value(QStringLiteral("brush/sensitivity"), defaults::pressureSensitivity).toDouble());
        m_canvas->setEraserSize(s.value(QStringLiteral("eraser/size"), defaults::eraserSize).toInt());
        m_canvas->setShapeSize(s.value(QStringLiteral("shapes/size"), defaults::shapeSize).toInt());
        m_canvas->setShapeKind(static_cast<ShapeKind>(std::clamp(s.value(QStringLiteral("shapes/kind"), 0).toInt(), 0, 4)));
        AxesOptions axes;
        axes.xMin = s.value(QStringLiteral("shapes/axesXMin"), axes.xMin).toInt();
        axes.xMax = s.value(QStringLiteral("shapes/axesXMax"), axes.xMax).toInt();
        axes.yMin = s.value(QStringLiteral("shapes/axesYMin"), axes.yMin).toInt();
        axes.yMax = s.value(QStringLiteral("shapes/axesYMax"), axes.yMax).toInt();
        const int oldStep = s.value(QStringLiteral("shapes/axesStep"), 1).toInt();   // before X and Y had their own
        axes.stepX = s.value(QStringLiteral("shapes/axesStepX"), oldStep).toInt();
        axes.stepY = s.value(QStringLiteral("shapes/axesStepY"), oldStep).toInt();
        axes.grid = s.value(QStringLiteral("shapes/axesGrid"), axes.grid).toBool();
        m_canvas->setAxesOptions(axes);
        m_canvas->setShapeFilled(s.value(QStringLiteral("shapes/filled"), false).toBool());
        m_canvas->setTextSize(s.value(QStringLiteral("text/size"), 32).toInt());
        m_canvas->setTextFamily(s.value(QStringLiteral("text/family")).toString());
        m_canvas->setFillTolerance(s.value(QStringLiteral("fill/tolerance"), defaults::fillTolerance).toDouble());
        m_canvas->setBackground(static_cast<Background>(std::clamp(s.value(QStringLiteral("view/background"), 1).toInt(), 0, 3)));
    }

    buildMenus();
    buildOverlays();

    connect(m_canvas, &Canvas::toolChanged, this, [this](Tool tool) {
        closeToolPopup();
        for (auto& [t, button] : m_toolButtons)
            button->setChecked(t == tool);
    });
    connect(m_canvas, &Canvas::floatingChanged, this, [this](bool active) {
        for (QWidget* b : m_flipButtons)   // flipping only makes sense for an image
            b->setVisible(m_canvas->hasFloating());
        m_floatPanel->setVisible(active);
        if (active)
            layoutOverlays();
    });
    connect(m_canvas, &Canvas::layersChanged, this, &MainWindow::refreshLayers);
    connect(m_canvas, &Canvas::message, this, &MainWindow::showToast);
    connect(m_canvas, &Canvas::colorPicked, this, [this](const QColor& color) {
        m_colors[m_active] = color;   // the eyedropper replaces the active color
        if (m_colorPicker)
            m_colorPicker->setColor(color);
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
    connect(titleTimer, &QTimer::timeout, this, [this] {
        if (m_layersPanel->isVisible() && m_thumbRevision != m_doc.revision())
            updateLayerThumbnails();
    });
    titleTimer->start(500);
    updateTitle();
}

// ---------------------------------------------------------------- menus and shortcuts

void MainWindow::buildMenus() {
    QMenu* file = menuBar()->addMenu(T("&File"));
    file->addAction(T("New"), QKeySequence::New, this, &MainWindow::newDocument);
    file->addAction(T("Open…"), QKeySequence::Open, this, &MainWindow::openDocument);
    m_recentMenu = file->addMenu(T("Open recent"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildRecentMenu);
    rebuildRecentMenu();
    file->addAction(T("Save"), QKeySequence::Save, this, &MainWindow::saveDocument);
    file->addAction(T("Save as…"), QKeySequence::SaveAs, this, &MainWindow::saveDocumentAs);
    file->addSeparator();
    file->addAction(T("Export PNG…"), QKeySequence(QStringLiteral("Ctrl+Shift+E")),
                    this, &MainWindow::exportPng);
    file->addAction(T("Export PDF…"), QKeySequence(QStringLiteral("Ctrl+Shift+P")),
                    this, &MainWindow::exportPdf);
    file->addSeparator();
    file->addAction(T("Quit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu* edit = menuBar()->addMenu(T("&Edit"));
    edit->addAction(T("Undo"), QKeySequence::Undo, m_canvas, &Canvas::undo);
    auto* redo = edit->addAction(T("Redo"), m_canvas, &Canvas::redo);
    redo->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Shift+Z")), QKeySequence(QStringLiteral("Ctrl+Y"))});
    edit->addSeparator();
    edit->addAction(T("Copy"), QKeySequence::Copy, this, &MainWindow::copySelection);
    edit->addAction(T("Cut"), QKeySequence::Cut, this, &MainWindow::cutSelection);
    edit->addAction(T("Delete selection"), m_canvas, &Canvas::deleteSelection);
    edit->addAction(T("Select all"), QKeySequence::SelectAll, m_canvas, &Canvas::selectAll);
    edit->addAction(T("Deselect"), QKeySequence(QStringLiteral("Ctrl+D")), m_canvas, &Canvas::deselect);
    edit->addSeparator();
    edit->addAction(T("Transform layer"), QKeySequence(QStringLiteral("Ctrl+T")), m_canvas, &Canvas::transformLayer);
    edit->addAction(T("Flip horizontal"), m_canvas, [this] { m_canvas->flipSelection(true); });
    edit->addAction(T("Flip vertical"), m_canvas, [this] { m_canvas->flipSelection(false); });
    edit->addAction(T("Paste image"), QKeySequence::Paste, this, &MainWindow::paste);

    QMenu* view = menuBar()->addMenu(T("&View"));
    QMenu* bgMenu = view->addMenu(T("Background"));
    auto* bgGroup = new QActionGroup(this);
    const std::pair<QString, Background> backgrounds[] = {
        {T("Plain"), Background::Plain},
        {T("Dots"), Background::Dots},
        {T("Grid"), Background::Grid},
        {T("Lines"), Background::Lines},
    };
    for (const auto& [name, bg] : backgrounds) {
        QAction* a = bgMenu->addAction(name, this, [this, bg] {
            m_canvas->setBackground(bg);
            QSettings().setValue(QStringLiteral("view/background"), int(bg));
        });
        a->setCheckable(true);
        a->setChecked(bg == m_canvas->background());
        bgGroup->addAction(a);
    }
    QMenu* themeMenu = view->addMenu(T("Theme"));
    auto* themeGroup = new QActionGroup(this);
    const std::pair<QString, ThemeMode> modes[] = {
        {T("Follow system"), ThemeMode::System},
        {T("Light"), ThemeMode::Light},
        {T("Dark"), ThemeMode::Dark},
    };
    for (const auto& [name, mode] : modes) {
        QAction* a = themeMenu->addAction(name, this, [this, mode] { setThemeMode(mode); });
        a->setCheckable(true);
        a->setChecked(mode == m_mode);
        themeGroup->addAction(a);
    }
    QMenu* langMenu = view->addMenu(T("Language"));
    auto* langGroup = new QActionGroup(this);
    const std::pair<QString, QString> languages[] = {
        {QStringLiteral("English"), QStringLiteral("en")},
        {QStringLiteral("Español"), QStringLiteral("es")},
    };
    for (const auto& [name, code] : languages) {
        QAction* a = langMenu->addAction(name, this, [this, code] {
            QSettings().setValue(QStringLiteral("language"), code);
            QMessageBox::information(this, T("Language"), T("Restart Tintarella to apply the language change."));
        });
        a->setCheckable(true);
        a->setChecked(code == i18n::language());
        langGroup->addAction(a);
    }
    view->addAction(QStringLiteral("Zoom 100%"), QKeySequence(QStringLiteral("Ctrl+0")),
                    m_canvas, &Canvas::resetZoom);

    QMenu* about = menuBar()->addMenu(T("&About"));
    about->addAction(T("About Tintarella"), this, [this] {
        QMessageBox::about(this, QStringLiteral("Tintarella"),
            QStringLiteral("<b>Tintarella 1.0.0</b><br>%1<br><br>%2<br>%3")
                .arg(T("Raster notebook for graphics tablets."),
                     T("Space: pan · Ctrl+Space: zoom · Shift: straight line"),
                     T("B: brush · E: eraser · G: fill · U: shapes · I: eyedropper · H: hand · M: select · L: lasso · W: wand · X: toggle active color")));
    });

    about->addSeparator();
    about->addAction(T("Check for updates..."), this, [this] { checkForUpdates(true); });
    QAction* autoUpdate = about->addAction(T("Check for updates automatically"));
    autoUpdate->setCheckable(true);
    autoUpdate->setChecked(QSettings().value(QStringLiteral("updates/auto"), true).toBool());
    connect(autoUpdate, &QAction::toggled, this,
            [](bool on) { QSettings().setValue(QStringLiteral("updates/auto"), on); });

    m_updater = new Updater(this);
    connect(m_updater, &Updater::checked, this, [this](bool newer, const Updater::Release& release) {
        if (newer)
            offerUpdate(release);
        else if (m_manualUpdateCheck)
            QMessageBox::information(this, T("Updates"),
                                     T("You have the latest version (%1).").arg(Updater::currentVersion()));
    });
    connect(m_updater, &Updater::checkFailed, this, [this](const QString& why) {
        if (m_manualUpdateCheck)
            QMessageBox::warning(this, T("Updates"), T("Could not check for updates: %1").arg(why));
    });
    // A quiet check a few seconds after starting, at most once a day.
    QTimer::singleShot(4000, this, [this] {
        QSettings s;
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        if (!s.value(QStringLiteral("updates/auto"), true).toBool()
            || now - s.value(QStringLiteral("updates/lastCheck"), 0).toLongLong() < 24 * 3600)
            return;
        s.setValue(QStringLiteral("updates/lastCheck"), now);
        checkForUpdates(false);
    });

    // Tool shortcuts, active across the whole window.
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
    shortcut("M", [this] { m_canvas->setTool(Tool::Select); });
    shortcut("L", [this] { m_canvas->setTool(Tool::Lasso); });
    shortcut("W", [this] { m_canvas->setTool(Tool::Wand); });
    shortcut("G", [this] { m_canvas->setTool(Tool::Fill); });
    shortcut("U", [this] { m_canvas->setTool(Tool::Shapes); });
    shortcut("T", [this] { m_canvas->setTool(Tool::Text); });
    shortcut("X", [this] { setActiveColor(1 - m_active); });
}

// ---------------------------------------------------------------- floating panels

QFrame* MainWindow::makePanel() {
    auto* panel = new QFrame(m_canvas);
    panel->setObjectName(QStringLiteral("panel"));
    panel->setAttribute(Qt::WA_NoMousePropagation);   // a click on the panel does not draw on the canvas
    auto* layout = new QHBoxLayout(panel);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);
    return panel;
}

QToolButton* MainWindow::makeButton(const QString& icon, const QString& tip, QWidget* parent) {
    auto* b = new ToolButton(parent);
    b->setIcon(themedIcon(icon, m_theme.ink));
    m_icons.emplace_back(QPointer<QToolButton>(b), icon);
    b->setIconSize(QSize(kIconSize, kIconSize));
    b->setFixedSize(kButtonSize, kButtonSize);
    b->setToolTip(tip);
    b->setFocusPolicy(Qt::NoFocus);   // focus stays on the canvas (for Space)
    parent->layout()->addWidget(b);
    return b;
}

void MainWindow::addToolButton(QWidget* panel, const QString& icon, const QString& tip, Tool tool) {
    const bool hasOptions = toolHasOptions(tool);
    auto* b = static_cast<ToolButton*>(makeButton(
        icon, hasOptions ? tip + T(" · tap again for options") : tip, panel));
    b->setHasOptions(hasOptions);
    b->setCheckable(true);
    b->setChecked(m_canvas->tool() == tool);
    m_toolButtons[tool] = b;
    connect(b, &QToolButton::clicked, this, [this, b, tool] {
        // Tapping the already active tool opens its options.
        if (m_canvas->tool() == tool && toolHasOptions(tool))
            showToolPopup(tool, b);
        else
            m_canvas->setTool(tool);
        b->setChecked(m_canvas->tool() == tool);
    });
}

void MainWindow::showToast(const QString& text) {
    m_toast->setText(text);
    m_toast->adjustSize();
    m_toast->move((m_canvas->width() - m_toast->width()) / 2, m_canvas->height() - m_toast->height() - 80);
    m_toast->show();
    m_toast->raise();
    m_toastTimer->start(2600);
}

void MainWindow::buildOverlays() {
    // Colors
    m_colorsPanel = makePanel();
    for (int i = 0; i < 2; ++i) {
        m_swatches[i] = new SwatchButton(m_colorsPanel);
        m_swatches[i]->setFixedSize(kButtonSize, kButtonSize);
        m_swatches[i]->setFocusPolicy(Qt::NoFocus);
        m_swatches[i]->setToolTip(i == 0
            ? T("Primary color. Tap to use it; if it is already in use, tap to change it")
            : T("Secondary color (X toggles). Tap to use it; if it is already in use, tap to change it"));
        m_colorsPanel->layout()->addWidget(m_swatches[i]);
        connect(m_swatches[i], &QToolButton::clicked, this, [this, i] {
            if (m_active == i)
                chooseColor();      // already active: opens the picker
            else
                setActiveColor(i);  // activate it first
        });
    }

    // Mirror mode: two buttons toggled independently (both together = symmetry on both axes)
    m_mirrorPanel = makePanel();
    QToolButton* mirrorV = makeButton(QStringLiteral("mirror-v"), T("Mirror across a vertical axis (drag the axis to move it)"), m_mirrorPanel);
    QToolButton* mirrorH = makeButton(QStringLiteral("mirror-h"), T("Mirror across a horizontal axis (drag the axis to move it)"), m_mirrorPanel);
    mirrorV->setCheckable(true);
    mirrorH->setCheckable(true);
    auto updateMirror = [this, mirrorV, mirrorH] { m_canvas->setMirror(mirrorV->isChecked(), mirrorH->isChecked()); };
    connect(mirrorV, &QToolButton::toggled, this, updateMirror);
    connect(mirrorH, &QToolButton::toggled, this, updateMirror);

    // Tools
    m_toolsPanel = makePanel();
    addToolButton(m_toolsPanel, QStringLiteral("select"), T("Rectangle select (M)"), Tool::Select);
    addToolButton(m_toolsPanel, QStringLiteral("brush"), T("Brush (B)"), Tool::Brush);
    addToolButton(m_toolsPanel, QStringLiteral("eraser"), T("Eraser (E)"), Tool::Eraser);
    addToolButton(m_toolsPanel, QStringLiteral("fill"), T("Fill bucket (G)"), Tool::Fill);
    addToolButton(m_toolsPanel, QStringLiteral("shapes"), T("Shapes (U)"), Tool::Shapes);
    addToolButton(m_toolsPanel, QStringLiteral("text"), T("Text (T)"), Tool::Text);
    addToolButton(m_toolsPanel, QStringLiteral("eyedropper"), T("Eyedropper (I)"), Tool::Eyedropper);
    addToolButton(m_toolsPanel, QStringLiteral("lasso"), T("Lasso (L)"), Tool::Lasso);
    addToolButton(m_toolsPanel, QStringLiteral("wand"), T("Magic wand (W)"), Tool::Wand);
    addToolButton(m_toolsPanel, QStringLiteral("hand"), T("Hand (H or hold Space)"), Tool::Hand);

    // Layers button + drop-down panel
    m_layersButtonPanel = makePanel();
    QToolButton* layersButton = makeButton(QStringLiteral("layers"), T("Layers"), m_layersButtonPanel);
    layersButton->setCheckable(true);

    m_layersPanel = new QFrame(m_canvas);
    m_layersPanel->setObjectName(QStringLiteral("panel"));
    m_layersPanel->setAttribute(Qt::WA_NoMousePropagation);
    auto* layersLayout = new QVBoxLayout(m_layersPanel);
    layersLayout->setContentsMargins(10, 10, 10, 10);
    auto* title = new QLabel(QStringLiteral("<b>%1</b>").arg(T("Layers")), m_layersPanel);
    title->setStyleSheet(QStringLiteral("font-size: 18px;"));
    m_layerList = new QListWidget(m_layersPanel);
    m_layerDelegate = new LayerDelegate(m_layerList);
    m_layerList->setItemDelegate(m_layerDelegate);
    m_layerList->setSelectionMode(QAbstractItemView::ExtendedSelection);   // Ctrl/Shift + click to pick several
    // Dragging a row moves it (higher in the list = higher in the drawing).
    m_layerList->setDragDropMode(QAbstractItemView::InternalMove);
    m_layerList->setDefaultDropAction(Qt::MoveAction);
    m_layerList->setDragEnabled(true);
    m_layerList->setMouseTracking(true);   // to highlight the row under the pointer
    m_layerList->setToolTip(T("Double-click to rename · eye = show or hide"));
    layersLayout->addWidget(title);
    layersLayout->addWidget(m_layerList);
    // Opacity of the current layer: label, slider and value on one row.
    auto* opacityRow = new QWidget(m_layersPanel);
    auto* opacityLayout = new QHBoxLayout(opacityRow);
    opacityLayout->setContentsMargins(4, 0, 4, 0);
    m_opacitySlider = new QSlider(Qt::Horizontal, opacityRow);
    m_opacitySlider->setRange(0, 100);
    m_opacitySlider->setFocusPolicy(Qt::NoFocus);   // focus stays on the canvas (for Space)
    m_opacityValue = new QLabel(opacityRow);
    m_opacityValue->setMinimumWidth(48);
    m_opacityValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    opacityLayout->addWidget(new QLabel(T("Opacity"), opacityRow));
    opacityLayout->addWidget(m_opacitySlider, 1);
    opacityLayout->addWidget(m_opacityValue);
    layersLayout->addWidget(opacityRow);
    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int v) {
        m_opacityValue->setText(QStringLiteral("%1%").arg(v));
        if (m_refreshingLayers)
            return;
        m_doc.currentLayer().opacity = v / 100.0;
        m_doc.markChanged();
        m_refreshingLayers = true;   // changing an item's data fires itemChanged
        if (QListWidgetItem* item = m_layerList->item(layerIndexForRow(m_doc.current)))
            item->setData(Qt::UserRole + 2, v);
        m_refreshingLayers = false;
        m_canvas->update();
    });
    // A single row at the bottom: + − on the left (joined) and duplicate / merge on the right.
    auto* layerButtons = new QWidget(m_layersPanel);
    auto* buttonsRow = new QHBoxLayout(layerButtons);
    buttonsRow->setContentsMargins(0, 0, 0, 0);
    auto* leftGroup = new QWidget(layerButtons);
    auto* leftLayout = new QHBoxLayout(leftGroup);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(0);
    QToolButton* addLayer = makeButton(QStringLiteral("plus"), T("New layer"), leftGroup);
    QToolButton* removeLayer = makeButton(QStringLiteral("minus"), T("Delete layer"), leftGroup);
    addLayer->setObjectName(QStringLiteral("joinLeft"));    // two joined buttons, looking like one
    removeLayer->setObjectName(QStringLiteral("joinRight"));
    auto* rightGroup = new QWidget(layerButtons);
    auto* rightLayout = new QHBoxLayout(rightGroup);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(8);
    QToolButton* duplicateLayer = makeButton(QStringLiteral("duplicate"), T("Duplicate layer"), rightGroup);
    QToolButton* mergeLayers = makeButton(QStringLiteral("merge-down"),
        T("Merge layers: with the one below, or all the selected ones (Ctrl/Shift + click)"), rightGroup);
    buttonsRow->addWidget(leftGroup);
    buttonsRow->addStretch();
    buttonsRow->addWidget(rightGroup);
    layersLayout->addWidget(layerButtons);
    m_layersPanel->hide();

    connect(layersButton, &QToolButton::toggled, m_layersPanel, [this](bool on) {
        m_layersPanel->setVisible(on);
        if (on)
            updateLayerThumbnails();
    });
    connect(m_layerList->model(), &QAbstractItemModel::rowsMoved, this,
            [this](const QModelIndex&, int start, int, const QModelIndex&, int destRow) {
        if (m_refreshingLayers)
            return;
        // destRow counts rows before the dragged one is removed: moving down leaves one less.
        const int finalRow = destRow > start ? destRow - 1 : destRow;
        m_canvas->commitFloating();
        m_doc.moveLayer(layerIndexForRow(start), layerIndexForRow(finalRow));
        QTimer::singleShot(0, this, [this] {   // the list is rebuilt once the drag ends
            refreshLayers();
            m_canvas->update();
        });
    });
    connect(duplicateLayer, &QToolButton::clicked, this, [this] {
        m_canvas->commitFloating();
        m_doc.duplicateLayer(m_doc.current);
        refreshLayers();
        m_canvas->update();
    });
    connect(mergeLayers, &QToolButton::clicked, this, [this] {
        m_canvas->commitFloating();
        std::vector<int> picked;
        for (const QModelIndex& idx : m_layerList->selectionModel()->selectedRows())
            picked.push_back(layerIndexForRow(idx.row()));
        if (picked.size() < 2)   // without several picked: merges the current layer with the one below
            picked = {m_doc.current - 1, m_doc.current};
        for (int i : picked)
            if (i >= 0 && i < int(m_doc.layers.size()) && m_doc.layers[i]->locked) {
                showToast(T("This layer is locked."));
                return;
            }
        if (m_doc.mergeLayers(picked)) {
            refreshLayers();
            m_canvas->update();
        }
    });
    connect(addLayer, &QToolButton::clicked, this, [this] {
        m_doc.addLayer();
        refreshLayers();
    });
    connect(removeLayer, &QToolButton::clicked, this, [this] {
        m_canvas->commitFloating();   // if a layer was being transformed, it is confirmed before deleting
        if (m_doc.currentLayer().locked) {
            showToast(T("This layer is locked."));
            return;
        }
        m_doc.removeLayer(m_doc.current);
        refreshLayers();
        m_canvas->update();
    });
    connect(m_layerList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_refreshingLayers && row >= 0) {
            m_doc.current = layerIndexForRow(row);
            syncOpacitySlider();
        }
    });
    connect(m_layerList, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (m_refreshingLayers)
            return;
        Layer& layer = *m_doc.layers[layerIndexForRow(m_layerList->row(item))];
        layer.visible = item->data(Qt::UserRole).toBool();
        layer.locked = item->data(Qt::UserRole + 1).toBool();
        layer.name = item->text();
        m_doc.markChanged();
        m_canvas->update();
    });

    // Confirm / cancel the pasted image (the pen has no Enter or Esc at hand)
    m_floatPanel = makePanel();
    QToolButton* flipH = makeButton(QStringLiteral("flip-h"), T("Flip horizontal"), m_floatPanel);
    QToolButton* flipV = makeButton(QStringLiteral("flip-v"), T("Flip vertical"), m_floatPanel);
    connect(flipH, &QToolButton::clicked, this, [this] { m_canvas->flipFloating(true); });
    connect(flipV, &QToolButton::clicked, this, [this] { m_canvas->flipFloating(false); });
    m_flipButtons = {flipH, flipV};
    QToolButton* placeButton = makeButton(QStringLiteral("check"), T("Confirm (Enter)"), m_floatPanel);
    QToolButton* discardButton = makeButton(QStringLiteral("close"), T("Cancel (Esc)"), m_floatPanel);
    connect(placeButton, &QToolButton::clicked, m_canvas, &Canvas::commitFloating);
    connect(discardButton, &QToolButton::clicked, m_canvas, &Canvas::cancelFloating);
    m_floatPanel->hide();

    // Text: a box to type in, under the confirm / cancel buttons. What is typed shows up on the
    // canvas right away.
    m_textPanel = new QFrame(m_canvas);
    m_textPanel->setObjectName(QStringLiteral("panel"));
    m_textPanel->setAttribute(Qt::WA_NoMousePropagation);
    auto* textLayout = new QGridLayout(m_textPanel);
    textLayout->setContentsMargins(14, 12, 14, 12);
    textLayout->setHorizontalSpacing(12);
    m_textEdit = new QPlainTextEdit(m_textPanel);
    m_textEdit->setPlaceholderText(T("Type here…"));
    m_textEdit->setMinimumSize(380, 110);
    m_textEdit->setStyleSheet(QStringLiteral("font-size: 18px;"));
    m_textSizeSlider = new QSlider(Qt::Horizontal, m_textPanel);
    m_textSizeSlider->setRange(8, 200);
    m_textSizeSlider->setFocusPolicy(Qt::NoFocus);
    auto* sizeValue = new QLabel(m_textPanel);
    sizeValue->setMinimumWidth(64);
    sizeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // Font: a list with each name written in its own font. Tall rows, to pick them with the pen.
    auto* fontBox = new QFontComboBox(m_textPanel);
    fontBox->setFocusPolicy(Qt::NoFocus);
    fontBox->setMinimumHeight(48);
    fontBox->setStyleSheet(QStringLiteral("QFontComboBox { font-size: 16px; padding: 0 10px; }"
                                          "QAbstractItemView::item { min-height: 44px; }"));
    m_textFontBox = fontBox;
    textLayout->addWidget(m_textEdit, 0, 0, 1, 3);
    textLayout->addWidget(new QLabel(T("Font"), m_textPanel), 1, 0);
    textLayout->addWidget(fontBox, 1, 1, 1, 2);
    textLayout->addWidget(new QLabel(T("Size"), m_textPanel), 2, 0);
    textLayout->addWidget(m_textSizeSlider, 2, 1);
    textLayout->addWidget(sizeValue, 2, 2);
    connect(fontBox, &QFontComboBox::currentFontChanged, this, [this](const QFont& font) {
        m_canvas->setTextFamily(font.family());
        QSettings().setValue(QStringLiteral("text/family"), font.family());
        m_textEdit->setFocus();   // keep typing after choosing
    });
    m_textPanel->hide();
    connect(m_textEdit, &QPlainTextEdit::textChanged, this, [this] {
        m_canvas->setEditedText(m_textEdit->toPlainText());
    });
    connect(m_textSizeSlider, &QSlider::valueChanged, this, [this, sizeValue](int v) {
        sizeValue->setText(QStringLiteral("%1 px").arg(v));
        m_canvas->setTextSize(v);
        QSettings().setValue(QStringLiteral("text/size"), v);
    });
    // Ctrl+Enter confirms and Esc cancels, without leaving the box.
    auto* confirmKey = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), m_textEdit, nullptr, nullptr, Qt::WidgetShortcut);
    connect(confirmKey, &QShortcut::activated, m_canvas, &Canvas::commitText);
    auto* cancelKey = new QShortcut(QKeySequence(Qt::Key_Escape), m_textEdit, nullptr, nullptr, Qt::WidgetShortcut);
    connect(cancelKey, &QShortcut::activated, m_canvas, &Canvas::cancelText);
    connect(m_canvas, &Canvas::textEditStarted, this, [this](const QString& text, int size) {
        {
            const QSignalBlocker block(m_textEdit);
            m_textEdit->setPlainText(text);
        }
        m_textSizeSlider->setValue(size);
        {
            const QSignalBlocker block(m_textFontBox);
            m_textFontBox->setCurrentFont(QFont(m_canvas->textFamily()));
        }
        m_textPanel->show();
        m_textPanel->raise();
        layoutOverlays();
        m_textEdit->setFocus();
        m_textEdit->moveCursor(QTextCursor::End);
    });
    connect(m_canvas, &Canvas::textEditEnded, this, [this] {
        m_textPanel->hide();
        m_canvas->setFocus();
    });

    // Short notice (for example "this area is not closed")
    m_toast = new QLabel(m_canvas);
    m_toast->setObjectName(QStringLiteral("toast"));
    m_toast->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_toast->hide();
    m_toastTimer = new QTimer(this);
    m_toastTimer->setSingleShot(true);
    connect(m_toastTimer, &QTimer::timeout, m_toast, &QWidget::hide);

    // Zoom (bottom left)
    m_zoomPanel = new QWidget(m_canvas);
    m_zoomPanel->setAttribute(Qt::WA_NoMousePropagation);
    auto* zoomLayout = new QHBoxLayout(m_zoomPanel);
    zoomLayout->setContentsMargins(0, 0, 0, 0);
    QToolButton* zoomOut = makeButton(QStringLiteral("zoom-out"), T("Zoom out"), m_zoomPanel);
    QToolButton* zoomIn = makeButton(QStringLiteral("zoom-in"), T("Zoom in"), m_zoomPanel);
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
                       static_cast<QWidget*>(m_layersButtonPanel), static_cast<QWidget*>(m_floatPanel),
                       static_cast<QWidget*>(m_mirrorPanel), m_zoomPanel})
        w->adjustSize();

    m_colorsPanel->move(kMargin, kMargin);
    m_toolsPanel->move((s.width() - m_toolsPanel->width()) / 2, kMargin);
    m_layersButtonPanel->move(s.width() - m_layersButtonPanel->width() - kMargin, kMargin);
    m_mirrorPanel->move(m_layersButtonPanel->x() - m_mirrorPanel->width() - 10, kMargin);   // to the left of the layers button
    m_floatPanel->move((s.width() - m_floatPanel->width()) / 2, m_toolsPanel->geometry().bottom() + 14);
    // The typing box goes just above the text (the text grows downwards), or below it if there is no room.
    m_textPanel->adjustSize();
    const QRect text = m_canvas->editedTextRect();
    const int textTop = m_floatPanel->geometry().bottom() + 10;
    int y = text.top() - 24 - m_textPanel->height();
    if (y < textTop)
        y = std::min(text.bottom() + 24, s.height() - m_textPanel->height() - kMargin);
    m_textPanel->move(std::clamp(text.left() - 20, kMargin, std::max(kMargin, s.width() - m_textPanel->width() - kMargin)),
                      std::max(textTop, y));
    m_zoomPanel->move(kMargin, s.height() - m_zoomPanel->height() - kMargin);

    const int panelWidth = 290;
    const int top = m_layersButtonPanel->geometry().bottom() + 8;
    m_layersPanel->setGeometry(s.width() - panelWidth - kMargin, top, panelWidth,
                               std::min(440, s.height() - top - kMargin));
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_canvas) {
        switch (event->type()) {
        case QEvent::Resize:
            closeToolPopup();
            closeColorPicker();
            layoutOverlays();
            break;
        case QEvent::MouseButtonPress:
        case QEvent::TabletPress: {
            // Tapping the canvas (outside the options panel) closes it.
            const QPoint pos = event->type() == QEvent::TabletPress
                ? static_cast<QTabletEvent*>(event)->position().toPoint()
                : static_cast<QMouseEvent*>(event)->position().toPoint();
            if (m_toolPopup && !m_toolPopup->geometry().contains(pos))
                closeToolPopup();
            if (m_colorPicker && !m_colorPicker->geometry().contains(pos))
                closeColorPicker();
            break;
        }
        case QEvent::KeyPress:
            if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
                closeToolPopup();
                closeColorPicker();
            }
            break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

// ---------------------------------------------------------------- tool options

// Options panel below the button. It is a child widget of the canvas (not a
// Qt::Popup): that way it does not grab the keyboard and mouse of the whole system, and
// Alt+Tab or screenshots work with the panel open.
// It closes when the button is tapped again, on tapping the canvas, with Esc or when the tool changes.
void MainWindow::showToolPopup(Tool tool, QToolButton* anchor) {
    const bool sameTool = m_toolPopup && m_popupTool == tool;
    closeToolPopup();
    closeColorPicker();
    if (sameTool)
        return;   // tapping the same button again closes it

    std::erase_if(m_icons, [](const auto& entry) { return entry.first.isNull(); });   // icons of panels that are already closed

    auto* popup = new QFrame(m_canvas);
    popup->setObjectName(QStringLiteral("panel"));
    popup->setAttribute(Qt::WA_NoMousePropagation);
    auto* grid = new QGridLayout(popup);
    grid->setContentsMargins(18, 12, 18, 12);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(4);

    int row = 0;
    std::vector<std::function<void()>> resets;   // what "Reset to defaults" does, one action per option
    // `save` stores the preference (QSettings) as well as applying it to the canvas.
    auto addSlider = [&](const QString& label, int min, int max, int value, int defaultValue,
                         const QString& suffix, auto onChange) {
        auto* name = new QLabel(label, popup);
        auto* slider = new QSlider(Qt::Horizontal, popup);
        slider->setRange(min, max);
        slider->setValue(value);
        slider->setMinimumWidth(240);
        slider->setFocusPolicy(Qt::NoFocus);   // focus stays on the canvas (for Space, etc.)
        auto* valueLabel = new QLabel(QString::number(value) + suffix, popup);
        valueLabel->setMinimumWidth(64);
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        // The three cells of the row are vertically centered: label, slider and value line up.
        grid->addWidget(name, row, 0, Qt::AlignVCenter);
        grid->addWidget(slider, row, 1, Qt::AlignVCenter);
        grid->addWidget(valueLabel, row, 2, Qt::AlignVCenter);
        ++row;
        connect(slider, &QSlider::valueChanged, popup, [valueLabel, suffix, onChange](int v) {
            valueLabel->setText(QString::number(v) + suffix);
            onChange(v);
        });
        resets.push_back([slider, defaultValue] { slider->setValue(defaultValue); });
    };
    auto remember = [](const char* key, const QVariant& value) {
        QSettings().setValue(QString::fromLatin1(key), value);
    };

    switch (tool) {
    case Tool::Brush:
        addSlider(T("Size"), 1, 200, m_canvas->brushSize(), defaults::brushSize, QStringLiteral(" px"),
                  [this, remember](int v) { m_canvas->setBrushSize(v); remember("brush/size", v); });
        addSlider(T("Smoothing"), 0, 100, qRound(m_canvas->smoothing() * 100), qRound(defaults::smoothing * 100),
                  QStringLiteral(" %"),
                  [this, remember](int v) { m_canvas->setSmoothing(v / 100.0); remember("brush/smoothing", v / 100.0); });
        addSlider(T("Sensitivity"), 0, 100, qRound(m_canvas->pressureSensitivity() * 100),
                  qRound(defaults::pressureSensitivity * 100), QStringLiteral(" %"),
                  [this, remember](int v) { m_canvas->setPressureSensitivity(v / 100.0); remember("brush/sensitivity", v / 100.0); });
        break;
    case Tool::Eraser:
        addSlider(T("Size"), 1, 300, m_canvas->eraserSize(), defaults::eraserSize, QStringLiteral(" px"),
                  [this, remember](int v) { m_canvas->setEraserSize(v); remember("eraser/size", v); });
        break;
    case Tool::Fill:
        addSlider(T("Tolerance"), 0, 100, qRound(m_canvas->fillTolerance() * 100), qRound(defaults::fillTolerance * 100),
                  QStringLiteral(" %"),
                  [this, remember](int v) { m_canvas->setFillTolerance(v / 100.0); remember("fill/tolerance", v / 100.0); });
        break;
    case Tool::Shapes: {
        // Button row: Line · Rectangle · Ellipse · Arrow | Filled
        auto* kinds = new QWidget(popup);
        auto* kindsLayout = new QHBoxLayout(kinds);
        kindsLayout->setContentsMargins(0, 0, 0, 0);
        kindsLayout->setSpacing(6);
        struct KindInfo { ShapeKind kind; const char* icon; QString tip; };
        const KindInfo infos[] = {
            {ShapeKind::Line, "shape-line", T("Line")},
            {ShapeKind::Rectangle, "shape-rect", T("Rectangle")},
            {ShapeKind::Ellipse, "shape-ellipse", T("Ellipse")},
            {ShapeKind::Arrow, "shape-arrow", T("Arrow")},
            {ShapeKind::Axes, "shape-axes", T("Axes with scale")},
        };
        const bool axesKind = m_canvas->shapeKind() == ShapeKind::Axes;
        auto buttons = std::make_shared<std::vector<QPointer<QToolButton>>>();
        auto select = [this, remember, buttons, axesKind, anchor = QPointer<QToolButton>(anchor)](int index) {
            m_canvas->setShapeKind(static_cast<ShapeKind>(index));
            remember("shapes/kind", index);
            for (int i = 0; i < int(buttons->size()); ++i)
                if ((*buttons)[i])
                    (*buttons)[i]->setChecked(i == index);
            // The axes have options of their own: the panel is rebuilt to show or hide them.
            if ((index == int(ShapeKind::Axes)) != axesKind && anchor)
                QTimer::singleShot(0, this, [this, anchor] {
                    closeToolPopup();
                    if (anchor)
                        showToolPopup(Tool::Shapes, anchor);
                });
        };
        for (int i = 0; i < 5; ++i) {
            QToolButton* b = makeButton(QString::fromLatin1(infos[i].icon), infos[i].tip, kinds);
            b->setCheckable(true);
            b->setChecked(infos[i].kind == m_canvas->shapeKind());
            buttons->push_back(b);
            connect(b, &QToolButton::clicked, popup, [select, i] { select(i); });
        }
        kindsLayout->addSpacing(10);
        // The last button is "Filled", or "Grid" for the axes (they cannot be filled).
        QToolButton* filled = makeButton(axesKind ? QStringLiteral("grid") : QStringLiteral("shape-filled"),
                                         axesKind ? T("Grid") : T("Filled"), kinds);
        filled->setCheckable(true);
        filled->setChecked(axesKind ? m_canvas->axesOptions().grid : m_canvas->shapeFilled());
        connect(filled, &QToolButton::toggled, popup, [this, remember, axesKind](bool on) {
            if (axesKind) {
                AxesOptions o = m_canvas->axesOptions();
                o.grid = on;
                m_canvas->setAxesOptions(o);
                remember("shapes/axesGrid", on);
            } else {
                m_canvas->setShapeFilled(on);
                remember("shapes/filled", on);
            }
        });
        kindsLayout->addStretch();
        grid->addWidget(kinds, row++, 0, 1, 3);
        addSlider(T("Stroke"), 1, 100, m_canvas->shapeSize(), defaults::shapeSize, QStringLiteral(" px"),
                  [this, remember](int v) { m_canvas->setShapeSize(v); remember("shapes/size", v); });
        if (axesKind) {
            // Range of each axis and distance between marks. Changes show up on a pending shape.
            const AxesOptions defaultsAxes;
            auto axisSlider = [&](const QString& label, int min, int max, int AxesOptions::*field, const char* key) {
                addSlider(label, min, max, m_canvas->axesOptions().*field, defaultsAxes.*field, QString(),
                          [this, remember, field, key](int v) {
                              AxesOptions o = m_canvas->axesOptions();
                              o.*field = v;
                              m_canvas->setAxesOptions(o);
                              remember(key, v);
                          });
            };
            axisSlider(T("X from"), -100, 0, &AxesOptions::xMin, "shapes/axesXMin");
            axisSlider(T("X to"), 1, 100, &AxesOptions::xMax, "shapes/axesXMax");
            axisSlider(T("X step"), 1, 50, &AxesOptions::stepX, "shapes/axesStepX");
            axisSlider(T("Y from"), -100, 0, &AxesOptions::yMin, "shapes/axesYMin");
            axisSlider(T("Y to"), 1, 100, &AxesOptions::yMax, "shapes/axesYMax");
            axisSlider(T("Y step"), 1, 50, &AxesOptions::stepY, "shapes/axesStepY");
            resets.push_back([filled] { filled->setChecked(false); });
        } else {
            resets.push_back([select, filled] { select(0); filled->setChecked(false); });
        }
        break;
    }
    default:
        break;
    }

    // "Reset to defaults": returns every option of this panel to its original value (and saves it).
    auto* reset = new QToolButton(popup);
    reset->setText(T("Reset to defaults"));
    reset->setMinimumHeight(48);
    reset->setStyleSheet(QStringLiteral("padding: 0 20px; font-size: 15px;"));
    reset->setFocusPolicy(Qt::NoFocus);
    grid->addWidget(reset, row++, 0, 1, 3, Qt::AlignRight);
    connect(reset, &QToolButton::clicked, popup, [resets] {
        for (const auto& fn : resets)
            fn();
    });

    popup->adjustSize();
    // Below the toolbar (not the button), with a margin so it does not stick to it.
    const int gap = 14;
    QPoint pos(anchor->mapTo(m_canvas, QPoint(0, 0)).x(), m_toolsPanel->geometry().bottom() + gap);
    pos.setX(std::clamp(pos.x(), kMargin, std::max(kMargin, m_canvas->width() - popup->width() - kMargin)));
    popup->move(pos);
    popup->show();
    popup->raise();
    m_toolPopup = popup;
    m_popupTool = tool;
}

void MainWindow::closeToolPopup() {
    if (m_toolPopup) {
        m_toolPopup->hide();
        m_toolPopup->deleteLater();
        m_toolPopup = nullptr;
    }
}

// ---------------------------------------------------------------- colors and layers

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
    closeColorPicker();   // its quick colors depend on the theme
    // If the drawing colors are still the factory ones, they switch to the new theme's
    // factory colors (so ink does not stay black on dark paper). If the user
    // picked others, they are left alone.
    if (m_colors[0] == m_theme.defaultInk)
        m_colors[0] = t.defaultInk;
    if (m_colors[1] == m_theme.defaultSecondary)
        m_colors[1] = t.defaultSecondary;
    m_theme = t;

    QApplication::setPalette(paletteFor(t));
    setStyleSheet(styleSheetFor(t));
    m_canvas->setTheme(t);
    for (auto& [button, name] : m_icons)
        if (button)   // the options panel buttons may have been destroyed
            button->setIcon(themedIcon(name, t.ink));
    m_layerDelegate->setTheme(t, themedIcon(QStringLiteral("eye"), t.ink),
                              themedIcon(QStringLiteral("eye-off"), t.muted),
                              themedIcon(QStringLiteral("lock"), t.ink), themedIcon(QStringLiteral("unlock"), t.disabled));
    m_layerList->viewport()->update();
    m_zoomLabel->setStyleSheet(QStringLiteral("color: %1; padding-left: 6px; font-size: 15px;")
                                   .arg(mixColors(t.ink, t.paper, 0.3).name()));
    m_canvas->setColor(m_colors[m_active]);
    refreshSwatches();
}

void MainWindow::setActiveColor(int slot) {
    m_active = slot;
    m_canvas->setColor(m_colors[m_active]);
    if (m_colorPicker)
        m_colorPicker->setColor(m_colors[m_active]);   // the picker follows the color that ended up active
    refreshSwatches();
}

// Opens or closes the color picker. It changes the active color (primary or
// secondary) while it is moved. It is a panel inside the window, not a dialog.
void MainWindow::chooseColor() {
    showColorPicker();
}

void MainWindow::showColorPicker() {
    if (m_colorPicker) {
        closeColorPicker();   // tapping the active color again closes it
        return;
    }
    closeToolPopup();

    auto* picker = new ColorPicker(m_canvas);
    picker->setPresets({m_theme.defaultInk, QColor("#e03131"), QColor("#1971c2"),
                        QColor("#2f9e44"), QColor("#f08c00"), QColor("#7048e8")});
    picker->setColor(m_colors[m_active]);
    connect(picker, &ColorPicker::colorChanged, this, [this](const QColor& c) {
        m_colors[m_active] = c;
        m_canvas->setColor(c);
        refreshSwatches();
    });
    picker->adjustSize();
    // Appears centered on the pointer (without leaving the canvas).
    const QPoint mouse = m_canvas->mapFromGlobal(QCursor::pos());
    picker->move(std::clamp(mouse.x() - picker->width() / 2, kMargin, std::max(kMargin, m_canvas->width() - picker->width() - kMargin)),
                 std::clamp(mouse.y() - picker->height() / 2, kMargin, std::max(kMargin, m_canvas->height() - picker->height() - kMargin)));
    picker->show();
    picker->raise();
    m_colorPicker = picker;
}

void MainWindow::closeColorPicker() {
    if (m_colorPicker) {
        m_colorPicker->hide();
        m_colorPicker->deleteLater();
        m_colorPicker = nullptr;
    }
}

void MainWindow::refreshSwatches() {
    for (int i = 0; i < 2; ++i)
        m_swatches[i]->setSwatch(m_colors[i], i == m_active, m_theme.panel, m_theme.ink);
}

int MainWindow::layerIndexForRow(int row) const {
    // The list shows the top layer first.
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
        item->setData(Qt::UserRole + 1, layer.locked);
        item->setData(Qt::UserRole + 2, qRound(layer.opacity * 100));
    }
    m_layerList->setCurrentRow(layerIndexForRow(m_doc.current));
    m_refreshingLayers = false;
    syncOpacitySlider();
    updateLayerThumbnails();
}

// Puts the slider at the current layer's opacity without changing the layer.
void MainWindow::syncOpacitySlider() {
    const bool was = std::exchange(m_refreshingLayers, true);
    m_opacitySlider->setValue(qRound(m_doc.currentLayer().opacity * 100));
    m_opacityValue->setText(QStringLiteral("%1%").arg(m_opacitySlider->value()));
    m_refreshingLayers = was;
}

// Thumbnail of each layer (all with the same framing: what is drawn in the document).
void MainWindow::updateLayerThumbnails() {
    m_thumbRevision = m_doc.revision();
    QRect bounds;   // by tiles: cheap, and enough for a thumbnail
    for (const auto& layer : m_doc.layers)
        for (const auto& entry : layer->tiles)
            bounds |= tileRect(entry.first);
    constexpr int kSize = 40;
    m_refreshingLayers = true;   // changing an item's data fires itemChanged
    for (int row = 0; row < m_layerList->count(); ++row) {
        const Layer& layer = *m_doc.layers[layerIndexForRow(row)];
        QPixmap pm(kSize * 2, kSize * 2);
        pm.fill(m_theme.paper);
        if (!bounds.isNull()) {
            QPainter p(&pm);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            const double scale = std::min(double(kSize * 2) / bounds.width(), double(kSize * 2) / bounds.height());
            p.translate((kSize * 2 - bounds.width() * scale) / 2, (kSize * 2 - bounds.height() * scale) / 2);
            p.scale(scale, scale);
            for (const auto& [key, tile] : layer.tiles)
                p.drawImage(tileRect(key).topLeft() - bounds.topLeft(), tile);
        }
        pm.setDevicePixelRatio(2.0);
        m_layerList->item(row)->setData(Qt::DecorationRole, pm);
    }
    m_refreshingLayers = false;
    m_layerList->viewport()->update();
}

// Copies the selected pixels of the current layer to the clipboard (Ctrl+V pastes them floating).
void MainWindow::copySelection() {
    const QImage img = m_canvas->copySelection();
    if (!img.isNull())
        QApplication::clipboard()->setImage(img);
}

void MainWindow::cutSelection() {
    copySelection();
    m_canvas->deleteSelection();
}

void MainWindow::paste() {
    const QImage img = QApplication::clipboard()->image();
    if (img.isNull())
        return;
    m_canvas->pasteImage(img);   // it stays floating; the layer is created on confirm
}

void MainWindow::exportPdf() {
    m_canvas->commitFloating();
    const bool selection = m_canvas->hasSelection();   // with a selection, only that part is exported
    if (!selection && m_doc.bounds().isNull()) {
        QMessageBox::information(this, T("Export"), T("The canvas is empty."));
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, selection ? T("Export selection as PDF") : T("Export PDF"),
                                                T("untitled") + QStringLiteral(".pdf"), QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    if (!m_canvas->exportPdf(path))
        QMessageBox::warning(this, T("Export"), T("Could not save") + QStringLiteral(": ") + path);
    else if (selection)
        showToast(T("Exported only the selection."));
}

void MainWindow::exportPng() {
    m_canvas->commitFloating();
    const bool selection = m_canvas->hasSelection();   // with a selection, only that part is exported
    if (!selection && m_doc.bounds().isNull()) {
        QMessageBox::information(this, T("Export"), T("The canvas is empty."));
        return;
    }
    QString path = QFileDialog::getSaveFileName(this, selection ? T("Export selection as PNG") : T("Export PNG"),
                                                T("untitled") + QStringLiteral(".png"), QStringLiteral("PNG (*.png)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
        path += QStringLiteral(".png");
    if (!m_canvas->exportPng(path))
        QMessageBox::warning(this, T("Export"), T("Could not save") + QStringLiteral(": ") + path);
    else if (selection)
        showToast(T("Exported only the selection."));
}

// ---------------------------------------------------------------- files

namespace {
QString fileFilter() { return T("Tintarella notebook (*.tnt)"); }
}

void MainWindow::updateTitle() {
    const QString name = m_path.isEmpty() ? T("Untitled") : QFileInfo(m_path).completeBaseName();
    const bool dirty = m_doc.revision() != m_savedRevision;
    setWindowTitle(QStringLiteral("%1%2 — Tintarella").arg(dirty ? QStringLiteral("• ") : QString(), name));
}

bool MainWindow::maybeSave() {
    m_canvas->commitFloating();   // an unconfirmed image counts as a change
    if (m_doc.revision() == m_savedRevision)
        return true;
    const auto answer = QMessageBox::question(
        this, T("Unsaved changes"),
        T("There are unsaved changes. Do you want to save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save)
        return saveDocument();
    return answer == QMessageBox::Discard;
}

// ---------------------------------------------------------------- updates

void MainWindow::checkForUpdates(bool manual) {
    m_manualUpdateCheck = manual;
    m_updater->check();
}

// Shows what is new and, if the app can replace itself, offers to do it.
void MainWindow::offerUpdate(const Updater::Release& release) {
    const bool direct = m_updater->canReplaceItself() && !release.assetUrl.isEmpty();
    QMessageBox box(this);
    box.setWindowTitle(T("Updates"));
    box.setIcon(QMessageBox::Information);
    box.setText(T("Tintarella %1 is available (you have %2).").arg(release.version, Updater::currentVersion()));
    if (!release.notes.isEmpty())
        box.setDetailedText(release.notes);
    QAbstractButton* go = box.addButton(direct ? T("Update now") : T("Open download page"), QMessageBox::AcceptRole);
    box.addButton(T("Later"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != go)
        return;
    if (direct)
        downloadUpdate(release);
    else
        QDesktopServices::openUrl(release.pageUrl);
}

void MainWindow::downloadUpdate(const Updater::Release& release) {
    auto* progress = new QProgressDialog(T("Downloading the update..."), T("Cancel"), 0, 100, this);
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setMinimumWidth(380);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setAttribute(Qt::WA_DeleteOnClose);
    progress->setValue(0);
    // The connections to the updater live only as long as the dialog.
    auto onProgress = connect(m_updater, &Updater::progress, progress, [progress](qint64 done, qint64 total) {
        if (total > 0)
            progress->setValue(int(100 * done / total));
    });
    connect(progress, &QProgressDialog::canceled, m_updater, &Updater::cancel);
    connect(m_updater, &Updater::failed, progress, [this, progress, release](const QString& why) {
        progress->close();
        QMessageBox box(this);
        box.setWindowTitle(T("Updates"));
        box.setIcon(QMessageBox::Warning);
        box.setText(T("The update could not be installed: %1").arg(why));
        QAbstractButton* page = box.addButton(T("Open download page"), QMessageBox::AcceptRole);
        box.addButton(T("Close"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == page)
            QDesktopServices::openUrl(release.pageUrl);
    });
    connect(m_updater, &Updater::downloaded, progress, [this, progress] {
        progress->close();
        const auto answer = QMessageBox::question(this, T("Updates"),
            T("The update is ready. Restart Tintarella now to finish? Your work will be saved first if you ask."),
            QMessageBox::Yes | QMessageBox::No);
        if (answer == QMessageBox::Yes && close())   // close() asks about unsaved changes
            m_updater->applyAndQuit();
    });
    Q_UNUSED(onProgress);
    m_updater->download(release);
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
    const QString dir = m_path.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                                         : QFileInfo(m_path).absolutePath();
    if (!maybeSave())
        return;
    const QString path = QFileDialog::getOpenFileName(this, T("Open"), dir, fileFilter());
    if (!path.isEmpty())
        openPath(path, false);   // unsaved changes were already handled
}

bool MainWindow::openPath(const QString& path, bool askToSave) {
    if (askToSave && !maybeSave())
        return false;
    QString error;
    if (!m_doc.load(path, &error)) {
        QMessageBox::warning(this, T("Could not open"), error);
        return false;
    }
    m_path = path;
    m_savedRevision = m_doc.revision();
    refreshLayers();
    m_canvas->fitContent();
    updateTitle();
    addRecentFile(path);
    return true;
}

// ---- recent files (the last 10, newest first, stored in QSettings)

void MainWindow::addRecentFile(const QString& path) {
    QSettings s;
    QStringList files = s.value(QStringLiteral("recentFiles")).toStringList();
    const QString full = QFileInfo(path).absoluteFilePath();
    files.removeAll(full);
    files.prepend(full);
    while (files.size() > 10)
        files.removeLast();
    s.setValue(QStringLiteral("recentFiles"), files);
}

void MainWindow::rebuildRecentMenu() {
    m_recentMenu->clear();
    const QStringList files = QSettings().value(QStringLiteral("recentFiles")).toStringList();
    for (const QString& file : files) {
        const QFileInfo info(file);
        // Name first; the folder helps tell apart files with the same name.
        QAction* a = m_recentMenu->addAction(QStringLiteral("%1   —   %2").arg(info.fileName(), info.absolutePath()));
        a->setEnabled(info.exists());   // moved or deleted files stay listed but greyed out
        connect(a, &QAction::triggered, this, [this, file] { openPath(file); });
    }
    if (files.isEmpty()) {
        m_recentMenu->addAction(T("No recent files"))->setEnabled(false);
        return;
    }
    m_recentMenu->addSeparator();
    m_recentMenu->addAction(T("Clear list"), this, [] { QSettings().remove(QStringLiteral("recentFiles")); });
}

bool MainWindow::writeTo(const QString& path) {
    m_canvas->commitFloating();
    QString error;
    if (!m_doc.save(path, &error)) {
        QMessageBox::warning(this, T("Could not save"), error);
        return false;
    }
    m_path = path;
    m_savedRevision = m_doc.revision();
    updateTitle();
    addRecentFile(path);
    return true;
}

bool MainWindow::saveDocument() {
    return m_path.isEmpty() ? saveDocumentAs() : writeTo(m_path);
}

bool MainWindow::saveDocumentAs() {
    const QString start = m_path.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/") + T("untitled") + QStringLiteral(".tnt")
        : m_path;
    QString path = QFileDialog::getSaveFileName(this, T("Save as"), start, fileFilter());
    if (path.isEmpty())
        return false;
    if (!path.endsWith(QStringLiteral(".tnt"), Qt::CaseInsensitive))
        path += QStringLiteral(".tnt");
    return writeTo(path);
}
