#ifndef CAMERATAB_H
#define CAMERATAB_H

#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QWidget>
#include "CameraController.h"

// Camera tab (Member 1): controls the capture worker and shows its output.
class CameraTab : public QWidget
{
    Q_OBJECT

public:
    explicit CameraTab(QWidget *parent = nullptr);
    ~CameraTab();

private:
    void log(const QString &text);

    CameraController *controller;
    QSpinBox *cameraCount;
    QPushButton *startButton;
    QPushButton *stopButton;
    QPlainTextEdit *logView;
};

#endif // CAMERATAB_H
