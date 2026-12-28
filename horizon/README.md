# Wine for Horizon (Nintendo Switch 2 homebrew)

This is Valve's Wine with a port to the Switch 2, used by [Steamgrator-Switch](../../../../Steamgrator-Switch) to run
Windows games. Everything goes into one homebrew program, `wine.nro`: Wine's unix side, the wineserver, FEX's console side,
GStreamer and the Vulkan and OpenGL drivers.

- **Base:** `ValveSoftware/wine`, branch `proton_11.0`, commit `957ac7cfa4f5` (Proton 11.0-3). That branch is kept as Valve
  has it; the port is on the branch `horizon`.
- **Changes to Wine:** `git diff 957ac7cfa4f5 horizon -- . ':!horizon'`. Nearly all of them are inside `#ifdef __horizon__`.
- **License:** the same as Wine's, LGPL 2.1 or later ([LICENSE](../LICENSE)), for the files in this folder too. FEX,
  GStreamer and capstone are downloaded and keep their own.

| Path | What it is |
| --- | --- |
| `src/` | The program's entry (`nro_main.c`), files, threads, network, audio, video, controllers and the start of the wineserver |
| `include/` | `horizon.h`, included before every file: turns POSIX names into the functions of `src/` and `hzposix/` |
| `drv/`, `net/`, `crypto/` | The display driver, and the unix sides of dnsapi, nsiproxy, crypt32, bcrypt and secur32 (mbedTLS) |
| `hzposix/` | The part of POSIX that Wine and FEX need, over libounce: mmap, pipes, signals, threads |
| `relocgen/` | Rebuilds the relocations of 32-bit programs that have none |
| `instance/` | The link script and globals that give each Windows program its own copy of the unix side |
| `gst/` | GStreamer for the console |
| `fex/` | The patches for [FEX](https://github.com/FEX-Emu/FEX), which translates x86 code |
| `test/` | Test programs for the PC and the console |

## Building

It needs Git and Python on the PC and the container image of Steamgrator-Switch (`podman build -t steamgrator-switch .`, there).
In PowerShell, in this repository's root:

```powershell
# once: downloads the pinned sources
py -3 horizon/fetch.py
```

The container runs without network. The Windows DLLs need
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw), in an image made with [Containerfile.pe](Containerfile.pe). Then:

```sh
podman run --rm -it --network none -v "$PWD:/work" -w /work steamgrator-switch-pe bash
source $DEVKITPRO/switch2vars.sh
horizon/build.sh hosttools autoconf tools configure horizon
make -C horizon/hzposix lib
make -C horizon/relocgen lib
bash horizon/gst/build.sh
horizon/build.sh fex ntdll server win32u vulkan ws2_32 dnsapi nsiproxy opengl32 crypto drv
horizon/build.sh peconfigure pe
horizon/build.sh audio gst nro
```

The result is `horizon/build/wine-horizon/nro/wine.nro` and the DLLs in `horizon/build/wine-horizon/pe-obj`. Stage `sd` puts
both in an SD card layout. Not in this repository yet: the builds of FEX's DLLs and of DXVK, which that layout takes from
`horizon/build/`.

## How it works

### Zero-fault design

The console never delivers a memory fault to the program: any fault ends it. So nothing here waits for one.

- Inside a view, a page the program reserved, guarded or marked as no-access is still readable and writable underneath.
- Pages are zeroed when they become accessible, not on the first touch.
- Write watches report the whole region as changed.
- FEX checks for null accesses in the code it makes and raises the exception by itself, without touching the memory.

Two more rules of the console: every `svc` zeroes x2 to x17, and a system call that the program is not allowed to make is
fatal. x18, where Windows code keeps the TEB, is preserved by the kernel.

### Address space (virtual.c)

- Windows memory is an arena at `0x200000000`, a low area under 2 GB, and fixed regions made on demand, all below 2^36,
  which FEX needs. Fixed addresses come from kaiHEN.
- `KUSER_SHARED_DATA` is a fixed region at `0x7ffe0000`, shared with the wineserver by plain pointer.
- An `.exe` gets its preferred address. A DLL that can move goes to the arena.
- The GPU driver's big blocks come from the same memory pool, above the Windows limit.
- Native ARM64 code only runs from kaiHEN's JIT memory, which has one address to write and another to run.

### One process, and the wineserver

There is no fork, exec or second process. The wineserver is a thread, connected by in-process pipes, and passes file
descriptors by reference. The current directory is one for both, so files are opened by absolute path. When a launcher starts
its game, `horizon_chain.c` closes the launcher and starts `wine.nro` again with the game.

### Several programs at once (off by default)

With `launch.parallel_programs=1` in the game's settings, `horizon_process.c` keeps the launcher open and runs the new
program next to it, up to three. Each has its own copy of the unix side's globals: `build.sh nro` links those objects three
times into one relocatable object each (`instance/`). The programs share one address space, so nothing protects one from
the other's stray writes. The wineserver is one for all.

### Modules

`horizon_modules.c` puts optional components (Wine Mono) over the prefix for one launch: their files are found before the
prefix's own and what the modules add to the registry is not saved into it.

### Suspend

There are no signals between threads. A suspend request is a flag that the thread answers at its next system call or, in
translated code, at the next block, where FEX sees the doorbell and leaves the simulation. Another thread's context can be
read, but not written.

### FEX

FEX runs with `SMCChecks=wxfull`, `GuestNullChecks=1` and `CooperativeSuspend=1`. What Wine has to give it:

1. **Suspend on return from a system call.** With cooperative suspend, FEX calls `NtContinue` or `NtYieldExecution` at the
   edge of a block, and the pending suspend has to happen there.
2. **Its unix library** (`src/fex_unixlib.c`): entries 9, 10 and 11 (`JitAllocate`, `JitFree`, `JitPublish`) over kaiHEN. The
   others return `STATUS_NOT_SUPPORTED`.
3. **The ARM64EC bitmap:** `fex_horizon_mark_ec_code` (virtual.c) marks the JIT's memory as native code.
4. **No protection against writes to code:** FEX learns about changed code from Wine's own notifications.

### Memory

Wine reports 8,879 MB of RAM, what the console leaves for the game. `HZ_RAM_MB` reports less, for games that size their heaps
by it.

### Screen size

The screen is 1280x720 for the games, or 1920x1080 with `video.resolution=1080` in the app's settings (`HZ_SCREEN=1080` in
`env.txt` wins). Games can still pick a lower mode, which gets scaled up.
