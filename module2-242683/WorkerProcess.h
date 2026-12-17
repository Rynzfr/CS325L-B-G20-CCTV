#ifndef WORKERPROCESS_H
#define WORKERPROCESS_H

#include <QObject>
#include <QSocketNotifier>
#include <sys/types.h>

// Module controller: starts one worker program with fork + exec,
// talks to it through two unnamed pipes, and reaps it with waitpid.
class WorkerProcess : public QObject
{
    Q_OBJECT

public:
    explicit WorkerProcess(QObject *parent = nullptr);
    ~WorkerProcess();

    bool start(const QString &program);
    QString stop();
    bool sendCommand(const QString &line, int sig);
    bool sendSignal(int sig);
    bool isRunning() const { return pid > 0; }
    pid_t workerPid() const { return pid; }

signals:
    void lineReceived(const QString &line);   // one text line from the worker
    void workerExited(const QString &reason); // worker ended by itself

private slots:
    void readResults();

private:
    QString finish(int status);

    pid_t pid = -1;
    int resultFd = -1;   // we read the worker's results here
    int commandFd = -1;  // we write commands to the worker here
    QSocketNotifier *notifier = nullptr;
    QByteArray pending;  // part of a line not yet ended by '\n'
};

#endif // WORKERPROCESS_H
