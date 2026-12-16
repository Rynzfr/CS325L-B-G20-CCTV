#include <QApplication>
#include <csignal>
#include "MainWindow.h"

int main(int argc, char *argv[])
{
    // Writing to a pipe whose worker has already exited must not kill the dashboard.
    signal(SIGPIPE, SIG_IGN);

    QApplication app(argc, argv);
    MainWindow window;
    window.show();
    return app.exec();
}
