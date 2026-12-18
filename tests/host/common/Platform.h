// Host (PC) stand-in for src/common/Platform.h, for unit tests of code that
// only needs a few Xbox types.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#define EVOX_LAYOUT(condition, message) static_assert(condition, message)
inline void RtlInitializeCriticalSection(CRITICAL_SECTION *cs) { InitializeCriticalSection(cs); }
inline void RtlEnterCriticalSection(CRITICAL_SECTION *cs) { EnterCriticalSection(cs); }
inline void RtlLeaveCriticalSection(CRITICAL_SECTION *cs) { LeaveCriticalSection(cs); }
