#ifndef MOTIONTAB_H
#define MOTIONTAB_H

#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>
#include "WorkerProcess.h"

// Motion tab (Member 2): controls the motion worker and the archive
// worker, and shows their output.
class MotionTab : public QWidget
{
    Q_OBJECT

public:
    explicit MotionTab(QWidget *parent = nullptr);
    ~MotionTab();

private:
    void log(const QString &text);
    void sendThreshold();

    WorkerProcess *controller;         // motion worker
    WorkerProcess *archiveController;  // archive worker
    QPushButton *startButton;
    QPushButton *stopButton;
    QPushButton *archiveStartButton;
    QPushButton *archiveStopButton;
    QPushButton *flushButton;
    QDoubleSpinBox *thresholdBox;
    QPushButton *applyButton;
    QPlainTextEdit *logView;
};

#endif // MOTIONTAB_H
