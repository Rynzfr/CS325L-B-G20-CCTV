#include "MotionTab.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QTime>
#include <QVBoxLayout>
#include <csignal>
#include "common.h"

MotionTab::MotionTab(QWidget *parent)
    : QWidget(parent)
{
    controller = new WorkerProcess(this);

    startButton = new QPushButton("Start motion worker");
    stopButton = new QPushButton("Stop motion worker");
    thresholdBox = new QDoubleSpinBox;
    thresholdBox->setRange(0.5, 50.0);
    thresholdBox->setSingleStep(0.5);
    thresholdBox->setValue(2.0);
    thresholdBox->setSuffix(" %");
    applyButton = new QPushButton("Apply threshold");
    logView = new QPlainTextEdit;
    logView->setReadOnly(true);

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(startButton);
    buttons->addWidget(stopButton);
    buttons->addSpacing(30);
    buttons->addWidget(new QLabel("Motion threshold:"));
    buttons->addWidget(thresholdBox);
    buttons->addWidget(applyButton);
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

    connect(applyButton, &QPushButton::clicked, this, &MotionTab::sendThreshold);

    connect(controller, &WorkerProcess::lineReceived, this, [this](const QString &line) {
        log("Worker: " + line);
        if (line.startsWith("READY"))
            sendThreshold();  // the worker starts at 2 %: give it the chosen value
    });

    connect(controller, &WorkerProcess::workerExited, this, [this](const QString &reason) {
        log("Motion worker exited and was reaped: " + reason);
    });
}

MotionTab::~MotionTab()
{
    controller->stop(); // never leave a running or zombie worker behind
}

// Send "THRESHOLD <value>" on the command pipe, then SIGUSR1.
void MotionTab::sendThreshold()
{
    QString line = QString("THRESHOLD %1").arg(thresholdBox->value());
    if (controller->sendCommand(line, B20_SIG_THRESHOLD))
        log("Sent " + line + " and SIGUSR1");
}

void MotionTab::log(const QString &text)
{
    logView->appendPlainText(QTime::currentTime().toString("hh:mm:ss  ") + text);
}
