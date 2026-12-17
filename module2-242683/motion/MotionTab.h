#ifndef MOTIONTAB_H
#define MOTIONTAB_H

#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QWidget>
#include "WorkerProcess.h"

// Motion tab (Member 2): controls the motion worker and shows its output.
class MotionTab : public QWidget
{
    Q_OBJECT

public:
    explicit MotionTab(QWidget *parent = nullptr);
    ~MotionTab();

private:
    void log(const QString &text);
    void sendThreshold();

    WorkerProcess *controller;
    QPushButton *startButton;
    QPushButton *stopButton;
    QDoubleSpinBox *thresholdBox;
    QPushButton *applyButton;
    QPlainTextEdit *logView;
};

#endif // MOTIONTAB_H
