#include "CameraTab.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <QTime>
#include <QVBoxLayout>
#include "common.h"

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
    statLabel = new QLabel("FPS per camera: -     Queue depth: -     Frames sent to motion: -");
    statusLabel = new QLabel("Archive status: no clip saved yet");
    previewGrid = new QGridLayout;

    QHBoxLayout *buttons = new QHBoxLayout;
    buttons->addWidget(new QLabel("Cameras:"));
    buttons->addWidget(cameraCount);
    buttons->addWidget(startButton);
    buttons->addWidget(stopButton);
    buttons->addStretch();

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addLayout(buttons);
    layout->addWidget(statLabel);
    layout->addWidget(statusLabel);
    layout->addLayout(previewGrid);
    layout->addStretch();
    layout->addWidget(new QLabel("Worker messages:"));
    layout->addWidget(logView);

    connect(startButton, &QPushButton::clicked, this, [this]() {
        // The worker program is built next to the dashboard, in build/bin/
        QString program = QCoreApplication::applicationDirPath() + "/b20_capture_worker";
        if (controller->start(program, cameraCount->value())) {
            makePreviews(cameraCount->value());
            log(QString("Started capture worker, PID %1").arg(controller->workerPid()));
        }
        else
            log("Capture worker is already running or could not start");
    });

    connect(stopButton, &QPushButton::clicked, this, [this]() {
        if (controller->isRunning())
            log("Capture worker stopped and reaped: " + controller->stop());
    });

    connect(controller, &CameraController::lineReceived, this, [this](const QString &line) {
        if (line.startsWith("PREVIEW "))
            showPreview(line);
        else if (line.startsWith("STAT "))
            showStat(line);
        else if (line.startsWith("STATUS "))
            showStatus(line);
        else
            log("Worker: " + line);
        if (line.startsWith("ACK"))
            emit acknowledged("capture worker", line);
    });

    connect(controller, &CameraController::workerExited, this, [this](const QString &reason) {
        log("SIGCHLD: capture worker exited and was reaped: " + reason);
    });
}

CameraTab::~CameraTab()
{
    controller->stop(); // never leave a running or zombie worker behind
}

int CameraTab::setEmergency(bool on)
{
    // 0: no signal here; the dashboard sends one killpg to the whole group.
    return controller->sendCommand(on ? "MODE EMERGENCY" : "MODE NORMAL", 0) ? 1 : 0;
}

// One picture per camera, 4 per row.
void CameraTab::makePreviews(int count)
{
    for (QLabel *label : previews)
        delete label;
    previews.clear();
    for (int i = 0; i < count; i++) {
        QLabel *label = new QLabel(QString("Camera %1").arg(i));
        label->setFixedSize(192, 144);
        label->setAlignment(Qt::AlignCenter);
        label->setStyleSheet("background: black; color: white;");
        previewGrid->addWidget(label, i / 4, i % 4);
        previews.append(label);
    }
}

// "PREVIEW <camera> <hex pixels>" -> draw the 64 x 48 frame, 3 times bigger.
void CameraTab::showPreview(const QString &line)
{
    QStringList parts = line.split(' ');
    if (parts.size() != 3)
        return;
    int cam = parts[1].toInt();
    QByteArray pixels = QByteArray::fromHex(parts[2].toLatin1());
    if (cam < 0 || cam >= previews.size() || pixels.size() != B20_FRAME_PIXELS)
        return;
    QImage image((const uchar *)pixels.constData(), B20_FRAME_W, B20_FRAME_H,
                 B20_FRAME_W, QImage::Format_Grayscale8);
    previews[cam]->setPixmap(QPixmap::fromImage(image.scaled(192, 144)));
}

// "STAT <fps> <queue depth> <frames sent>"
void CameraTab::showStat(const QString &line)
{
    QStringList parts = line.split(' ');
    if (parts.size() != 4)
        return;
    statLabel->setText(QString("FPS per camera: %1     Queue depth: %2     Frames sent to motion: %3")
                           .arg(parts[1], parts[2], parts[3]));
}

// "STATUS <event> <saved|failed> <bytes used>" from the archive worker.
void CameraTab::showStatus(const QString &line)
{
    QStringList parts = line.split(' ');
    if (parts.size() != 4)
        return;
    statusLabel->setText(QString("Archive status: clip of event %1 %2, storage used %3 KB")
                             .arg(parts[1], parts[2])
                             .arg(parts[3].toLongLong() / 1024));
    if (parts[2] != "saved")
        log("Archive could not save the clip of event " + parts[1]);
}

void CameraTab::log(const QString &text)
{
    logView->appendPlainText(QTime::currentTime().toString("hh:mm:ss  ") + text);
}
