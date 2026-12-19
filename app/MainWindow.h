#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QElapsedTimer>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QTabWidget>

class CameraTab;
class MotionTab;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    void setEmergency(bool on);
    void onAcknowledged(const QString &worker, const QString &line);

    QTabWidget *tabs;
    CameraTab *cameraTab = nullptr;
    MotionTab *motionTab = nullptr;

    // Extra feature: emergency mode
    QPushButton *emergencyButton;
    QLabel *emergencyStatus;
    QElapsedTimer emergencyTimer;   // started when killpg is sent
    int expectedAcks = 0;
    int receivedAcks = 0;
    QString ackText;
};

#endif // MAINWINDOW_H
