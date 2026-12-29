#pragma once

struct TESForm;
struct MiddleProcess;
struct TESAmmo;
struct bhkCharacterController;

struct AIProcess
{
    bhkCharacterController* GetCharController() noexcept;
    bool SetCurrentAmmo(TESAmmo* apAmmo) noexcept;

    void KnockExplosion(Actor* apActor, const NiPoint3* aSourceLocation, float afMagnitude);
    void SetHeadTrackTarget(Actor* apOwner, const NiPoint3& acTarget) noexcept;

    void* unk0;
    MiddleProcess* middleProcess;
    void* unk8;
    void* packageLock;
    struct TESPackage* package;
    uint32_t unk10[5];
    uint32_t packageFlags; // of the package they have now, 1.7.104: 0x2000 own pace, 0x100000 ignores combat, 0x800000 weapon in the hand
    uint16_t packageInterrupts;
    uint8_t unk42;
    uint8_t packagePace; // 0 walks, 1 jogs, 2 runs, 3 walks fast
    uint32_t unk34[8];
    float unk54;
    uint32_t unk58[4];
    TESForm* equippedObject[2];

    uint8_t pad88[0x137 - 0x88];

    int8_t movementType;
};

struct HighProcessData
{
    uint8_t pad0[0x218];
    char* strVoiceSubtitle;
    GameArray<std::tuple<uint32_t, void*>> KnowledgeArray; // BSTuple, std::tuple is prolly wrong
};

static_assert(offsetof(AIProcess, package) == 0x20);
static_assert(offsetof(AIProcess, packageFlags) == 0x3C && offsetof(AIProcess, packagePace) == 0x43);
static_assert(offsetof(AIProcess, movementType) == 0x137);
