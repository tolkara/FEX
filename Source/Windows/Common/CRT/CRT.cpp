// SPDX-License-Identifier: MIT
#include <iterator>
#include <windef.h>
#include <windows.h>
#include <winternl.h>
#include <wine/debug.h>
#include <rpmalloc/rpmalloc.h>
#include "CRT.h"

extern "C" {
__attribute__((section(".CRT$FEXA"))) void (*FEXA)() = nullptr;
__attribute__((section(".CRT$FEXZ"))) void (*FEXZ)() = nullptr;
__attribute__((section(".CRT$XIA"))) void (*XIA)() = nullptr;
__attribute__((section(".CRT$XIZ"))) void (*XIZ)() = nullptr;
__attribute__((section(".CRT$XCA"))) void (*XCA)() = nullptr;
__attribute__((section(".CRT$XCZ"))) void (*XCZ)() = nullptr;
__attribute__((section(".CRT$XDA"))) void (*XDA)() = nullptr;
__attribute__((section(".CRT$XDZ"))) void (*XDZ)() = nullptr;
__attribute__((section(".CRT$XLA"))) void (*XLA)(HINSTANCE, DWORD, LPVOID*) = nullptr;
__attribute__((section(".CRT$XZA"))) void (*XLZ)(HINSTANCE, DWORD, LPVOID*) = nullptr;

uint64_t _tls_index;
extern void (*__CTOR_LIST__[])();
extern void (*__DTOR_LIST__[])();

BOOL DllMainCRTStartup(HMODULE Handle, DWORD Reason, LPVOID Reserved) {
  LdrDisableThreadCalloutsForDll(Handle);
  return true;
}
}
namespace {
// Keep rpmalloc's span alignment without retaining an equally large padding
// reservation for every span. This matters on hosts with a bounded VM budget.
void* MapAllocatorPages(size_t Size, size_t Alignment, size_t* Offset, size_t* MappedSize) {
  MEM_ADDRESS_REQUIREMENTS Requirements {};
  Requirements.Alignment = Alignment;
#ifndef _M_ARM64EC
  SYSTEM_BASIC_INFORMATION Info {};
  if (NtQuerySystemInformation(SystemEmulationBasicInformation, &Info, sizeof(Info), nullptr)) {
    return nullptr;
  }
  Requirements.LowestStartingAddress = reinterpret_cast<void*>(Info.HighestUserAddress & ~(Info.AllocationGranularity - 1));
#endif
  MEM_EXTENDED_PARAMETER Parameter {};
  Parameter.Type = MemExtendedParameterAddressRequirements;
  Parameter.Pointer = &Requirements;
  void* Address = nullptr;
  SIZE_T AllocationSize = Size;
  if (NtAllocateVirtualMemoryEx(NtCurrentProcess(), &Address, &AllocationSize, MEM_RESERVE | MEM_TOP_DOWN,
                                PAGE_READWRITE, &Parameter, 1)) {
    return nullptr;
  }
  *Offset = 0;
  *MappedSize = AllocationSize;
  return Address;
}

void CommitAllocatorPages(void* Address, size_t Size) {
  SIZE_T AllocationSize = Size;
  if (NtAllocateVirtualMemory(NtCurrentProcess(), &Address, 0, &AllocationSize, MEM_COMMIT, PAGE_READWRITE)) {
    __fastfail(7);
  }
}

void DecommitAllocatorPages(void* Address, size_t Size) {
  SIZE_T AllocationSize = Size;
  if (NtFreeVirtualMemory(NtCurrentProcess(), &Address, &AllocationSize, MEM_DECOMMIT)) {
    __fastfail(7);
  }
}

void UnmapAllocatorPages(void* Address, size_t Offset, size_t) {
  Address = static_cast<char*>(Address) - Offset;
  SIZE_T AllocationSize = 0;
  if (NtFreeVirtualMemory(NtCurrentProcess(), &Address, &AllocationSize, MEM_RELEASE)) {
    __fastfail(7);
  }
}

rpmalloc_interface_t AllocatorPages {MapAllocatorPages, CommitAllocatorPages, DecommitAllocatorPages, UnmapAllocatorPages};

template<typename TFuncIt, typename... TArgs>
void RunFuncArray(TFuncIt Begin, TFuncIt End, TArgs... Args) {
  for (auto It = Begin; It != End; It++) {
    if (*It) {
      (**It)(Args...);
    }
  }
}
} // namespace

namespace FEX::Windows {
void InitCRTProcess() {
  rpmalloc_initialize(&AllocatorPages);

  auto GNUCtorBegin = &__CTOR_LIST__[1];
  auto GNUCtorEnd = GNUCtorBegin;
  while (*GNUCtorEnd != nullptr) {
    GNUCtorEnd++;
  }

  RunFuncArray(&FEXA, &FEXZ);
  RunFuncArray(std::reverse_iterator(GNUCtorEnd), std::reverse_iterator(GNUCtorBegin));
  RunFuncArray(&XIA, &XIZ);
  RunFuncArray(&XCA, &XCZ);
  RunFuncArray(&XLA, &XLZ, nullptr, DLL_PROCESS_ATTACH, nullptr);
}

void InitCRTThread() {
  rpmalloc_thread_initialize();
  RunFuncArray(&XLA, &XLZ, nullptr, DLL_THREAD_ATTACH, nullptr);
}

void DeinitCRTThread() {
  RunFuncArray(&XLA, &XLZ, nullptr, DLL_THREAD_DETACH, nullptr);
  rpmalloc_thread_finalize();
}
} // namespace FEX::Windows
