#pragma once

#include "Canvas.h"
#include "Document.h"

#include <QMainWindow>
#include <QToolButton>

#include <map>

class QFrame;
class QLabel;
class QListWidget;

// Botón de color. El que está activo (el que se usa para dibujar y el que
// reemplaza el cuentagotas) se ve más grande, con fondo rosa y marco grueso.
class SwatchButton : public QToolButton {
public:
    using QToolButton::QToolButton;
    void setSwatch(const QColor& color, bool active) {
        m_color = color;
        m_active = active;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    QColor m_color = Qt::black;
    bool m_active = false;
};

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildMenus();
    void buildOverlays();
    void layoutOverlays();
    QFrame* makePanel();
    QToolButton* makeButton(const QString& icon, const QString& tip, QWidget* parent);
    void addToolButton(QWidget* panel, const QString& icon, const QString& tip, Tool tool);
    void addDisabledButton(QWidget* panel, const QString& icon, const QString& tip);
    void showToolPopup(Tool tool, QToolButton* anchor);
    void chooseColor();
    void setActiveColor(int slot);
    void refreshSwatches();
    void refreshLayers();
    int layerIndexForRow(int row) const;
    void paste();
    void exportPng();

    Document m_doc;
    Canvas* m_canvas = nullptr;

    QFrame* m_colorsPanel = nullptr;
    QFrame* m_toolsPanel = nullptr;
    QFrame* m_layersButtonPanel = nullptr;
    QFrame* m_layersPanel = nullptr;
    QWidget* m_zoomPanel = nullptr;
    QLabel* m_zoomLabel = nullptr;

    SwatchButton* m_swatches[2] = {nullptr, nullptr};
    QColor m_colors[2] = {QColor(30, 30, 30), Qt::white};   // principal, secundario
    int m_active = 0;                                        // cuál de los dos está en uso

    std::map<Tool, QToolButton*> m_toolButtons;
    QListWidget* m_layerList = nullptr;
    bool m_refreshingLayers = false;
};
