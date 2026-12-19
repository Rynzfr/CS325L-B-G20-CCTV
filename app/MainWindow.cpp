#include "MainWindow.h"
#include "WorkerGroup.h"
#include "common.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <signal.h>

#ifdef HAVE_MODULE1
#include "ArchiveTab.h"
#include "CameraTab.h"
#endif
#ifdef HAVE_MODULE2
#include "MotionTab.h"
#endif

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

    // ---- Extra feature: emergency mode control ----
    emergencyButton = new QPushButton("Emergency mode: OFF");
    emergencyButton->setCheckable(true);
    emergencyStatus = new QLabel("Start the workers, then switch emergency mode on or off.");
    connect(emergencyButton, &QPushButton::toggled, this, &MainWindow::setEmergency);

    QHBoxLayout *emergencyRow = new QHBoxLayout;
    emergencyRow->addWidget(emergencyButton);
    emergencyRow->addWidget(emergencyStatus, 1);

    // ---- Tabs ----
    tabs = new QTabWidget;
#ifdef HAVE_MODULE1
    cameraTab = new CameraTab;
    tabs->addTab(cameraTab, "Camera");
    connect(cameraTab, &CameraTab::acknowledged, this, &MainWindow::onAcknowledged);
#else
    tabs->addTab(placeholder("Camera Feeds module (Member 1) is not built yet."), "Camera");
#endif
#ifdef HAVE_MODULE2
    motionTab = new MotionTab;
    tabs->addTab(motionTab, "Motion");
    connect(motionTab, &MotionTab::acknowledged, this, &MainWindow::onAcknowledged);
#else
    tabs->addTab(placeholder("Motion Detector module (Member 2) is not built yet."), "Motion");
#endif
#ifdef HAVE_MODULE1
    tabs->addTab(new ArchiveTab, "Archive");
#else
    tabs->addTab(placeholder("Archive panel (Member 1) is not built yet."), "Archive");
#endif

    QWidget *central = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(central);
    layout->addLayout(emergencyRow);
    layout->addWidget(tabs);
    setCentralWidget(central);
}

// Send the mode command to every running worker through its command pipe,
// then wake them all with one signal to the worker group.
void MainWindow::setEmergency(bool on)
{
    emergencyButton->setText(on ? "Emergency mode: ON" : "Emergency mode: OFF");

    int sent = 0;
#ifdef HAVE_MODULE1
    sent += cameraTab->setEmergency(on);
#endif
#ifdef HAVE_MODULE2
    sent += motionTab->setEmergency(on);
#endif
    if (sent == 0 || workerGroup == 0) {
        emergencyStatus->setText("No workers are running.");
        return;
    }

    expectedAcks = sent;
    receivedAcks = 0;
    ackText.clear();
    emergencyTimer.start();
    killpg(workerGroup, B20_SIG_EMERGENCY);   // one signal reaches the whole group
    emergencyStatus->setText(QString("Sent %1 to %2 workers, then killpg(%3, SIGURG). Waiting...")
                                 .arg(on ? "MODE EMERGENCY" : "MODE NORMAL")
                                 .arg(sent)
                                 .arg(workerGroup));
}

// A worker answered "ACK ...": show who and how long it took.
void MainWindow::onAcknowledged(const QString &worker, const QString &line)
{
    Q_UNUSED(line);
    receivedAcks++;
    ackText += QString("   %1: %2 ms").arg(worker).arg(emergencyTimer.elapsed());
    emergencyStatus->setText(QString("Acknowledged %1/%2:%3")
                                 .arg(receivedAcks)
                                 .arg(expectedAcks)
                                 .arg(ackText));
}
