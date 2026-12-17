#include "WorkerProcess.h"
#include "common.h"
#include "WorkerGroup.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

WorkerProcess::WorkerProcess(QObject *parent)
    : QObject(parent)
{
}

WorkerProcess::~WorkerProcess()
{
    stop();
}

bool WorkerProcess::start(const QString &program)
{
    if (pid > 0)
        return false;

    int resultPipe[2];   // worker -> controller
    int commandPipe[2];  // controller -> worker

    // O_CLOEXEC: other programs we start later do not inherit these pipes.
    if (pipe2(resultPipe, O_CLOEXEC) < 0)
        return false;
    if (pipe2(commandPipe, O_CLOEXEC) < 0) {
        close(resultPipe[0]);
        close(resultPipe[1]);
        return false;
    }

    QByteArray path = program.toLocal8Bit(); // prepared before fork

    // Extra feature: join the dedicated worker group, or create it if there
    // is none yet (kill(-group, 0) checks that the group still exists).
    pid_t group = workerGroup;
    if (group > 0 && kill(-group, 0) != 0)
        group = 0;

    pid = fork();
    if (pid < 0) {
        close(resultPipe[0]);
        close(resultPipe[1]);
        close(commandPipe[0]);
        close(commandPipe[1]);
        pid = -1;
        return false;
    }

    if (pid == 0) {
        // Child: join the worker group, connect the pipes, then exec the worker.
        setpgid(0, group);                            // group 0 = new group, my PID
        dup2(commandPipe[0], STDIN_FILENO);           // commands arrive on stdin
        if (resultPipe[1] == B20_RESULT_FD)
            fcntl(B20_RESULT_FD, F_SETFD, 0);         // keep fd 3 open across exec
        else
            dup2(resultPipe[1], B20_RESULT_FD);       // results leave on fd 3
        execl(path.constData(), path.constData(), (char *)NULL);
        _exit(127);                                   // reached only if exec failed
    }

    // Parent: set the same group too (whichever runs first wins, same result).
    setpgid(pid, group == 0 ? pid : group);
    workerGroup = (group == 0) ? pid : group;

    // Parent: close the pipe ends that belong to the worker.
    close(commandPipe[0]);
    close(resultPipe[1]);
    resultFd = resultPipe[0];
    commandFd = commandPipe[1];

    // Qt calls readResults() whenever the worker has written something.
    notifier = new QSocketNotifier(resultFd, QSocketNotifier::Read, this);
    connect(notifier, &QSocketNotifier::activated, this, &WorkerProcess::readResults);
    return true;
}

void WorkerProcess::readResults()
{
    char buf[512];
    ssize_t n = read(resultFd, buf, sizeof buf);

    if (n > 0) {
        pending.append(buf, n);
        int newline;
        while ((newline = pending.indexOf('\n')) >= 0) {
            emit lineReceived(QString::fromLocal8Bit(pending.left(newline)));
            pending.remove(0, newline + 1);
        }
        return;
    }
    if (n < 0 && errno == EINTR)
        return;

    // read() returned 0 (end of file): the worker has exited. Reap it.
    int status = 0;
    waitpid(pid, &status, 0);
    emit workerExited(finish(status));
}

// Write one command line on the worker's stdin, then send a signal
// so the worker knows a command is waiting.
bool WorkerProcess::sendCommand(const QString &line, int sig)
{
    if (pid <= 0)
        return false;
    QByteArray data = (line + "\n").toLocal8Bit();
    if (write(commandFd, data.constData(), data.size()) != data.size())
        return false;
    if (sig != 0)
        kill(pid, sig);
    return true;
}

// Send only a signal to the worker (no command line).
bool WorkerProcess::sendSignal(int sig)
{
    if (pid <= 0)
        return false;
    return kill(pid, sig) == 0;
}

QString WorkerProcess::stop()
{
    if (pid <= 0)
        return QString();

    kill(pid, SIGINT);                          // ask the worker to shut down
    int status = 0;
    for (int i = 0; i < 20; i++) {              // wait up to 2 seconds
        if (waitpid(pid, &status, WNOHANG) == pid)
            return finish(status);
        usleep(100000);
    }
    kill(pid, SIGKILL);                         // still running: force it
    waitpid(pid, &status, 0);
    return finish(status);
}

// Close our pipe ends and describe how the reaped worker ended.
QString WorkerProcess::finish(int status)
{
    if (notifier) {
        notifier->setEnabled(false);
        notifier->deleteLater();
        notifier = nullptr;
    }
    close(resultFd);
    close(commandFd);
    resultFd = -1;
    commandFd = -1;
    pid = -1;
    pending.clear();

    if (WIFEXITED(status))
        return QString("exited with code %1").arg(WEXITSTATUS(status));
    if (WIFSIGNALED(status))
        return QString("killed by signal %1 (%2)")
            .arg(WTERMSIG(status))
            .arg(strsignal(WTERMSIG(status)));
    return QString("ended");
}
