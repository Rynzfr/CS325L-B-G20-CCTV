#ifndef MOTIONTAB_H
#define MOTIONTAB_H

#include <QDoubleSpinBox>
#include <QLabel>
#include <QSet>
#include <QTableWidget>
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

    // Extra feature: send "MODE EMERGENCY" or "MODE NORMAL" to the running
    // workers of this tab. Returns how many workers got the command.
    int setEmergency(bool on);

signals:
    void acknowledged(const QString &worker, const QString &line);

private:
    void log(const QString &text);
    void sendThreshold();
    void addAlert(const QString &line);
    void updateSummary();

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
    QTableWidget *alertsTable;   // one row per ALERT line, newest first
    QLabel *summaryLabel;        // counts and latency

    int alertCount = 0;
    QSet<int> eventIds;          // distinct events of the current motion run
    qint64 lastLatency = 0;
    qint64 totalLatency = 0;
};

#endif // MOTIONTAB_H
