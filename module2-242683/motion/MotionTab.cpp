#include "MotionTab.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QTime>
#include <QVBoxLayout>

MotionTab::MotionTab(QWidget *parent)
    : QWidget(parent)
{
    controller = new WorkerProcess(this);

    startButton = new QPushButton("Start motion worker");
    stopButton = new QPushButton("Stop motion worker");
    logView = new QPlainTextEdit;
    logView->setReadOnly(true);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(startButton);
    buttons->addWidget(stopButton);
    buttons->addStretch();

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addWidget(logView);

    connect(startButton, &QPushButton::clicked, this, [this]() {
        // The worker program is built next to the dashboard, in build/bin/
        QString program = QCoreApplication::applicationDirPath() + "/b20_motion_worker";
        if (controller->start(program))
            log(QString("Started motion worker, PID %1").arg(controller->workerPid()));
        else
            log("Motion worker is already running or could not start");
    });

    connect(stopButton, &QPushButton::clicked, this, [this]() {
        if (controller->isRunning())
            log("Motion worker stopped and reaped: " + controller->stop());
    });

    connect(controller, &WorkerProcess::lineReceived, this, [this](const QString &line) {
        log("Worker: " + line);
    });

    connect(controller, &WorkerProcess::workerExited, this, [this](const QString &reason) {
        log("Motion worker exited and was reaped: " + reason);
    });
}

MotionTab::~MotionTab()
{
    controller->stop(); // never leave a running or zombie worker behind
}

void MotionTab::log(const QString &text)
{
    logView->appendPlainText(QTime::currentTime().toString("hh:mm:ss  ") + text);
}
