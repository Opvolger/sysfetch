# SYSFETCH

System information with a logo, like `neofetch` and `fastfetch`, for DOS. One source for two kinds of computers:

- FreeDOS and other DOS on **x86** (16-bit code; what was tried is under [Tested](#tested))
- [DOS on **RISC-V**](https://github.com/Opvolger/dos-riscv), a port of FreeDOS to small RISC-V boards

```text
 .---------------------.   Board    Milk-V DuoS (QEMU)
 | .-----------------. |   SoC      SG2000
 | | C:\>_           | |   CPU      QEMU, not a real one
 | |                 | |   Cores    1, DOS uses 1
 | | ###   ###   ### | |   ISA      rv64imafdc_ziccamoa_ziccif_zicclsm_ziccrse
 | | #  # #   # #    | |            _zicntr_zicsr_zifencei_zihpm_zfh_zfhmin
 | | #  # #   #  ##  | |            _sdtrig_ssccptr_xtheadba_xtheadbb ...
 | | #  # #   #    # | |   CPU id   5b7 / 2a / 0
 | | ###   ###  ###  | |   Firmware OpenSBI 1.8
 | |                 | |   DOS      FreeDOS, compatible with DOS 7.10
 | '-----------------' |   Kernel   GIT (build 2046 OEM:0xfd)
 |  RISC-V    o  [=] |     Shell    A:\COMMAND.COM
```

`SYSFETCH` shows it in colour, without `ANSI.SYS`. `SYSFETCH > FILE.TXT` writes plain text. There are no options.

Pictures of it on real boards are under [On the boards](#on-the-boards).

A line is only there if the program can find out the answer. Where it comes from:

| Line | x86 | RISC-V |
| --- | --- | --- |
| Board | SMBIOS table, if it is in the first MB | device tree |
| CPU, ISA, cores | `CPUID`; before that only the kind of CPU | device tree, else `mvendorid` and `marchid` |
| Clock | the TSC, measured during 0.2 s | the cycle counter, measured by the kernel |
| Uptime | the TSC; not on a CPU without it | clock of the CPU |
| Memory | `INT 15h` E820h, E801h or 88h, `INT 12h` | device tree |
| DOS, disk (C:, or else the current drive) | `INT 21h` | `INT 21h` |
| Screen | `INT 10h`, VESA | the same |
| Network | `IPADDR` in the file of mTCP (`MTCPCFG`) | address that `DHCP` found |

On many x86 CPUs the TSC runs at a fixed speed, so there the clock is not the turbo speed. An emulator can give any value.

## Build it

On Linux. The result is `build/x86/SYSFETCH.EXE` and `build/riscv/SYSFETCH.EXE`.

```bash
make x86 WATCOM=/opt/watcom          # Open Watcom 2: https://github.com/open-watcom/open-watcom-v2/releases
make riscv DOS_RISCV=../dos-riscv    # needs the compiler of that project, see its README
```

For x86, unpacking `ow-snapshot.tar.xz` of Open Watcom in an empty directory is enough. When this directory is next to
`dos-riscv`, that project builds `SYSFETCH.EXE` too, and puts it on its disk image.

## The source

| File | |
| --- | --- |
| `sysfetch.c` | the logo and the text, the same for both |
| `sysf_x86.h` | x86: 16-bit real mode |
| `sysf_rv.h` | RISC-V: `INT 15h` AH=F0h of its kernel tells about the board and the CPU |

## Tested

- x86: FreeDOS 1.4 in QEMU, as a 486, Pentium, Nehalem and the standard CPU of QEMU, with and without a FAT32 disk. Not on
  a real PC, not on a CPU before the 486 and not on another DOS.
- RISC-V: on these four boards (2026-12-31), and in QEMU.

| Board | SoC | CPU | Cores | Clock, measured |
| --- | --- | --- | --- | --- |
| Milk-V Jupiter | SpacemiT K1 | SpacemiT X60 | 8 | 1600 MHz |
| StarFive VisionFive 2 Lite | StarFive JH7110S | SiFive U74-MC | 4 | 1000 MHz |
| Milk-V Duo S | SG2000 | T-Head | 1 | 850 MHz |
| Milk-V Duo, 64 MB | CV1800B | T-Head | 1 | 850 MHz |

DOS uses one core. On the two Duo boards the CPU does not tell its model, only its maker.

### On the boards

The Jupiter and the VisionFive: taken from the HDMI output. The Duo S and the Duo: photos of the monitor, on a USB DisplayLink adapter.

![SYSFETCH on the Milk-V Jupiter](images/milkv-jupiter.png)

![SYSFETCH on the StarFive VisionFive 2 Lite](images/visionfive-2-lite.png)

![SYSFETCH on the Milk-V Duo S, photo of the monitor](images/milkv-duo-s.jpg)

![SYSFETCH on the Milk-V Duo, photo of the monitor](images/milkv-duo.jpg)

License: GPL-2.0-or-later (`LICENSE`). The logo was drawn for this program.
