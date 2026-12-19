#include "CameraTab.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QTime>
#include <QVBoxLayout>

CameraTab::CameraTab(QWidget *parent)
    : QWidget(parent)
{
    controller = new CameraController(this);

    cameraCount = new QSpinBox;
    cameraCount->setRange(1, 8);
    cameraCount->setValue(3);
    startButton = new QPushButton("Start capture worker");
    stopButton = new QPushButton("Stop capture worker");
    logView = new QPlainTextEdit;
    logView->setReadOnly(true);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(new QLabel("Cameras:"));
    buttons->addWidget(cameraCount);
    buttons->addWidget(startButton);
    buttons->addWidget(stopButton);
    buttons->addStretch();

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addWidget(logView);

    connect(startButton, &QPushButton::clicked, this, [this]() {
        // The worker program is built next to the dashboard, in build/bin/
        QString program = QCoreApplication::applicationDirPath() + "/b20_capture_worker";
        if (controller->start(program, cameraCount->value()))
            log(QString("Started capture worker, PID %1").arg(controller->workerPid()));
        else
            log("Capture worker is already running or could not start");
    });

    connect(stopButton, &QPushButton::clicked, this, [this]() {
        if (controller->isRunning())
            log("Capture worker stopped and reaped: " + controller->stop());
    });

    connect(controller, &CameraController::lineReceived, this, [this](const QString &line) {
        log("Worker: " + line);
    });

    connect(controller, &CameraController::workerExited, this, [this](const QString &reason) {
        log("SIGCHLD: capture worker exited and was reaped: " + reason);
    });
}

CameraTab::~CameraTab()
{
    controller->stop(); // never leave a running or zombie worker behind
}

void CameraTab::log(const QString &text)
{
    logView->appendPlainText(QTime::currentTime().toString("hh:mm:ss  ") + text);
}
