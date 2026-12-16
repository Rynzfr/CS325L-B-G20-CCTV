#ifndef MOTIONTAB_H
#define MOTIONTAB_H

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

    WorkerProcess *controller;
    QPushButton *startButton;
    QPushButton *stopButton;
    QPlainTextEdit *logView;
};

#endif // MOTIONTAB_H
