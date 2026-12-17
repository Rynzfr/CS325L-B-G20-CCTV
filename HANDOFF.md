# Handoff: Reyan (Member 2) -> Sarim (Member 1)

Reyan's part is finished and tagged `reyan-done`. Sarim continues from here,
on his own PC, from his own GitHub account.

## 1. What already works

| Part | Where | Status |
| --- | --- | --- |
| Shared contract (FIFO paths, structs, signals) | `app/common.h` | Done, do not change without Reyan |
| Dashboard window, Ctrl+C shutdown, FIFO cleanup | `app/` | Done |
| Emergency ON/OFF button, `killpg(SIGURG)`, acknowledgements | `app/MainWindow.*`, `app/WorkerGroup.h` | Done (Motion tab connected) |
| Motion Detector: worker, threads, queue, SIGUSR1, Motion tab | `module2-242683/motion/` | Done |
| Archive back end: archive worker, clips, `index.txt`, status FIFO, SIGUSR2, retention, disk quota | `module2-242683/archive_backend/` | Done |
| SJF vs Priority experiment + graph | `module2-242683/experiments/`, `graphs/` | Done |
| xv6 `setmotionbudget` (syscall 24) + `budgettest` | `xv6/`, `patches/member2.patch` | Done |
| Fake camera (test tool only, NOT Sarim's module) | `module2-242683/tools/` | Done |

## 2. What Sarim builds (scope for a 2-member group)

Dropped because there is no Member 3: the FIFO vs LRU cache experiment and the
`setarchiveexit` syscall.

| Requirement | Sarim's work |
| --- | --- |
| M1 | `CameraController`: fork + exec `b20_capture_worker`, `waitpid` on its own PID (his own code) |
| M2 | Worker -> controller pipe; write `struct b20_frame` to `/tmp/b20_frames`; read `struct b20_status` from `/tmp/b20_status` |
| M3 | SIGCHLD handler only sets a flag; the dashboard then reaps with `waitpid(own_pid, WNOHANG)` |
| M4 | Capture reader + dispatcher threads, reader stack 1 MiB (`B20_READER_STACK`) |
| M5 | Semaphores (frame slots / items) + mutex on the frame queue |
| M6 | FCFS vs Round Robin frame-job scheduling: camera count vs mean frame waiting time (ms), CSV + graph in `graphs/` |
| M7 | Camera tab (previews, FPS, queue depth) + simple Archive tab (clip list from `index.txt`, storage usage) |
| xv6 | `setframeprio(level)`, syscall **23**, test program `frameprtest`, then `patches/member1.patch` |
| Extra feature | Camera worker **creates** the worker group (it is started first); raises frame sampling on `MODE EMERGENCY`; replies `ACK ...` |

## 3. Rules that keep the two parts working together

- Use the structs and paths in `app/common.h` only. A frame is 64 x 48 grayscale
  (3072 bytes); write each `struct b20_frame` with one `write()`.
- Put all code in `module1-242704/`. Its `CMakeLists.txt` must define a static
  library named **`module1_lib`**; the dashboard then defines `HAVE_MODULE1` and
  links it automatically.
- Worker programs build into `build/bin/` (already set in the root CMake file).
- Never call `waitpid(-1, ...)`: it would reap Reyan's workers. Reap only your own PID.
- Worker group (extra feature): before `exec`, the child calls
  `setpgid(0, workerGroup)` (0 = create a new group); the parent calls the same
  `setpgid` and updates `workerGroup` from `app/WorkerGroup.h`. Reyan's
  `module2-242683/WorkerProcess.cpp` shows the same pattern.
- Emergency hook: Sarim's tab needs `int setEmergency(bool on)` (send the
  `MODE ...` line to his worker, return how many got it) and a signal
  `acknowledged(QString worker, QString line)`. Then add his tab to
  `MainWindow::setEmergency()` next to the Motion tab, inside `#ifdef HAVE_MODULE1`.
- Workers are in their own process group, so terminal Ctrl+C reaches only the
  dashboard; each controller must stop its worker with `kill(pid, SIGINT)` and
  `waitpid` in its destructor.
- xv6: syscall number **23** only (22 is xv6's `sync`, 24 is Reyan's).
- Commits from Sarim's own PC and account only, with messages starting `module1:`.

## 4. Integrated run order (demo)

1. `./build/bin/b20_dashboard`
2. Camera tab: start the capture worker first (it creates the worker group).
3. Motion tab: **Start archive worker**, then **Start motion worker**.
4. Frames flow Camera -> Motion -> Archive; status flows Archive -> Camera.
5. Emergency button: all three workers acknowledge.
6. Ctrl+C in the terminal: everything stops, FIFOs are removed, no zombies.

## 5. Sarim's first chat message

`I am Sarim, Stage C, C0` in the same Claude chat. Install the same packages as
in the README, set his own Git identity, accept the collaborator invite, then:

```
cd ~
git clone https://github.com/Rynzfr/CS325L-B-G20-CCTV.git OS-Lab-Project-B20
cd ~/OS-Lab-Project-B20
cmake -S . -B build
cmake --build build -j2
```
