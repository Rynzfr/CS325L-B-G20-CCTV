#include <QApplication>
#include <QTimer>
#include <csignal>
#include <unistd.h>
#include "MainWindow.h"
#include "common.h"

// Set by Ctrl+C (SIGINT), by closing the terminal (SIGHUP) or by kill
// (SIGTERM). The handler only sets this flag.
static volatile sig_atomic_t quit_requested = 0;

static void on_sigint(int)
{
    quit_requested = 1;
}

int main(int argc, char *argv[])
{
    // Writing to a pipe whose worker has already exited must not kill the dashboard.
    signal(SIGPIPE, SIG_IGN);

    struct sigaction sa = {};
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);   // the workers are in their own process
    sigaction(SIGTERM, &sa, nullptr);  // group, so the dashboard must stop them

    QApplication app(argc, argv);
    int result;
    {
        MainWindow window;
        window.show();

        // Every 100 ms, check the flag; if it is set, leave the event loop.
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, [&app]() {
            if (quit_requested)
                app.quit();
        });
        timer.start(100);

        result = app.exec();
    } // the window is destroyed here: each tab stops and reaps its worker

    // Remove the named pipes so nothing is left behind in /tmp.
    unlink(B20_FRAMES_FIFO);
    unlink(B20_EVENTS_FIFO);
    unlink(B20_STATUS_FIFO);
    return result;
}
