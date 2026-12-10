#pragma once

#include "Canvas.h"
#include "Document.h"
#include "Theme.h"
#include "Updater.h"

#include <QMainWindow>
#include <QPointer>
#include <QToolButton>

#include <map>
#include <utility>
#include <vector>

class QFrame;
class QLabel;
class QTimer;
class QListWidget;
class QSlider;
class LayerDelegate;
class ColorPicker;

// Color button. The active color (the one used to draw and the one the eyedropper replaces)
// is shown big and the other small; no frame or background.
class SwatchButton : public QToolButton {
public:
    using QToolButton::QToolButton;
    void setSwatch(const QColor& color, bool active, const QColor& panel, const QColor& edge) {
        m_color = color;
        m_active = active;
        m_panel = panel;
        m_edge = edge;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QColor m_color = Qt::black;
    QColor m_panel = Qt::white;
    QColor m_edge = Qt::black;
    bool m_active = false;
};

// Tool button. Tools with options (brush, eraser, fill, shapes) get a small triangle at the top left:
// tapping the button again opens the options panel.
class ToolButton : public QToolButton {
public:
    using QToolButton::QToolButton;
    void setHasOptions(bool on) {
        m_hasOptions = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool m_hasOptions = false;
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(bool systemDark);
    bool openPath(const QString& path, bool askToSave = true);   // false if not opened

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildMenus();
    void buildOverlays();
    void layoutOverlays();
    QFrame* makePanel();
    QToolButton* makeButton(const QString& icon, const QString& tip, QWidget* parent);
    void addToolButton(QWidget* panel, const QString& icon, const QString& tip, Tool tool);
    void showToast(const QString& text);
    void checkForUpdates(bool manual);
    void offerUpdate(const Updater::Release& release);
    void downloadUpdate(const Updater::Release& release);
    void showToolPopup(Tool tool, QToolButton* anchor);
    void closeToolPopup();
    void showColorPicker();
    void closeColorPicker();
    Theme resolveTheme() const;
    void setThemeMode(ThemeMode mode);
    void applyTheme(const Theme& theme);
    void chooseColor();
    void setActiveColor(int slot);
    void refreshSwatches();
    void refreshLayers();
    void updateLayerThumbnails();
    int layerIndexForRow(int row) const;
    void paste();
    void copySelection();
    void cutSelection();
    void newDocument();
    void openDocument();
    void rebuildRecentMenu();
    void addRecentFile(const QString& path);
    bool saveDocument();
    bool saveDocumentAs();
    bool writeTo(const QString& path);
    bool maybeSave();          // asks what to do with unsaved changes; false = cancel
    void updateTitle();
    void exportPng();
    void exportPdf();

    QPointer<ColorPicker> m_colorPicker;
    QPointer<QFrame> m_toolPopup;   // brush/eraser/fill/shapes options (cleared automatically if destroyed)
    Tool m_popupTool = Tool::Brush;
    Document m_doc;
    QString m_path;                          // current file (empty = never saved)
    unsigned long long m_savedRevision = 0;  // document revision at the last save
    Canvas* m_canvas = nullptr;

    QFrame* m_colorsPanel = nullptr;
    QFrame* m_toolsPanel = nullptr;
    QFrame* m_mirrorPanel = nullptr;   // mirror mode buttons
    QFrame* m_layersButtonPanel = nullptr;
    QFrame* m_layersPanel = nullptr;
    QFrame* m_floatPanel = nullptr;   // check / cross while an image is floating
    std::vector<QWidget*> m_flipButtons;   // only for floating images
    QFrame* m_textPanel = nullptr;       // box to type the text being edited
    class QPlainTextEdit* m_textEdit = nullptr;
    QSlider* m_textSizeSlider = nullptr;
    class QFontComboBox* m_textFontBox = nullptr;
    QWidget* m_zoomPanel = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QLabel* m_toast = nullptr;        // short notice over the canvas
    QTimer* m_toastTimer = nullptr;
    Updater* m_updater = nullptr;
    QMenu* m_recentMenu = nullptr;
    bool m_manualUpdateCheck = false;   // the user asked (menu) vs. the automatic check at startup

    SwatchButton* m_swatches[2] = {nullptr, nullptr};
    QColor m_colors[2] = {QColor(30, 30, 30), Qt::white};   // primary, secondary
    int m_active = 0;                                        // which of the two is in use

    Theme m_theme = lightTheme();
    ThemeMode m_mode = ThemeMode::System;
    bool m_systemDark = false;
    std::vector<std::pair<QPointer<QToolButton>, QString>> m_icons;   // to recolor them when the theme changes
    LayerDelegate* m_layerDelegate = nullptr;

    std::map<Tool, QToolButton*> m_toolButtons;
    QListWidget* m_layerList = nullptr;
    QSlider* m_opacitySlider = nullptr;   // opacity of the current layer
    QLabel* m_opacityValue = nullptr;
    void syncOpacitySlider();
    bool m_refreshingLayers = false;
    unsigned long long m_thumbRevision = ~0ull;   // revision the thumbnails were drawn at
};
