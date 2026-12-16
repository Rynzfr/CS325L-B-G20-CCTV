#include "MainWindow.h"
#include <QLabel>

// A grey message shown in a tab whose module is not built yet.
static QWidget *placeholder(const QString &text)
{
    QLabel *label = new QLabel(text);
    label->setAlignment(Qt::AlignCenter);
    return label;
}
MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle("B20 CCTV Surveillance System");
    resize(1000, 650);

    tabs = new QTabWidget(this);
    tabs->addTab(placeholder("Camera Feeds module (Member 1) is not built yet."), "Camera");
    tabs->addTab(placeholder("Motion Detector module (Member 2) is not built yet."), "Motion");
    tabs->addTab(placeholder("Archive panel (Member 1) is not built yet."), "Archive");
    setCentralWidget(tabs);
}
