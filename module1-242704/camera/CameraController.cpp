#include "CameraController.h"
#include "common.h"
#include "WorkerGroup.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// Set by the SIGCHLD handler: "some child process has exited".
// The handler only sets this flag; checkChild() does the real work.
static volatile sig_atomic_t child_exited = 0;

static void on_sigchld(int)
{
    child_exited = 1;
}

CameraController::CameraController(QObject *parent)
    : QObject(parent)
{
    // Install the SIGCHLD handler. SA_NOCLDSTOP: only exits, not stops.
    // SA_RESTART: system calls interrupted by SIGCHLD are restarted.
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigchld;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    sigaction(SIGCHLD, &sa, nullptr);

    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &CameraController::checkChild);
    timer->start(100);
}

CameraController::~CameraController()
{
    stop();
}

bool CameraController::start(const QString &program, int cameras)
{
    if (pid > 0)
        return false;

    int resultPipe[2];   // worker -> controller
    int commandPipe[2];  // controller -> worker

    // O_CLOEXEC: other programs started later do not inherit these pipes.
    if (pipe2(resultPipe, O_CLOEXEC) < 0)
        return false;
    if (pipe2(commandPipe, O_CLOEXEC) < 0) {
        close(resultPipe[0]);
        close(resultPipe[1]);
        return false;
    }

    // Prepare everything exec needs before fork.
    QByteArray path = program.toLocal8Bit();
    QByteArray count = QByteArray::number(cameras);

    // Extra feature: the capture worker is started first, so it normally
    // creates the dedicated worker group (group 0 = new group with its own
    // PID). If a group already exists, it joins it.
    pid_t group = workerGroup;
    if (group > 0 && kill(-group, 0) != 0)
        group = 0;                                    // that group has ended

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
        // Child: join or create the worker group, connect the pipes, then exec.
        setpgid(0, group);
        dup2(commandPipe[0], STDIN_FILENO);           // commands arrive on stdin
        if (resultPipe[1] == B20_RESULT_FD)
            fcntl(B20_RESULT_FD, F_SETFD, 0);         // keep fd 3 open across exec
        else
            dup2(resultPipe[1], B20_RESULT_FD);       // results leave on fd 3
        execl(path.constData(), path.constData(), count.constData(), (char *)NULL);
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
    connect(notifier, &QSocketNotifier::activated, this, &CameraController::readResults);
    return true;
}

// Write one command line on the worker's stdin, then send a signal (0 = none).
bool CameraController::sendCommand(const QString &line, int sig)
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

void CameraController::readResults()
{
    char buf[4096];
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

    // End of file: the worker closed its end. Stop watching the pipe;
    // the worker itself is reaped by checkChild() after SIGCHLD.
    notifier->setEnabled(false);
}

// Every 100 ms: if SIGCHLD said a child exited, check whether it was ours.
void CameraController::checkChild()
{
    if (!child_exited)
        return;
    child_exited = 0;
    if (pid <= 0)
        return;

    int status = 0;
    // WNOHANG: do not wait. Only our own PID: never reap other modules' workers.
    if (waitpid(pid, &status, WNOHANG) == pid) {
        closePipes();
        pid = -1;
        emit workerExited(describe(status));
    }
}

QString CameraController::stop()
{
    if (pid <= 0)
        return QString();

    kill(pid, SIGINT);                          // ask the worker to shut down
    int status = 0;
    for (int i = 0; i < 20; i++) {              // wait up to 2 seconds
        if (waitpid(pid, &status, WNOHANG) == pid)
            break;
        usleep(100000);
        if (i == 19) {
            kill(pid, SIGKILL);                 // still running: force it
            waitpid(pid, &status, 0);
        }
    }
    closePipes();
    pid = -1;
    return describe(status);
}

void CameraController::closePipes()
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
    pending.clear();
}

QString CameraController::describe(int status)
{
    if (WIFEXITED(status))
        return QString("exited with code %1").arg(WEXITSTATUS(status));
    if (WIFSIGNALED(status))
        return QString("killed by signal %1 (%2)")
            .arg(WTERMSIG(status))
            .arg(strsignal(WTERMSIG(status)));
    return QString("ended");
}
