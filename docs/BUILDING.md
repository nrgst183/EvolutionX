# Building

`EvoX.sln` (Visual Studio 2022) has three projects:

| Project | Platform | What it builds |
|---|---|---|
| `EvoX-Xbox` (`rxdk/EvoX-Xbox.vcxproj`) | `Xbox` | `build/vs-rxdk/<config>/evoxdash.xbe`, with RXDK, and the in-game modules (docs/INGAME.md) |
| `EvoX-Windows` (`win32/EvoX-Windows.vcxproj`) | `x86` | `build/vs-win32/<config>/EvoX.exe`, the same source on Windows (below) |
| `UnitTests` (`win32/UnitTests.vcxproj`) | `x86` | the host tests in `tests/`, run after they build |

Pick the platform in the toolbar: `Xbox` builds the XBE, `x86` the Windows
program and the tests. From a command line:

```
MSBuild EvoX.sln -p:Configuration=Release -p:Platform=Xbox
MSBuild EvoX.sln -p:Configuration=Release -p:Platform=x86
```

Both need the font, images and logo from your copy of the original XBE
first (they're never committed):

```
python -I tools/extract_assets.py
```

The Xbox build needs RXDK (`C:\ProgramData\RXDK`, or the `RXDK` environment
variable). The projects take their sources by wildcard; after adding or
moving files, `python -I tools/gen_vs_filters.py` updates the folders
Visual Studio shows.

## EvoX for Windows

The Windows build runs the dashboard's own code (`src/`) on `xbox/win32`,
which does what the Xbox's libraries and kernel do, on Windows: Direct3D 8 on
Direct3D 9, the controllers through XInput, the Xbox's drives as folders,
Winsock for XNet. (It began as another dashboard decomp's Windows layer.) Its
kernel API is declared as RXDK declares it (`xbox/win32/include/xboxkrnl.h`),
so the source builds unchanged apart from the few places that touch the
hardware directly (`#ifdef EVOX_WIN32`: the CPU's cache registers and
interrupts while flashing, the I/O ports, the NIC's registers, the kernel
patch for the in-game module).

Its drives are folders in `XboxHDD` next to `EvoX.exe` (or wherever the
`EVOX_XBOX_ROOT` environment variable says): `C`, `E`, `F`, `G`, `X`, `Y`,
`Z`, and `DVD` for the disc. EvoX itself is taken to be `C:\evoxdash.xbe`,
so its `evox.ini` and skins go in `XboxHDD\C`. A `disc` folder next to
`EvoX.exe` is copied there at start-up (without overwriting anything): put
your `evox.ini` and `Skin` folder from the EvoX release in it. The console's
EEPROM settings are kept in `XboxHDD\eeprom.txt`. A log, with crashes, goes
to `EvoX.log` next to the program.

Controls: an Xbox (XInput) controller, or the keyboard, as the debug
keyboard EvoX reads (arrows, Enter, Backspace, typing in the on-screen
editor) and as the first controller's buttons: F1 A, F2 B, F3 X, F4 Y, F5
white, F6 black, Page Up / Page Down the triggers, Tab back, F9 start.

What a PC doesn't have: launching XBEs (a message says what would have been
launched), the flash chip (it reads as erased: the BIOS shows as unknown, and
flashing is refused as an unknown chip), the SMBus (temperatures, the tray,
the LED), the hard disk's IDE commands, memory units, the in-game module.
The FTP, telnet and debug servers do run, on the PC's ports 21, 23 and 731
(Windows may ask whether to let them through its firewall).

For scripts: with `EVOX_SCREENSHOT` set to a `.bmp` path, the frame
`EVOX_SCREENSHOT_SECONDS` (default 10) seconds after the first is saved
there, and with `EVOX_SCREENSHOT_EXIT` set the program then ends.
`EVOX_LOG_FPS` logs the frame rate every 5 seconds.
