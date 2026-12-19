#ifndef CAMERATAB_H
#define CAMERATAB_H

#include <QGridLayout>
#include <QLabel>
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
    void makePreviews(int count);
    void showPreview(const QString &line);
    void showStat(const QString &line);
    void showStatus(const QString &line);

    CameraController *controller;
    QSpinBox *cameraCount;
    QPushButton *startButton;
    QPushButton *stopButton;
    QPlainTextEdit *logView;
    QGridLayout *previewGrid;     // one picture per camera
    QList<QLabel *> previews;
    QLabel *statLabel;            // FPS, queue depth, frames sent
    QLabel *statusLabel;          // last status message from the archive
};

#endif // CAMERATAB_H
