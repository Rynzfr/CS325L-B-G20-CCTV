# CS325L-B-G20-CCTV: CCTV Surveillance System (B20)

OS Lab (CS-325L), section BSCSev-V-B, group G20, project B20.

Simulated cameras send frames to a motion detector; motion events are saved
as clips by an archive worker; a Qt dashboard controls every worker and shows
the results. All parts are separate Linux processes that talk through pipes
and named pipes (FIFOs).

## Members

The group has two members, so the third module (Recorder & Archive) was split
between them.

| Member | Name | Reg. No. | Folder | Module | xv6 system call |
| --- | --- | --- | --- | --- | --- |
| 1 | Syed Sarim Raza | 242704 | `module1-242704/` | Camera Feeds + simple Archive tab | `setframeprio(level)`, number 23 |
| 2 | Reyan Sher | 242683 | `module2-242683/` | Motion Detector + archive back end | `setmotionbudget(ticks)`, number 24 |

Extra feature (both): **emergency mode** with a dedicated worker process group
and one `killpg(group, SIGURG)` broadcast.

## How the parts connect

```
capture worker --/tmp/b20_frames--> motion worker --/tmp/b20_events--> archive worker
      ^                                                                     |
      +---------------------------/tmp/b20_status---------------------------+

Each worker: stdin = command pipe from its controller, fd 3 = result pipe back.
The message formats are in app/common.h.
```

## Folders

| Folder | Contents |
| --- | --- |
| `app/` | Dashboard window, shared contract `common.h`, worker group `WorkerGroup.h` |
| `module1-242704/` | Capture worker, Camera tab, Archive tab, FCFS vs Round Robin experiment |
| `module2-242683/` | Motion worker, archive worker, Motion tab, SJF vs Priority experiment, fake camera test tool |
| `extra-feature/` | Emergency mode acknowledgement experiment |
| `xv6/` | xv6-riscv (commit fa2ddcb) with both system calls |
| `patches/` | `member1.patch`, `member2.patch`, `combined.patch` |
| `graphs/` | Experiment results (CSV) and graphs (PNG) |
| `report/` | Project report (PDF) |

## Install (Ubuntu 26.04)

```
sudo apt install -y build-essential cmake git gdb qt6-base-dev python3-matplotlib
sudo apt install -y gcc-riscv64-linux-gnu qemu-system-riscv
```

## Build

```
cmake -S . -B build
cmake --build build -j2
```

All programs are in `build/bin/`.

## Run the demo

```
./build/bin/b20_dashboard
```

1. Camera tab: **Start capture worker** first (it creates the worker group).
2. Motion tab: **Start archive worker**, then **Start motion worker**.
3. Camera tab shows previews, FPS and queue depth; Motion tab shows alerts and
   latency; Archive tab lists the saved clips and storage used.
4. **Emergency mode** button: all three workers acknowledge; frame rate doubles,
   motion threshold halves, new clips are kept as emergency clips.
5. Ctrl+C in the terminal (or closing the window): every worker is stopped and
   reaped, and the FIFOs are removed.

## Spec tests

| Test | How |
| --- | --- |
| Three simulated cameras | Camera tab, 3 cameras: previews move, frames sent to motion grows |
| Kill capture worker | `pkill -f b20_capture_worker`: SIGCHLD, worker reaped, no zombie (`ps -eo stat,comm`) |
| Moving vs static frames | `b20_fake_camera moving 1 20` gives alerts, `b20_fake_camera static 1 20` gives none |
| Close input FIFO | When the camera stops, the motion worker reads end of file and exits with code 0 |
| Motion event saves a clip | Archive tab and `/tmp/b20_clips/index.txt` |
| Simulated full disk | `B20_QUOTA_BYTES=100000 ./build/bin/b20_dashboard`: `ERR DISK_FULL`, GUI still responsive |
| Emergency group | Emergency button: "Acknowledged 3/3" |
| Ctrl+C | No workers, no zombies, no `/tmp/b20_*` FIFOs left |

## xv6

```
cd xv6
make qemu
```

At the `$` prompt run `budgettest` (setmotionbudget) and `frameprtest`
(setframeprio). Quit QEMU with Ctrl+A, then X.

The patches are made against xv6-riscv commit `fa2ddcb`. To apply all changes
to a clean copy:

```
git clone https://github.com/mit-pdos/xv6-riscv.git
cd xv6-riscv
git checkout fa2ddcb
git apply -p2 ../patches/combined.patch
```

## Experiments

Run from the repository root; each program writes a CSV and each script a PNG
into `graphs/`.

| Experiment | Commands |
| --- | --- |
| Member 1: FCFS vs Round Robin | `./build/bin/b20_camera_sched` then `python3 module1-242704/experiments/plot_sched.py` |
| Member 2: SJF vs Priority | `./build/bin/b20_motion_sched` then `python3 module2-242683/experiments/plot_sched.py` |
| Extra feature: kill() vs killpg() | `./build/bin/b20_ack_experiment` then `python3 extra-feature/plot_ack.py` |
