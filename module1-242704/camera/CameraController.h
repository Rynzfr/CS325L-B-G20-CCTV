#ifndef CAMERACONTROLLER_H
#define CAMERACONTROLLER_H

#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <sys/types.h>

// Camera module controller (Member 1): starts the capture worker with
// fork + exec, talks to it through two unnamed pipes, and reaps it with
// waitpid() after the SIGCHLD handler has flagged that a child exited.
class CameraController : public QObject
{
    Q_OBJECT

public:
    explicit CameraController(QObject *parent = nullptr);
    ~CameraController();

    bool start(const QString &program, int cameras);
    QString stop();
    bool sendCommand(const QString &line, int sig);
    bool isRunning() const { return pid > 0; }
    pid_t workerPid() const { return pid; }

signals:
    void lineReceived(const QString &line);   // one text line from the worker
    void workerExited(const QString &reason); // worker ended by itself

private slots:
    void readResults();
    void checkChild();   // runs every 100 ms: reap our worker if it exited

private:
    void closePipes();
    static QString describe(int status);

    pid_t pid = -1;
    int resultFd = -1;   // we read the worker's results here
    int commandFd = -1;  // we write commands to the worker here
    QSocketNotifier *notifier = nullptr;
    QTimer *timer;
    QByteArray pending;  // part of a line not yet ended by '\n'
};

#endif // CAMERACONTROLLER_H
