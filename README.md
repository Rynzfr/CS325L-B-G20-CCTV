# CS325L-B-G20-CCTV: CCTV Surveillance System (B20)

OS Lab (CS-325L), section BSCSev-V-B.
| Member | Name | Reg. No. | Module |
| --- | --- | --- | --- |
| 1 | Syed Sarim Raza | 242704 | Camera Feeds + archive front end (`module1-242704/`) |
| 2 | Reyan Sher | 242683 | Motion Detector + archive back end (`module2-242683/`) |

## Install (Ubuntu 26.04)
```
sudo apt install -y build-essential cmake git gdb qt6-base-dev python3-matplotlib
sudo apt install -y gcc-riscv64-linux-gnu qemu-system-riscv
```
## Build and run the dashboard

```
cmake -S . -B build
cmake --build build -j2
./build/bin/b20_dashboard
```

## Build and boot xv6

```
cd xv6
make qemu
```
Quit QEMU with Ctrl+A, then X.
