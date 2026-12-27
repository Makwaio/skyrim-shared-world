#pragma once

#include <Misc/BSFixedString.h>
#include <Misc/BSScript.h>

// The scripts things run, as the game keeps them: a table from the thing to its script objects. In the virtual machine the
// table is at kScriptTable, and the lock that goes with it at kScriptTableLock.
constexpr ptrdiff_t kScriptTableLock = 0x93A0;
constexpr ptrdiff_t kScriptTable = 0x93A8;

struct ScriptType
{
    uint32_t References;
    const char* Name; // from the game's string table: the same text is the same pointer, whatever its capitals
    ScriptType* pParent;
    const char* pDocumentation;
    uint32_t Linked : 2;
    uint32_t UserFlagCount : 6;
    uint32_t VariableCount : 10;
    uint32_t InitialValueCount : 10;
    uint32_t : 4;
    uint32_t Counts[3];
    const uint8_t* pData; // the user flags, 8 bytes each, then name and type of every variable
};
static_assert(offsetof(ScriptType, pData) == 0x30);

struct ScriptObject
{
    uint64_t Flags;
    ScriptType* pType;
    BSFixedString State;
    void* pLock;
    uint64_t Handle;
    uint64_t References;
    BSScript::Variable Variables[1];
};
static_assert(offsetof(ScriptObject, Handle) == 0x20);
static_assert(offsetof(ScriptObject, Variables) == 0x30);

struct ScriptEntry
{
    uint64_t Handle;
    uint32_t Count;
    union
    {
        uint64_t Single;
        uint64_t* pMany;
    };
    ScriptEntry* pNext; // 0: this one is free
};
static_assert(sizeof(ScriptEntry) == 0x20);

struct ScriptTable
{
    uint32_t pad0[3];
    uint32_t Capacity;
    uint64_t pad10[3];
    ScriptEntry* pEntries;
};
static_assert(offsetof(ScriptTable, pEntries) == 0x28);
