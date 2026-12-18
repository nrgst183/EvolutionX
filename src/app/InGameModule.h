// Installing the in-game module ("Main : InsIGR", 0x00023AF0-0x00023D62, and
// the loader in the text section, 0x00596420-0x00596919).
//
// Just before EvoX launches a title, InstallInGameModule:
//  - writes E:\TDATA\EVOX\evox.ell: the module EvoX carries for [Misc]
//    TSR_Type (1: IGR and trainers, 2: the same plus the debugger),
//    encrypted, or e:\debug.ell as it is when that file exists;
//  - copies a small loader to 0x80000010 (the first page of the kernel's
//    memory, which survives the title launch);
//  - patches the kernel's call to the XBE entry point (call [0x00010128])
//    to call [0x80000010], the loader's hook.
// When the kernel then starts the title, the hook reads evox.ell from
// \Device\Harddisk0\Partition1\tdata\evox, decrypts and relocates it, links
// it to the kernel's exports and jumps to its entry point, which installs
// IGR and the trainer (evox.etf) and then calls the title's own entry point.
// An XBE with EvoX's title id undoes the patch instead.
#pragma once

#include "common/Platform.h"

// 0x0059647B (in the loader, 0x80000018 once copied): flags for the module
// from the launched item: 1 ID_SwapStick_Move, 2 ID_SwapStick_Press.
extern BYTE g_tsrLaunchFlags;

// 0x00023BA0: installs the module for g_tsrType (called by main just before
// the title launches, with g_tsrParams filled in).
void InstallInGameModule();
