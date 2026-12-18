# Testing

Everything runs the XBE in xemu, through xemu's GDB stub. `tools/xemu_boot.py`
takes your xemu settings (`xemu.toml`: BIOS, MCPX ROM, EEPROM, hard disk),
copies those files into a temp work folder (so yours are never written),
builds a disc with the XBE as `default.xbe`, and starts xemu minimized and
muted, with the debugger on a free port of its own. The hard disk copy needs
about as much free disk space as the image (it checks first).

## Boot checks

```
python -I tools/xemu_boot.py [--ini evox.ini] [--boot 35]
```

Stops the CPU after `--boot` seconds, reads EvoX's globals by their symbols,
and checks that the frame loop runs. A bug check prints the dashboard's
addresses on the stack.

| Option | What it does |
|---|---|
| `--ini FILE` | an `evox.ini` for the disc |
| `--copy FOLDER` | puts a folder on the disc (a skin, say) |
| `--capture PNG` | saves the frame on screen |
| `--show` | a visible window with the keyboard as the controller, for looking around yourself |
| `--ingame [--tsr 2]` | the in-game module (see docs/INGAME.md) |
| `--ingame --igr --title FOLDER` | the in-game reset: EvoX launches FOLDER's `default.xbe` with the module (through its FTP server), the default combo (Start, Back and both triggers) is written into the gamepad report the module's hook gets, and the test checks that the reset thread starts and the dashboard comes back. The module only hooks XDK-built titles (it looks for XDK's gamepad code in an `XPP` section): use the unpacked original, `build/evoxdash.unpacked.xbe`, given another title id |
| `--no-link` | no network cable: xemu's PHY always has a link, so the dashboard's `XNetGetEthernetLinkStatus` is made to return 0 (from reset, through the debugger). Use an ini with `AutoLaunchGames = No`, or EvoX launches the disc (itself) and the relaunch doesn't have the patch |
| `--break ADDR,...` | starts halted and reports each time one of the addresses is reached during the boot (for comparing which way the original and the rebuild go) |
| `--run CMD` | after the boot, runs CMD with EvoX's FTP, telnet and debug server ports forwarded (`EVOX_FTP_PORT`, `EVOX_TELNET_PORT`, `EVOX_DEBUG_PORT`) |
| `--ui SCRIPT --ui-out DIR` | plays gamepad presses and takes screenshots (see below); with `--run` too, CMD runs afterwards |
| `--xmu IMAGE` | a memory unit in controller 1's slot A: a copy of IMAGE, or `blank` for an empty one formatted as xemu's "New Image" does |

`--break`, `--ui` and `--capture` also work on the original XBE
(`--xbe original/evoxdash.xbe`): `--ui` knows the original's addresses.

## Original against rebuild

```
python -I tools/net_difftest.py
python -I tools/script_difftest.py
python -I tools/ui_difftest.py [tools/ui/menus.txt]
```

`net_difftest.py` boots each XBE and runs the same session
(`tools/net_session.py`) against its FTP server (login, listings, upload,
download, rename, delete, EvoX's own commands), telnet server and debug
server (xbdm-style commands, file transfer), then diffs the answers with
times and dates masked. The differences left are the source's marked fixes
(an uninitialized user name printed by `PASS` without `USER`, free space
shown for missing drives, `FLASHBIOS` with no file). Controller 1 has a blank
memory unit, which the session writes a file to (`--no-xmu` for none).

`script_difftest.py` runs an `[Action_xx]` script on each through the menu
(copies from `D:`, `CDROM0:` and Q:-relative paths, a folder copy, renames,
a log) and reads what it left on E: back over FTP: the same, log included.

`ui_difftest.py` plays a gamepad script on each and puts the screenshots side
by side in `build/uidiff/side/` (original left, rebuilt right, the differing
pixels in red below). Input goes in through the debugger: a breakpoint right
after `ReadGamepads` reads the controller, where the script's buttons are
written into `g_inputStates[0]`. Script lines:

```
press BUTTON [FRAMES]   hold it (default 3 frames), then let go as long
wait SECONDS
shot NAME
peek ADDRESS LENGTH     print guest memory (hex)
```

The 3D logo turns with time, so it always differs a little; text, panels and
layout should not. `tools/ui/sample_menu.txt` walks EvoX's sample `[Menu]`
(Trainers, System Utils, Flash BIOS, Skins, the launch lists); give it an
`evox.ini` with that menu and `AutoLaunchGames = No` (`--ini`).

More script lines for chasing a problem:

```
catch                   stop at the CPU's fault handlers (divide, invalid opcode,
                        GPF, page fault); a fault then prints where it happened
                        and the dashboard's functions on the stack
where                   the CPU's position and the dashboard's code on the stack
monitor COMMAND         a QEMU monitor command (e.g. info registers)
cable                   with --no-link: plug the cable in (puts the link function back)
```

`tools/ui/late_cable.txt` boots with the network skipped and plugs the
cable in afterwards (`ui_difftest.py tools/ui/late_cable.txt --no-link --ini
FILE`, the ini with `[Network] SkipIfNoLink = Yes`).

What it found so far: text positions a pixel or two off (the source had 321
and 120 where the original draws at 320 and 118), the settings values 10
pixels left of the original's column, `GetItem`'s stand-in item for an empty
list without its name (the empty Flash BIOS menu crashed), and RXDK's `fopen`
not opening `CDROM0:` paths (docs/RXDK.md).

## Constants

```
python -I tools/float_audit.py
```

Compares each function's floating-point constants (immediates and `.rdata`
loads) in the original with the numbers in its source. It found the text
positions that were a pixel or two off.

## On the host

`tests/` has host-side tests of the INI parser, the item list and MD5
(`tests/host` is the platform shim they build with). The `UnitTests`
project in `EvoX.sln` (platform `x86`) builds them into one program and runs
it after each build (docs/BUILDING.md).
