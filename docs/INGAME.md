# The in-game module (evox.ell)

EvoX runs a module of its own inside every title it launches (see
`src/app/InGameModule.cpp` for how it's installed and loaded). Two builds
are in the XBE, picked by `[Misc] TSR_Type`:

| TSR_Type | In the XBE | Code | Status |
|---|---|---|---|
| 1 | 0x00095D68 (`ell_normal`) | 0x6C80 bytes: EvoX's code 0x1960-0x2220, the rest the XDK's C runtime and XAPI | rebuilt from source: `ingame/` |
| 2 | 0x0009D0E8 (`ell_debug`) | 0x302E0 bytes: its own copy of the normal module plus the RemoteX debugger (0x3E0-0x657E), then XNet, the C runtime and XAPI | rebuilt from source: `ingame/` with `ELL_DEBUG`, linked with RXDK's XNet |

Both are faithful rewrites, not byte matches: the rebuilt debug module is
0x26B00 bytes (RXDK's XNet, and no C runtime or XAPI).

## Format

16-byte header (code size, relocation size, entry point, import table),
then the code linked at 0, then one DWORD per relocation (the offset of a
DWORD to add the load address to). The import table is in the code: a
zero-terminated list of `0x80000000 | ordinal`, replaced by the kernel's
exports. In the file, code and relocations are encrypted (`EllEncrypt`).

## The debug module, function by function

Offsets in the module's code (IDA's addresses in `build/ell/debug.exe`
less 0x20000000). Where the normal module has the same function, its own
offset is in the source next to the debug one's.

| Offset | What | Source |
|---|---|---|
| 0x0000-0x0163 | Import table (89 kernel imports) | built by the linker |
| 0x01B0-0x0363 | Strings; 0x0244/0x024C and 0x0254/0x027C the Q: link's names; 0x02DC the shutdown registration | `Debugger.cpp`, `InGame.cpp` |
| 0x0364, 0x03A0 | The two builds of XPP's gamepad copy that the IGR hook looks for | `InGame.cpp` |
| 0x03D8-0x04EF | The debugger's command names and table (19 commands). IDA took parts of it for code (0x3E0, 0x3F0, 0x40C, 0x4E4) | `g_commands` |
| 0x04F0-0x096B | The debugger's strings | `Debugger.cpp` |
| 0x096C-0x25FF | Library data (C runtime, XAPI, XNet) | - |
| 0x2610 | Entry point (IDA: `DriverEntry`): C runtime start-up, then BeforeXbe, BeforeXbeDebug, LoadTrainer with CR0.WP off, the title, AfterXbe, AfterXbeDebug | `EllEntry` |
| 0x2655-0x26D0 | C runtime start-up: heap parameters, the heap (0x2685), and at 0x26B2 a leftover nothing calls (stores eax, passes its own address to MmGetPhysicalAddress, returns eax) | not rewritten |
| 0x26D0 | C runtime start-up: TLS | not rewritten |
| 0x2745 | The IGR gamepad hook (stick swaps, trainer frame, reset combo); 0x280D `g_resetting` | `GamepadHook` and its C parts |
| 0x2820 | Title's NtAllocateVirtualMemory: reservations into the memory table | `AllocateVirtualMemoryHook` |
| 0x28AE | Title's MmAllocateContiguousMemoryEx | `AllocateContiguousMemoryExHook` |
| 0x292B | Title's MmAllocateContiguousMemory | `AllocateContiguousMemoryHook` |
| 0x2998 | Title's MmFreeContiguousMemory | `FreeContiguousMemoryHook` |
| 0x29FB | Title's NtFreeVirtualMemory | `FreeVirtualMemoryHook` |
| 0x2B08 | Thread create/delete notification: the title's threads | `ThreadNotify` |
| 0x2B9A, 0x2BEF | Suspend, resume them | `FreezeTitle`, `UnfreezeTitle` |
| 0x2C44 | DR0-DR3 and DR7 from the breakpoint table (jump table 0x2DC9) | `ApplyBreakpoints` |
| 0x2DD9, 0x2E50, 0x2E6A, 0x2E84 | Set, clear, enable, disable a breakpoint | `SetBreakpoint` ... |
| 0x2E9E | Link, XNetStartup, WSAStartup, address | `StartNetwork` |
| 0x2F40 | The kernel's debug routine: breakpoint hits | `DebugRoutineHook` |
| 0x30F0 | The debugger's thread | `DebugThread` |
| 0x3124 | Q: link, memory table, breakpoints, debug routine, thread notification, debugger thread | `BeforeXbeDebug` |
| 0x32B6 | | `AfterXbeDebug` |
| 0x32E0 | The normal set-up (jump table 0x341E) | `BeforeXbe` |
| 0x3432 | | `AfterXbe` |
| 0x3444 | Shutdown: the loader's page back | `OnShutdown` |
| 0x3471, 0x34F9, 0x3572 | Video standard and game region | `ApplyAvRegion`, `QueryNonVolatileSettingHook`, `SendTvEncoderOptionHook` |
| 0x35B0, 0x3719, 0x3733, 0x379E | In-game reset | `InstallReset`, `ResetWatchdog`, `ResetThread`, `StartReset` |
| 0x37C0 | NEWSEARCH | `CmdNewSearch` |
| 0x37E3 | Memory search over the slots | `CompareGameStates` |
| 0x3BF4 | VALUE | `CmdValue` |
| 0x3CCD | Dump the title's memory to a slot (q:\memdump.nnn) | `DumpGameState` |
| 0x3FC1 | TEST | `CmdTest` |
| 0x41C3 ... 0x460A | RESET, SRESET, FREEZE, UFREEZE, BPX, BPMB, BPMW, BPMD, BPL, BPD, BPE, BPC | `Cmd...` |
| 0x465E, 0x4694 | The server's thread | `ServerThread`, `StartServer` |
| 0x46C1 | Telnet server on port 23 | `Serve` |
| 0x48BF | Send formatted text | `Print` |
| 0x4909 | Read a byte | `ReadChar` |
| 0x4B12 | A session: line editor, history, break display (jump tables 0x500C) | `Session` |
| 0x511C | Split a command line | `SplitLine` |
| 0x52C2, 0x532D | POKE, DB | `CmdPoke`, `CmdDb` |
| 0x5528 | Run a command line | `RunCommand` |
| 0x55B0-0x55E8 | DR0-DR3, DR6, DR7 | `SetDr0` ... |
| 0x55F5 | A leftover nothing calls: loads test values into every register | not rewritten |
| 0x5640, 0x5645 | Title's PhyGetLinkState (no link) and PhyInitialize (nothing) | `PhyGetLinkStateHook`, `PhyInitializeHook` |
| 0x564A | The title's kernel imports to hook (11; MmAllocateSystemMemory and MmFreeSystemMemory with no hook) | `g_kernelHooks` |
| 0x56AA | Hook them | `HookKernelImports` |
| 0x56DF-0x5750 | The trainer loader's data | locals in `LoadTrainer` |
| 0x5751, 0x5774 | evox.etf trainer | `ReadEtf`, `LoadTrainer` |
| 0x5847, 0x584B | Trainer frame code, trainer buffer (0x800) | `g_trainerFrame`, `g_trainer` |
| 0x604C-0x60CF | Kernel import thunks | - |
| 0x60D0- | Library code: memset 0x60D0, memcpy 0x6130, memcmp 0x6470, C runtime stdio and strings, XAPI (CreateThread 0xC1D7, Sleep 0xC297, IsBadReadPtr 0xC386, the title info writer 0xC2A5), XNet (Winsock 0xD537-0xDEA4) | `Runtime.cpp`, `DebugRuntime.cpp` (what the debugger uses), RXDK's libxnet |
| 0x1AF00- | Variables (the debugger's slots at 0x1BEC0 are 8 x 0x2018 bytes) | named in the source |

Fixes in the rebuilt debugger (each marked `(Fix: ...)` in the source):
breakpoints use breakpoint n's own DR7 bits (the original packed them in
order, so a breakpoint only worked if all before it were on); a session
ends when the client goes (the original spun on the closed socket and never
accepted another); command lines are cut at 255 characters (the original
overran its stack and the history); DB and POKE check the address first;
the kernel's debug routine is only taken over if the place the original
looks (KeTickCount + 0x40) holds a pointer into the kernel. And, not a fix:
RXDK's XNetGetEthernetLinkStatus returns the PHY's state as it is, so the
link wait checks the link bit, as the XDK's did for the original.

## Building

`rxdk/EvoX-Xbox.vcxproj` builds both modules before the dashboard: RXDK's
clang compiles `ingame/*.cpp` (with `-DELL_DEBUG` and the debugger's files
for the debug one), lld links them as a DLL, and the `EvoXPeToEll` task
flattens it (the import address table, before binding, is already the
loader's import table). Outputs go to `build/ell-src/`.
`/p:EvoXInGame=original` embeds the originals instead.

The debug module links RXDK's `libxnet.lib` with `/nodefaultlib` and only
`libkernel.lib` besides. What libxnet needs from outside the kernel (`llvm-nm`
lists its undefined symbols) is 17 functions, written on the kernel in
`ingame/XNetShim.cpp`: CreateEventA, SetEvent, ResetEvent, CloseHandle,
WaitForSingleObject, WaitForMultipleObjectsEx, Sleep, GetLastError,
SetLastError, GetDiskFreeSpaceExA (only used for randomness: says no),
RXDK's RxdkRunDpcFpuSafe (a DPC routine with the FPU state saved), memcmp,
memcpy, memset, strlen, strncasecmp and the compiler's `__alldiv`. libxnet
has no static constructors or TLS, imports only from xboxkrnl.exe by
ordinal, and its relocations are all HIGHLOW, so `EvoXPeToEll` takes it as
it is (its XNET section is flattened with the rest).

RXDK's ImageBld target only looks at the linked .exe, so the project drops
the XBE whenever an embedded file (a module) is newer, or the list of them
changed (`EvoXEmbedsChanged`); otherwise a rebuilt module wasn't picked up.

## Analysing the originals

```
python -I tools/ell_image.py build/assets/ell_normal.bin build/ell/normal.exe 10000000
idat -A -c -S"tools/ida_scripts/ell_load.py" build/ell/normal.exe
python -I tools/ell_libmatch.py build/ell/normal.exe --all
```

`ell_image.py` relocates the module to a base and wraps it in a PE so IDA
loads it flat; `ell_load.py` names the kernel imports and writes the
Hex-Rays output (`normal.exe.c`); `ell_libmatch.py` finds the functions that
are the same as the dashboard's own library code (C runtime, XAPI, XNet).
The same for the debug module: `build/assets/ell_debug.bin`,
`build/ell/debug.exe`, base 20000000.

## Testing

`python -I tools/xemu_boot.py --ingame` boots the dashboard with its disc
given another title id, so it launches itself as a game with the module,
then checks through the debugger that the module was loaded, hooked the
title's kernel imports, and that the title still draws frames. `--tsr 2`
does the same with the debug module (its debugger then waits for a network
link, as xemu has no network in this test).

The debugger itself needs a title that doesn't use the network: EvoX as
the title would start XNet too and take the network adapter from it (and
because the module has already linked Q:, EvoX as the title reads
E:\tdata\evox\evox.ini, not the disc's). So it takes a title of your own
making, e.g. one of RXDK's samples built from a copy of its folder
(Input/Gamepad builds with `-p:VcpkgEnabled=false`):

```
python -I tools/xemu_boot.py --ingame --tsr 2 --telnet --title <the sample's Xbox/Release/XISO folder>
```

xemu gets a NAT network with ports 21 and 23 forwarded, EvoX boots without
launching the disc, the test has it launch the title through its FTP server
(EXECUTE), and logs in to the debugger: the banner, BPL, and DB 10000 20
(the title's XBE header). The rebuilt and the original module give the
same answers; TEST, FR/UF, VALUE (three slots and the search), POKE's usage,
BPX and logging in a second time were also tried with the rebuilt one.

The in-game reset: `--ingame --igr --title FOLDER` (and `--tsr 2`) has EvoX
launch FOLDER's title the same way, then writes the default combo (Start,
Back, both triggers) into the gamepad report the module's `GamepadHook` is
handed, and checks that `ResetThread` starts with `g_resetting` set and that
the dashboard comes back and draws frames. Both modules pass. The hook only
goes into titles with XDK's gamepad code in an `XPP` section, so RXDK-built
titles won't do; the unpacked original (`build/evoxdash.unpacked.xbe`, given
another title id with `xemu_boot.set_title_id`) does.

On the (replacement) kernel it was tested with, KeTickCount + 0x40 doesn't
hold the kernel's debug routine, so the rebuilt module leaves it alone and
breakpoint hits aren't reported there (the original writes its hook over
whatever is there); breakpoint hits haven't been seen working yet.
