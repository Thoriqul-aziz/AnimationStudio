#include "app/MainWindow.h"
#include <QApplication>
#include <QDockWidget>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>

MainWindow::MainWindow() {
    setWindowTitle("AI Animation Studio");
    resize(1280, 800);
    auto* canvas = new QLabel("Canvas (Phase 1)");
    canvas->setAlignment(Qt::AlignCenter);
    setCentralWidget(canvas);

    auto* fileMenu = menuBar()->addMenu("&File");
    fileMenu->addAction("E&xit", QKeySequence::Quit, this, &QWidget::close);
    auto* view = menuBar()->addMenu("&View");

    const auto addPanel = [&](const QString& name, Qt::DockWidgetArea area) {
        auto* dock = new QDockWidget(name, this);
        dock->setObjectName(name);  // required by saveState()
        auto* text = new QLabel("Not implemented yet");
        text->setAlignment(Qt::AlignCenter);
        text->setMinimumSize(200, 120);
        dock->setWidget(text);
        addDockWidget(area, dock);
        view->addAction(dock->toggleViewAction());
    };
    addPanel("Layers", Qt::LeftDockWidgetArea);
    addPanel("Properties", Qt::RightDockWidgetArea);
    addPanel("Timeline", Qt::BottomDockWidgetArea);

    menuBar()->addMenu("&Help")->addAction("&About", this, [this] {
        QMessageBox::about(this, "About", "AI Animation Studio " + QApplication::applicationVersion());
    });
    statusBar()->showMessage("Ready");

    const QSettings s;
    restoreGeometry(s.value("window/geometry").toByteArray());
    restoreState(s.value("window/state").toByteArray());
}

void MainWindow::closeEvent(QCloseEvent* event) {
    QSettings s;
    s.setValue("window/geometry", saveGeometry());
    s.setValue("window/state", saveState());
    QMainWindow::closeEvent(event);
}
