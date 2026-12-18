# RXDK and XDK 5455

EvoX was built with Microsoft's XDK 5455; this source builds with RXDK. Where
an RXDK library function behaves differently in a way the dashboard can see,
`xbox/RxdkCompat.cpp` has a stand-in that does what XDK 5455's did, and
`src/common/Platform.h` (or `src/net/XNet.h`) sends the dashboard's calls to
it with a function-like macro. Each stand-in's comment gives the original
function's address in `evoxdash.xbe`.

| Function | XDK 5455 | RXDK | What the dashboard saw |
|---|---|---|---|
| Winsock and XNet (`socket`, `bind`, ..., `XNetGetTitleXnAddr`, `XNetDnsLookup`, `WSACleanup`, `XNetCleanup`, ...) | check that XNet is started and fail with `WSANOTINITIALISED` | go through a NULL pointer | with `[Network] SkipIfNoLink` and no cable: a bug check before the first frame (the info screen's MAC address, the telnet server) |
| `XNetGetEthernetLinkStatus` | 0 unless the link bit is set | the PHY's state as it is | no cable could count as a link |
| `XNetLoadConfigParams`, `XNetSaveConfigParams` | sign the network settings with an HMAC (`XboxHDKey`) and check it on load | no HMAC | the settings EvoX saved were reset by the next XDK title |
| `XMountMURootA`, `XUnmountMU` | memory units on H: to O: | from F: | a memory unit in controller 1 took F:/G:'s letters |
| `QueryPerformanceFrequency` | 733,333,333 | 734,767,901 | the frame timer and FPS 0.2% off |
| `fopen` with `"wt"` | text mode: `\n` written as `\r\n` | ignored | `evox.ini`, the script and flash logs saved with LF line ends (the `fopen` stand-in writes `\r\n` for `t`) |
| `fopen` on `CDROM0:\...` | opens through XAPI's `CreateFile`, which takes DOS device names | only `X:` drives; anything else is taken as relative to the current drive | the disc check couldn't open `CDROM0:\default.xbe`, so an EvoX disc showed as "Game"; such paths in the ini or scripts didn't open (the stand-in opens them with `CreateFileA` in a `fopencookie` stream; NT paths, `\Device\...`, open in neither) |

Checked and the same: the file functions, `XGetLaunchInfo`, `CreateThread`,
the time functions, `XGetVideoFlags`/`XGetVideoStandard`, the controller
functions, and the C runtime's formatting (RXDK translates MSVC's `%s` in
wide formats), `strtol`/`strtoul`/`atof`, `_stricmp`/`_wcsicmp`.

Checked at run time: the HMAC stand-in accepts the signature the MS
dashboard wrote (neither the original nor the rebuild takes the "bad
signature, reset" branch on the same disk: `xemu_boot.py --break`);
`--no-link` boots with the network skipped, and plugging the cable in
afterwards (`tools/ui/late_cable.txt`: the clock sync and the info texts then
call into XNet, which was never started) is survived by both, with the same
screens; a memory unit in controller 1
is H: in both, and takes a file over FTP (`net_difftest.py`); the script
runner's log is byte for byte the original's (`script_difftest.py`).

Also from RXDK: kernel functions are reached through stubs, so a function's
address isn't the kernel's (the in-game module reads the import table
instead, see docs/INGAME.md); kernel data such as `XboxHDKey` is reached
through `__imp_` pointers and is fine.
