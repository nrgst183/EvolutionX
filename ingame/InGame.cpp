// The in-game module (see InGame.h): the normal one, and with ELL_DEBUG the
// debug one's copy of the same (the debugger itself is in Debugger.cpp).
//
// The original's C runtime start-up (TLS 0x00001A30, heap 0x000019D5,
// _rtinit, _cinit; debug: TLS 0x000026D0, heap 0x00002685, _rtinit,
// _cinit) isn't here: nothing in the module uses the runtime.
#include "InGame.h"

extern "C" {

BYTE g_loaderCopy[LOADER_COPY_SIZE];    // 0x00006340 (debug: 0x0002D4A0)
LaunchParams *g_params;                 // 0x00006B40, also 0x00006330 (debug: 0x0002DCA0, also 0x0002D48C)
ULONG g_gameRegion;                     // 0x000062C0 (debug: 0x0001AF10)
volatile LONG g_resetting;              // 0x00001B6D (debug: 0x0000280D)
void *g_trainerFrame;                   // 0x00002217 (debug: 0x00005847)
static HANDLE g_resetThread;            // 0x0000632C (debug: 0x0002D488)

void BeforeXbe();
void LoadTrainer();
void AfterXbe();
void ApplyStickSwaps(BYTE *buttons);
void CheckResetCombo(const BYTE *buttons);
void GamepadHook();

// 0x00001960 (debug: 0x00002610): the module's entry point. The loader
// jumps here in place of the title's entry point, on the kernel's stack
// frame; the title's entry point runs inside this one. The set-up runs
// with write protection off (CR0.WP), so it can patch the title's code.
// The debug module starts its debugger between BeforeXbe and LoadTrainer
// and says goodbye after AfterXbe.
__attribute__((naked)) void EllEntry()
{
	__asm__ volatile(
		".intel_syntax noprefix\n"
		"pushad\n"
		"mov eax, cr0\n"
		"push eax\n"
		"and eax, 0xFFFEFFFF\n"
		"mov cr0, eax\n"
		"call _BeforeXbe\n"
#ifdef ELL_DEBUG
		"call _BeforeXbeDebug\n"
#endif
		"call _LoadTrainer\n"
		"pop eax\n"
		"mov cr0, eax\n"
		"popad\n"
		"call dword ptr [0x00010128]\n"
		"call _AfterXbe\n"
#ifdef ELL_DEBUG
		"jmp _AfterXbeDebug\n"
#else
		"ret\n"
#endif
		".att_syntax\n");
}

// 0x00001D61 (debug: 0x00003471): the AV region for the chosen video mode,
// put into the factory AV region setting (or what the TV encoder reports).
static void ApplyAvRegion(ULONG *avRegion)
{
	switch (g_gameRegion)
	{
	case 1:     // North America: NTSC-M
		*avRegion = (*avRegion & 0xFF0000FF) | 0x00400100;
		break;
	case 2:     // Japan: NTSC-J
		*avRegion = (*avRegion & 0xFF0000FF) | 0x00400200;
		break;
	case 4:     // Europe: PAL-I
		*avRegion = (*avRegion & 0xFF0000FF) | 0x00800300;
		break;
	}
}

// 0x00001DE9 (debug: 0x000034F9): the title's ExQueryNonVolatileSetting.
static NTSTATUS STDCALL QueryNonVolatileSettingHook(ULONG index, PULONG type, PVOID value, ULONG length, PULONG resultLength)
{
	NTSTATUS status = ExQueryNonVolatileSetting(index, type, value, length, resultLength);
	if (status == STATUS_SUCCESS && index == 0x103)         // XC_FACTORY_AV_REGION
	{
		ApplyAvRegion((ULONG *)value);
		return STATUS_SUCCESS;
	}
	// Quirk: with the video mode left as it is, g_gameRegion is 0xFFFFFFFF,
	// so titles see every region (region free).
	if (status == STATUS_SUCCESS && index == 0x104 && g_gameRegion != 0)   // XC_FACTORY_GAME_REGION
		*(ULONG *)value = g_gameRegion;
	return status;
}

// 0x00001E62 (debug: 0x00003572): the title's AvSendTVEncoderOption.
static VOID STDCALL SendTvEncoderOptionHook(PVOID registers, ULONG option, ULONG param, PULONG result)
{
	AvSendTVEncoderOption(registers, option, param, result);
	if (option == 6)        // AV_QUERY_AV_CAPABILITIES
		ApplyAvRegion(result);
}

// 0x00001B80 (debug: 0x0000564A): the title's kernel imports to replace (by
// the module's own import of the same function), and with what. The debug
// module also watches the title's memory allocations (for the debugger's
// memory search) and hides the network adapter from the title (the
// debugger has it). Quirk: its table also lists MmAllocateSystemMemory and
// MmFreeSystemMemory, with no hook, so they're left alone.
static void *const *const g_kernelHooks[][2] = {
#ifdef ELL_DEBUG
	{&KernelImport_NtAllocateVirtualMemory, (void *const *)&AllocateVirtualMemoryHook},
	{&KernelImport_NtFreeVirtualMemory, (void *const *)&FreeVirtualMemoryHook},
	{&KernelImport_MmAllocateContiguousMemoryEx, (void *const *)&AllocateContiguousMemoryExHook},
	{&KernelImport_MmAllocateContiguousMemory, (void *const *)&AllocateContiguousMemoryHook},
	{&KernelImport_MmFreeContiguousMemory, (void *const *)&FreeContiguousMemoryHook},
	{&KernelImport_PhyGetLinkState, (void *const *)&PhyGetLinkStateHook},
	{&KernelImport_PhyInitialize, (void *const *)&PhyInitializeHook},
#endif
	{&KernelImport_ExQueryNonVolatileSetting, (void *const *)&QueryNonVolatileSettingHook},
	{&KernelImport_AvSendTVEncoderOption, (void *const *)&SendTvEncoderOptionHook},
};

// 0x00001B98 (debug: 0x000056AA): points the title's kernel thunks
// (already linked by the kernel) at the hooks.
static void HookKernelImports()
{
	for (unsigned i = 0; i < sizeof(g_kernelHooks) / sizeof(g_kernelHooks[0]); i++)
	{
		for (DWORD *thunk = XBE_KERNEL_THUNKS; *thunk != 0; thunk++)
		{
			if (*thunk == (DWORD)*g_kernelHooks[i][0])
			{
				*thunk = (DWORD)g_kernelHooks[i][1];
				break;
			}
		}
	}
}

// 0x00002009 (debug: 0x00003719): in case the quick reboot doesn't happen.
// Quirk: 0 is HalHaltRoutine.
static VOID STDCALL ResetWatchdog(PVOID)
{
	EllSleep(6000);
	HalReturnToFirmware(HalHaltRoutine);
}

// 0x00002023 (debug: 0x00003733): the in-game reset (started by the
// gamepad hook): back to the dashboard with a quick reboot.
static VOID STDCALL ResetThread(PVOID)
{
	BYTE launchData[0xC00];
	EllMemset(launchData, 0, sizeof(launchData));
	// Quirk: 0x01234578, where the dashboard's own launches use 0x12345678.
	EllWriteTitleInfo(g_params->imageFileName, 0xDEADBEEF, 0x01234578, launchData);
	EllCreateThread(ResetWatchdog, nullptr, FALSE);
	HalReturnToFirmware(HalQuickRebootRoutine);
}

// 0x0000208E (debug: 0x0000379E)
static void StartReset()
{
	ULONG count;
	NtResumeThread(g_resetThread, &count);
}

// The gamepad code EvoX hooks: XPP's copy of a gamepad's report into its
// device state. Two builds of it (0x00000168, 60 bytes; 0x000001A4, 53
// bytes; debug: 0x00000364, 0x000003A0); the hook replaces
// lea esi, [eax+34h] / mov eax, ecx / shr ecx, 2 (at +18 and +21) with
// mov esi, GamepadHook / call esi / nop.
static const BYTE g_xppCopy1[60] = {
	0x8B, 0xC1, 0x8B, 0x48, 0x66, 0x83, 0xF9, 0x02, 0x8D, 0x50, 0x14, 0x72, 0x2E, 0x83, 0xC1, 0xFE,
	0x56, 0x57, 0x8D, 0x70, 0x34, 0x8B, 0xC1, 0xC1, 0xE9, 0x02, 0x8B, 0xFA, 0xF3, 0xA5, 0x8B, 0xC8,
	0x83, 0xE1, 0x03, 0xF3, 0xA4, 0xF6, 0x02, 0x3F, 0x5F, 0x5E, 0x75, 0x10, 0x33, 0xC0, 0x80, 0x7C,
	0x02, 0x02, 0x00, 0x75, 0x07, 0x40, 0x83, 0xF8, 0x07, 0x7E, 0xF3, 0xC3,
};
static const BYTE g_xppCopy2[53] = {
	0x8B, 0xC1, 0x8B, 0x48, 0x66, 0x53, 0x33, 0xDB, 0x83, 0xF9, 0x02, 0x8D, 0x50, 0x14, 0x72, 0x40,
	0x56, 0x83, 0xC1, 0xFE, 0x57, 0x8D, 0x70, 0x34, 0x8B, 0xC1, 0xC1, 0xE9, 0x02, 0x8B, 0xFA, 0xF3,
	0xA5, 0x8B, 0xC8, 0x83, 0xE1, 0x03, 0x6A, 0x08, 0xF3, 0xA4, 0x59, 0x5F, 0x8D, 0x42, 0x02, 0x5E,
	0x80, 0x38, 0x20, 0x73, 0x05,
};

static void PatchGamepadCopy(BYTE *code)
{
	code[0] = 0xBE;                         // mov esi, GamepadHook
	*(DWORD *)(code + 1) = (DWORD)&GamepadHook;
	*(WORD *)(code + 5) = 0xD6FF;           // call esi
	code[7] = 0x90;                         // nop
}

// 0x00001EA0 (debug: 0x000035B0): creates the reset thread (suspended) and
// hooks the gamepad code in the title's XPP section.
static void InstallReset()
{
	g_resetThread = EllCreateThread(ResetThread, nullptr, TRUE);
	BYTE *section = XBE_SECTIONS;
	for (DWORD i = 0; i < XBE_SECTION_COUNT; i++, section += 0x38)
	{
		// XBE section header: +0 flags, +4 address, +8 size, +0x14 name.
		if (**(DWORD **)(section + 0x14) != 0x00505058 || !(*(DWORD *)section & 2))     // "XPP", preload
			continue;
		BYTE *code = *(BYTE **)(section + 4);
		DWORD size = *(DWORD *)(section + 8);
		for (DWORD j = 0; j < size - 0x100; j++)
		{
			if (EllMemcmp(code + j, g_xppCopy1, sizeof(g_xppCopy1)) == 0)
			{
				PatchGamepadCopy(code + j + 18);
				return;
			}
			if (EllMemcmp(code + j, g_xppCopy2, sizeof(g_xppCopy2)) == 0)
			{
				PatchGamepadCopy(code + j + 21);
				return;
			}
		}
	}
}

// 0x00001D34 (debug: 0x00003444): puts the loader's page back as the
// module found it, for the next title (a quick reboot keeps the patched
// kernel).
static VOID STDCALL OnShutdown(PHAL_SHUTDOWN_REGISTRATION)
{
	DbgPrint("IGR_ShutDown\n");
	EllMemcpy((void *)LOADER_ADDRESS, g_loaderCopy, sizeof(g_loaderCopy));
}

static HAL_SHUTDOWN_REGISTRATION g_shutdown = {OnShutdown, (LONG)0x80000000, {nullptr, nullptr}};   // 0x000000E0 (debug: 0x000002DC)

// 0x00001BD0 (debug: 0x000032E0)
void BeforeXbe()
{
	DbgPrint("->BeforeXBE\n");
	EllMemcpy(g_loaderCopy, (const void *)LOADER_ADDRESS, sizeof(g_loaderCopy));
	DbgPrint("%08x : %08x \n", *(DWORD *)LOADER_ADDRESS, *(DWORD *)(LOADER_ADDRESS + 4));
	g_params = (LaunchParams *)(g_loaderCopy + 8);
	g_gameRegion = 0xFFFFFFFF;
	DbgPrint("%08x\n", g_params->videoMode);
	switch (g_params->videoMode)
	{
	case VIDEO_DEFAULT:
		g_gameRegion = 0xFFFFFFFF;
		break;
	case VIDEO_GAME:
		g_gameRegion = *(DWORD *)(XBE_CERTIFICATE + 0xA0);     // its game regions
		break;
	case VIDEO_NTSC_M:
		g_gameRegion = 1;
		break;
	case VIDEO_NTSC_J:
		g_gameRegion = 2;
		break;
	case VIDEO_PAL:
		g_gameRegion = 4;
		break;
	}
	DbgPrint("%08x\n", g_gameRegion);
	if (g_params->igr == 1)
		InstallReset();
	HalRegisterShutdownNotification(&g_shutdown, TRUE);
	HookKernelImports();
	DbgPrint("<-BeforeXBE\n");
}

// 0x00001D22 (debug: 0x00003432): if the title's entry point ever returns.
void AfterXbe()
{
	DbgPrint("Hello From the ell file (AfterXBE) ;-)\n");
}

// 0x00001AA5 (debug: 0x00002745), the part in C: swaps the thumbsticks
// (+0x0A and +0x0E from the buttons) and the thumbstick presses, as the
// dashboard was told.
void ApplyStickSwaps(BYTE *buttons)
{
	if (g_params->flags & LAUNCH_FLAG_SWAP_STICKS)
	{
		DWORD left = *(DWORD *)(buttons + 0x0A);
		*(DWORD *)(buttons + 0x0A) = *(DWORD *)(buttons + 0x0E);
		*(DWORD *)(buttons + 0x0E) = left;
	}
	if (g_params->flags & LAUNCH_FLAG_SWAP_STICK_PRESSES)
	{
		BYTE old = buttons[0];
		buttons[0] &= 0x3F;
		if (old & 0x80)
			buttons[0] |= 0x40;
		if (old & 0x40)
			buttons[0] |= 0x80;
	}
}

// 0x00001AA5 (debug: 0x00002745), the part in C: the reset combo. The
// digital buttons must be exactly the combo's (the low byte of wButtons);
// each analog button in it must be at least half pressed.
void CheckResetCombo(const BYTE *buttons)
{
	if (buttons[0] != g_params->buttonsDigital)
		return;
	WORD analog = g_params->buttonsAnalog;
	for (int i = 0; i < 8; i++)
	{
		if ((analog & (1 << i)) && buttons[2 + i] < 0x80)
			return;
	}
	g_resetting = 1;
	StartReset();
}

// 0x00001AA5 (debug: 0x00002745): called from the patched XPP code with eax
// the report and ecx its size; does what the patch replaced (esi = eax +
// 34h, the buttons; eax = ecx; ecx >>= 2). The trainer's per-frame code
// runs with esi the buttons and edi the launch parameters.
// Quirk: so the trainer's per-frame code only runs with in-game reset on,
// and stops once a reset has started.
__attribute__((naked)) void GamepadHook()
{
	__asm__ volatile(
		".intel_syntax noprefix\n"
		"lea esi, [eax + 0x34]\n"
		"push eax\n"
		"push edi\n"
		"mov edi, dword ptr [_g_params]\n"
		"pushad\n"
		"push esi\n"
		"call _ApplyStickSwaps\n"
		"add esp, 4\n"
		"popad\n"
		"cmp dword ptr [_g_resetting], 0\n"
		"jne 2f\n"
		"pushad\n"
		"mov eax, dword ptr [_g_trainerFrame]\n"
		"test eax, eax\n"
		"je 1f\n"
		"call eax\n"
		"1:\n"
		"popad\n"
		"pushad\n"
		"push esi\n"
		"call _CheckResetCombo\n"
		"add esp, 4\n"
		"popad\n"
		"2:\n"
		"pop edi\n"
		"pop eax\n"
		"mov eax, ecx\n"
		"shr ecx, 2\n"
		"ret\n"
		".att_syntax\n");
}

// The trainer's buffer (0x0000221B; debug: 0x0000584B; 0x800 bytes in the
// original, in the module's code).
static BYTE g_trainer[0x800] __attribute__((aligned(16)));

// Calls the trainer's start-up code with esi and ebp its base.
__attribute__((naked)) static void STDCALL CallTrainerInit(void *base, void *entry)
{
	__asm__ volatile(
		".intel_syntax noprefix\n"
		"pushad\n"
		"mov esi, dword ptr [esp + 0x24]\n"
		"mov eax, dword ptr [esp + 0x28]\n"
		"mov ebp, esi\n"
		"call eax\n"
		"popad\n"
		"ret 8\n"
		".att_syntax\n");
}

// 0x00002121 (debug: 0x00005751)
static bool ReadEtf(HANDLE file, DWORD offset, void *buffer, ULONG size)
{
	IO_STATUS_BLOCK io;
	LARGE_INTEGER position;
	position.QuadPart = offset;
	return NT_SUCCESS(NtReadFile(file, nullptr, nullptr, nullptr, &io, buffer, size, &position));
}

// 0x00002144 (debug: 0x00005774): evox.etf, (title id, offset) pairs ending
// with 0, then the trainers, each starting with its size. Loads the title's
// and runs its start-up code. (The debug module's copy also turns write
// protection off around the start-up code, though its entry point already
// has.)
void LoadTrainer()
{
	OBJECT_STRING name = RTL_CONSTANT_STRING("\\Device\\Harddisk0\\Partition1\\tdata\\evox\\evox.etf");
	OBJECT_ATTRIBUTES attributes = {nullptr, &name, OBJ_CASE_INSENSITIVE};
	IO_STATUS_BLOCK io;
	HANDLE file = nullptr;
	// (The original asked for GENERIC_READ alone; SYNCHRONIZE goes with
	// synchronous I/O.)
	NtOpenFile(&file, GENERIC_READ | SYNCHRONIZE, &attributes, &io, FILE_SHARE_READ,
	           FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
	if (file == nullptr)
		return;
	DWORD titleId = *(DWORD *)(XBE_CERTIFICATE + 8);
	for (DWORD at = 0;; at += 8)
	{
		DWORD entry[2] = {0, 0};
		// (Fix: the original read on past the end of the file, on the last
		// pair's values, if it had no end marker.)
		if (!ReadEtf(file, at, entry, sizeof(entry)) || entry[0] == 0)
			break;
		if (entry[0] != titleId)
			continue;
		DWORD size = 0;
		ReadEtf(file, entry[1], &size, sizeof(size));
		// (Fix: the original read any size into its 0x800 bytes, over the
		// module's own code after them.)
		if (size < TRAINER_FRAME + 4 || size > sizeof(g_trainer))
			break;
		ReadEtf(file, entry[1], g_trainer, size);
		NtClose(file);
		DWORD frame = *(DWORD *)(g_trainer + TRAINER_FRAME);
		if (frame != 0)
			g_trainerFrame = g_trainer + frame;
		*(void **)(g_trainer + TRAINER_DBGPRINT) = KernelImport_DbgPrint;
		CallTrainerInit(g_trainer, g_trainer + *(DWORD *)(g_trainer + TRAINER_INIT));
		__asm__ volatile("wbinvd");
		return;
	}
	NtClose(file);  // (Fix: the original left it open when the title had no trainer.)
}

}
