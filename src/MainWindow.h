#pragma once

#include "Canvas.h"
#include "Document.h"
#include "Theme.h"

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
class LayerDelegate;
class ColorPicker;

// Botón de color. El color activo (el que se usa para dibujar y el que
// reemplaza el cuentagotas) se ve grande y el otro chico; sin marco ni fondo.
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

// Botón de herramienta. Si la herramienta tiene opciones (pincel, goma, cubeta, formas) dibuja un
// triangulito arriba a la izquierda: avisa que volver a tocarlo despliega el panel.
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
    void syncLockButton();
    int layerIndexForRow(int row) const;
    void paste();
    void copySelection();
    void cutSelection();
    void newDocument();
    void openDocument();
    bool saveDocument();
    bool saveDocumentAs();
    bool writeTo(const QString& path);
    bool maybeSave();          // pregunta qué hacer con los cambios sin guardar; false = cancelar
    void updateTitle();
    void exportPng();
    void exportPdf();

    QPointer<ColorPicker> m_colorPicker;   // selector de color (abierto o no)
    QPointer<QFrame> m_toolPopup;   // opciones de pincel/goma (se borra sola si se destruye)
    Tool m_popupTool = Tool::Brush;
    Document m_doc;
    QString m_path;                          // archivo actual (vacío = todavía sin guardar)
    unsigned long long m_savedRevision = 0;  // revisión del documento al guardar
    Canvas* m_canvas = nullptr;

    QFrame* m_colorsPanel = nullptr;
    QFrame* m_toolsPanel = nullptr;
    QFrame* m_mirrorPanel = nullptr;   // botones del modo espejo
    QFrame* m_layersButtonPanel = nullptr;
    QFrame* m_layersPanel = nullptr;
    QFrame* m_floatPanel = nullptr;   // ✓ / ✕ mientras hay una imagen flotante
    QWidget* m_zoomPanel = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QLabel* m_toast = nullptr;        // aviso corto sobre el lienzo
    QTimer* m_toastTimer = nullptr;

    SwatchButton* m_swatches[2] = {nullptr, nullptr};
    QColor m_colors[2] = {QColor(30, 30, 30), Qt::white};   // principal, secundario
    int m_active = 0;                                        // cuál de los dos está en uso

    Theme m_theme = lightTheme();
    ThemeMode m_mode = ThemeMode::System;
    bool m_systemDark = false;
    std::vector<std::pair<QPointer<QToolButton>, QString>> m_icons;   // para recolorearlos al cambiar de tema
    LayerDelegate* m_layerDelegate = nullptr;

    std::map<Tool, QToolButton*> m_toolButtons;
    QListWidget* m_layerList = nullptr;
    QToolButton* m_lockButton = nullptr;
    bool m_refreshingLayers = false;
    unsigned long long m_thumbRevision = ~0ull;   // revisión con la que se dibujaron las miniaturas
};
