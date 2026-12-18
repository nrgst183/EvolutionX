# Where everything is in evoxdash.xbe

The unpacked XBE (`tools/unpack.py`) is EvoX's own code in `.text`
0x00011000-0x00026700 (about 84 KB), then statically linked library code:
the XDK's C runtime and XAPI in the rest of `.text`, and D3D, D3DX, XGRAPH,
XNET and XPP in their own sections. The in-game module's loader is in the
`text` section (0x00596473-0x00596915). The in-game modules themselves
(IGR and trainers; the RemoteX debugger) sit in `.data` at 0x00095D68 and
0x0009D0E8 and are written out as `evox.ell` (see `src/app/InGameModule.cpp`).

Map of EvoX's own code, from the strings each function uses and the call
graph (`build/export/function_strings.txt`, `build/export/callgraph.tsv`):

| Range | What | Status |
|---|---|---|
| 0x00011000-0x000117BF | evox.ini reader/writer (`CIniFile`) | done: `src/common/IniFile.cpp` |
| 0x000117C0-0x0001238F | MD5 (the RSA reference code) | done: `src/common/Md5.cpp` (a fresh implementation) |
| 0x00012390-0x0001272F | SNTP clock sync (`[Clock] SNTP_Server`) | done: `src/net/Sntp.cpp` |
| 0x00012760-0x00014EBF | FTP server, with extra commands (format, sector dumps, HDD key) | done: `src/net/Ftp.cpp` |
| 0x00014EC0-0x000173BF | Telnet server ("RemoteX Telnet Server V1.1"): memory, I/O, PCI, SMBus and sector dumps, HDD lock | done: `src/net/Telnet.cpp` |
| 0x000173C0 | The C++ runtime's `eh vector constructor iterator` | library |
| 0x000173D0-0x0001D130 | The UI: items.txt, trainers list, launching, settings screens, action scripts, skins | done (`src/ui/`) |
| 0x0001D130-0x0001EF60 | The app (`CEvoxApp`): screenshot, item loading, Create, Run | done: `src/app/App.cpp`, `src/app/Run.cpp` |
| 0x0001EF60-0x000206D0 | EEPROM and HDD key, the clock display, DVD detection, EEPROM backup | done (`src/hw/`, `src/ui/Info.cpp`, `src/ui/FlashScreen.cpp`) |
| 0x000206D0-0x000218FF | Action script commands (hddlock..., copy), BIOS flashing | done (`src/ui/Scripts.cpp`, `src/hw/Flash.cpp`) |
| 0x00021900-0x0002305A | Debug server ("RDTOOLS", xbdm-style commands) | done: `src/net/DebugServer.cpp` |
| 0x00023060-0x000237C0 | Drives and partitions (F:, G:), ATA identify/SMART/security | done (`src/hw/Hdd.cpp`) |
| 0x00023820-0x00023AF0 | HDD init (`InitHdd`, SMART) | done (`src/hw/Hdd.cpp`) |
| 0x00023AF0-0x00023D60 | In-game module install (evox.ell) | done: `src/app/InGameModule.cpp` |
| 0x00023D70-0x000240E4 | The DVD remote and the debug keyboard | done: `src/input/Remote.cpp` |
| 0x000240F0-0x00024DDF | Startup and shutdown (`main`) | done: `src/app/Main.cpp` |
| 0x00024E30-0x000251F1 | The menu's item list (`CItemList`) | done: `src/ui/ItemList.cpp` |
| 0x00025200-0x00026280 | The XDK sample framework: font, mesh, packed resources | done: `src/xdk/Font.cpp`, `Mesh.cpp`, `PackedResource.cpp` |
| 0x00026280-0x00026490 | Socket helpers (`CSocket`) | done: `src/net/Socket.h` |
| 0x00026490-0x00026794 | Gamepads (the framework's XBInput) | done: `src/xdk/Gamepad.cpp` (the per-frame read is in Run) |
| 0x00596473-0x00596915 | The in-game module's loader (runs at 0x80000010) | embedded as it is; documented in `src/app/InGameModule.cpp` |

Progress: `python -I tools/coverage.py --missing` lists the functions no
source file mentions by address yet. All of the dashboard's own functions
are accounted for. The in-game modules are separate programs (linked at 0,
with their own relocations) and are tracked in `docs/INGAME.md`.

## Built-in resources

The font (0x00083750), the logo's textures (0x000CF240), the logo mesh
(0x0033D240), and the in-game modules and their loader are most of `.data`.
They aren't committed: `tools/extract_assets.py` copies them from your
unpacked XBE into `build/assets/`, and the RXDK build embeds them as
sections (`src/app/Assets.cpp`).

## The XDK sample framework

EvoX's app is built on the XDK sample framework (`CXBApplication`'s layout:
the present parameters, the D3D device, a font, gamepads), with `Create`
and `Run` written as plain member functions instead of the framework's
virtual `Initialize`/`FrameMove`/`Render`. The framework is Microsoft's
sample code. RXDK's samples folder has copies of it, still marked
"Copyright (c) Microsoft Corporation", so it is not copied into this
repository. The parts EvoX uses are written here from the binary, like
the rest.
