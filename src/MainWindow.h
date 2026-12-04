#pragma once

#include "Canvas.h"
#include "Document.h"

#include <QMainWindow>

#include <map>

class QFrame;
class QLabel;
class QListWidget;
class QToolButton;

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
    void chooseColor(bool primary);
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

    QToolButton* m_primarySwatch = nullptr;
    QToolButton* m_secondarySwatch = nullptr;
    QColor m_secondaryColor = Qt::white;

    std::map<Tool, QToolButton*> m_toolButtons;
    QListWidget* m_layerList = nullptr;
    bool m_refreshingLayers = false;
};
