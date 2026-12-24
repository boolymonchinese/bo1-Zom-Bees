// dbghelp: the engine loads dbghelp.dll at run time to name functions in profiler reports. There is none on
// Android (LoadLibraryA fails and the engine skips symbol names); only the types are needed.
#pragma once
#include <windows.h>

typedef struct _SYMBOL_INFO {
    ULONG SizeOfStruct;
    ULONG TypeIndex;
    ULONG64 Reserved[2];
    ULONG Index;
    ULONG Size;
    ULONG64 ModBase;
    ULONG Flags;
    ULONG64 Value;
    ULONG64 Address;
    ULONG Register;
    ULONG Scope;
    ULONG Tag;
    ULONG NameLen;
    ULONG MaxNameLen;
    char Name[1];
} SYMBOL_INFO, *PSYMBOL_INFO;
