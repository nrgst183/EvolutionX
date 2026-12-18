# EvoX dashboard decomp

A decompilation of the EvolutionX dashboard for the original Xbox
(`evoxdash.xbe`, build 3935), rewritten as C++ that builds again: for the
Xbox with RXDK (Team Resurgent's open-source Xbox SDK), and for Windows.

All of EvoX's own code is here (every function, with its address in the
original), and both in-game modules (in-game reset and trainers; the
RemoteX debugger). Harmless oddities of the original are kept and marked
`Quirk:`; real bugs are fixed and marked `(Fix: ...)`. Microsoft's libraries
aren't decompiled: RXDK supplies them, and `xbox/RxdkCompat.cpp` covers where
RXDK's behave differently from the XDK 5455 libraries EvoX shipped with.

The rebuild is checked against the original in xemu: its FTP, telnet and
debug servers, its script runner, and its screens behave the same, apart
from the marked fixes.

## Building

You need your own copy of the original `evoxdash.xbe` in `original/` (its
font, images and logo are extracted from it at build time; nothing from it
is in this repository), Visual Studio 2022, and RXDK for the Xbox build.

```
python -I tools/extract_assets.py
MSBuild EvoX.sln -p:Configuration=Release -p:Platform=Xbox
MSBuild EvoX.sln -p:Configuration=Release -p:Platform=x86
```

`Xbox` builds `build/vs-rxdk/Release/evoxdash.xbe`; `x86` builds the Windows
version, `build/vs-win32/Release/EvoX.exe`, and runs the unit tests.

## Docs

- [docs/BUILDING.md](docs/BUILDING.md): the solution, and EvoX for Windows
- [docs/SUBSYSTEMS.md](docs/SUBSYSTEMS.md): where everything is in the original XBE
- [docs/RXDK.md](docs/RXDK.md): RXDK against XDK 5455, and the stand-ins
- [docs/INGAME.md](docs/INGAME.md): the in-game modules
- [docs/TESTING.md](docs/TESTING.md): booting in xemu and comparing with the original

## Layout

| Folder | What |
|---|---|
| `src/` | the dashboard |
| `ingame/` | the in-game modules |
| `xbox/` | RXDK stand-ins; `xbox/win32` is the Windows platform layer |
| `rxdk/`, `win32/` | the Xbox and Windows projects |
| `tests/` | host tests |
| `tools/` | unpacker, IDA scripts, asset extraction, xemu test tools |
| `symbols/` | library symbol lists used to name the XDK's functions |
