#include <TiltedOnlinePCH.h>

#include <Services/SharedCharacter.h>
#include <Services/PapyrusService.h>

#include <World.h>
#include <Games/TES.h>
#include <Games/Memory.h>
#include <Games/Overrides.h>
#include <SaveLoad.h>

#include <PlayerCharacter.h>
#include <EquipManager.h>
#include <Forms/TESNPC.h>
#include <Forms/BGSOutfit.h>
#include <Forms/TESRace.h>
#include <Forms/BGSTextureSet.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Forms/TESFaction.h>
#include <Forms/TESGlobal.h>
#include <ExtraData/ExtraAliasInstanceArray.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <Forms/TESWorldSpace.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/SpellItem.h>
#include <Forms/EffectSetting.h>
#include <Components/TESTexture.h>
#include <Components.h>
#include <Systems/FaceGenSystem.h>
#include <Interface/UI.h>
#include <Misc/GameVM.h>

#include <Structs/GridCellCoords.h>

#include <map>
#include <mutex>
#include <sstream>
#include <unordered_set>

void QueueMainLoopTask(std::function<void()> aTask) noexcept;

namespace SharedCharacter
{
namespace
{
constexpr uint32_t kVersion = 8; // 8: + vampires and werewolves, 7: + effects of a home-made poison on a weapon, 6: + followers, 2: + face complexion, 3: + bounties, 4: + carry weight, race made as, favorites, 5: + item names

// Skyrim SE form types: the game keeps one array per type in its data handler, from 0x10, 0x18 bytes apart
// (quests sit at 0x748 = type 77, factions at 0x118 = type 11, as in TES.h)
constexpr uint32_t kFormTypeFaction = 11;
constexpr uint32_t kFormTypeSpell = 22;
constexpr uint32_t kFormTypeQuest = 77;
constexpr uint32_t kFormTypePerk = 92;
constexpr uint32_t kFormTypeShout = 119;

// TESNPC change flags, as the game saves them
constexpr uint32_t kChangeBaseData = 0x2;      // level, sex flag, offsets
constexpr uint32_t kChangeFullName = 0x20;     // name
constexpr uint32_t kChangeFace = 0x800;        // head parts, morphs, colours
constexpr uint32_t kChangeGender = 0x1000000;  // sex
constexpr uint32_t kChangeRace = 0x2000000;    // race
constexpr uint32_t kNpcFlags = kChangeBaseData | kChangeFullName | kChangeFace | kChangeGender | kChangeRace;

// PlayerCharacter: unspent perk points, one byte after difficulty + 8 (1.7.104: +0xB11, the Papyrus native
// Game.AddPerkPoints writes there)
uint8_t& PerkPoints(PlayerCharacter* apPlayer) noexcept
{
    return *(reinterpret_cast<uint8_t*>(&apPlayer->difficulty) + 9);
}

// PlayerCharacter race data (1.7.104, right after the tint arrays): the face complexion texture set, and the race the
// character was made as. The race menu sets the latter before switching race (RVA 0x969564), and the game rebuilds the
// head and tint layers for it on load; SwitchRace (RVA 0x6ADADB) compares against it to undo beast forms.
BGSTextureSet*& Complexion(PlayerCharacter* apPlayer) noexcept
{
    return *reinterpret_cast<BGSTextureSet**>(reinterpret_cast<uint8_t*>(apPlayer) + 0xB40);
}
TESRace*& CharGenRace(PlayerCharacter* apPlayer) noexcept
{
    return *reinterpret_cast<TESRace**>(reinterpret_cast<uint8_t*>(apPlayer) + 0xB48);
}
static_assert(offsetof(PlayerCharacter, overlayTints) + sizeof(void*) == 0xB40);

// TESRace: playable flag and starting attributes (RACE_DATA at 0xE8)
constexpr size_t kRaceData = 0xE8;
bool IsPlayableRace(const TESRace* apRace) noexcept
{
    return apRace && (*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(apRace) + kRaceData + 0x20) & 1) != 0;
}
// A werewolf or vampire lord wears another body for a while. Vampires don't: theirs isn't flagged playable either (the
// race menu leaves it out), but it's the character's own.
bool IsBeastRace(const TESRace* apRace) noexcept
{
    constexpr uint32_t cWerewolf = 0xCDD84;
    static const uint32_t s_vampireLord = []() {
        Mod* pMod = ModManager::Get()->GetByName("Dawnguard.esm");
        return pMod && pMod->IsLoaded() ? pMod->GetFormId(0x283A) : 0u;
    }();
    const uint32_t cId = apRace ? reinterpret_cast<const TESForm*>(apRace)->formID : 0;
    return cId && !IsPlayableRace(apRace) && (cId == cWerewolf || cId == s_vampireLord);
}
float RaceStarting(const TESRace* apRace, int aIndex) noexcept // 0 health, 1 magicka, 2 stamina
{
    return *reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(apRace) + kRaceData + 0x24 + aIndex * 4);
}
uint8_t RaceSkillBonus(const TESRace* apRace, uint32_t aActorValue) noexcept
{
    const uint8_t* pBoosts = reinterpret_cast<const uint8_t*>(apRace) + kRaceData;
    for (int i = 0; i < 7; ++i)
    {
        if (pBoosts[i * 2] == aActorValue)
            return pBoosts[i * 2 + 1];
    }
    return 0;
}

GameArray<TESForm*>& FormsOfType(uint32_t aType) noexcept
{
    return *reinterpret_cast<GameArray<TESForm*>*>(reinterpret_cast<uint8_t*>(ModManager::Get()) + 0x10 + aType * 0x18);
}

// ---- Papyrus natives, called the way the VM calls them: (vm, stack id, self, args...). Checked against the 1.7.104
// code: AddSpell(self, spell, verbose) reads verbose from the stack, HasSpell takes a spell or a shout.
template <class TReturn, class... TArgs> TReturn CallNative(const char* acpScope, const char* acpName, TReturn aDefault, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpScope, acpName);
    auto* pVM = GameVM::Get();
    if (!pFunction || !pVM)
    {
        spdlog::error("Shared world: Papyrus {}.{} isn't available", acpScope, acpName);
        return aDefault;
    }
    using TFunction = TReturn(__fastcall*)(BSScript::IVirtualMachine*, uint32_t, TArgs...);
    return reinterpret_cast<TFunction>(const_cast<void*>(pFunction))(pVM->virtualMachine, 0, aArgs...);
}

template <class... TArgs> void CallNativeVoid(const char* acpScope, const char* acpName, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpScope, acpName);
    auto* pVM = GameVM::Get();
    if (!pFunction || !pVM)
    {
        spdlog::error("Shared world: Papyrus {}.{} isn't available", acpScope, acpName);
        return;
    }
    using TFunction = void(__fastcall*)(BSScript::IVirtualMachine*, uint32_t, TArgs...);
    reinterpret_cast<TFunction>(const_cast<void*>(pFunction))(pVM->virtualMachine, 0, aArgs...);
}

// ---- Followers. The world is one player's save, and so is the follower in it. Each player has their own: without this,
// whoever loaded the world next had the other's follower tagging along in their game, and couldn't hire anyone.

constexpr uint32_t kFollowerQuest = 0x750BA; // DialogueFollower
constexpr uint32_t kFollowerCounts[2] = {0xBCC98, 0x5C84A}; // PlayerFollowerCount, PlayerAnimalCount
constexpr uint32_t kDismissedFaction = 0x5C84C;
constexpr uint32_t kHirelingFaction = 0xBD738;
constexpr uint32_t kWaitingForPlayer = 95;

TESForm* FollowerAlias(uint32_t aSlot) noexcept
{
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(kFollowerQuest));
    if (!pQuest)
        return nullptr;
    for (uint32_t i = 0; i < pQuest->aliases.length; ++i)
    {
        auto* pAlias = static_cast<BGSBaseAlias*>(pQuest->aliases.data[i]);
        if (pAlias && pAlias->aliasId == aSlot)
            return reinterpret_cast<TESForm*>(pAlias); // only handed on to natives
    }
    return nullptr;
}

Actor* CurrentFollower(uint32_t aSlot) noexcept
{
    auto* pQuest = Cast<TESQuest>(TESForm::GetById(kFollowerQuest));
    return pQuest ? Cast<Actor>(pQuest->GetAliasedRef(aSlot)) : nullptr;
}

// The factions that keep a bounty: the holds, and a few like the Forsworn or the Orc strongholds
template <class TFunc> void ForEachCrimeFaction(TFunc&& aFunc) noexcept
{
    constexpr uint32_t kTrackCrime = 1 << 6;
    auto& factions = FormsOfType(kFormTypeFaction);
    for (uint32_t i = 0; i < factions.length; ++i)
    {
        auto* pFaction = static_cast<TESFaction*>(factions.data[i]);
        if (pFaction && (pFaction->factionFlags & kTrackCrime))
            aFunc(pFaction);
    }
}

bool HasSpellOrShout(Actor* apActor, TESForm* apForm) noexcept
{
    return CallNative<bool>("Actor", "HasSpell", false, apActor, apForm);
}

// ---- Forms by plugin name and id, so a stored character doesn't depend on this session's ids
bool FormToRef(uint32_t aFormId, std::string& aModName, uint32_t& aBaseId) noexcept
{
    if (aFormId == 0 || (aFormId >> 24) == 0xFF)
        return false;

    auto* pManager = ModManager::Get();
    auto* pEntry = &pManager->mods.entry;
    const bool cLite = (aFormId >> 24) == 0xFE;
    while (pEntry && pEntry->data)
    {
        Mod* pMod = pEntry->data;
        if (pMod->IsLoaded())
        {
            if (cLite && pMod->IsLite() && pMod->liteId == ((aFormId >> 12) & 0xFFF))
            {
                aModName = pMod->filename;
                aBaseId = aFormId & 0xFFF;
                return true;
            }
            if (!cLite && !pMod->IsLite() && pMod->standardId == (aFormId >> 24))
            {
                aModName = pMod->filename;
                aBaseId = aFormId & 0xFFFFFF;
                return true;
            }
        }
        pEntry = pEntry->next;
    }
    return false;
}

uint32_t RefToForm(const std::string& acModName, uint32_t aBaseId) noexcept
{
    Mod* pMod = ModManager::Get()->GetByName(acModName.c_str());
    if (!pMod || !pMod->IsLoaded())
        return 0;
    return pMod->GetFormId(aBaseId);
}

// ---- A little binary writer and a bounds-checked reader
struct Writer
{
    std::string Out;

    template <class T> void Put(const T& acValue) { Out.append(reinterpret_cast<const char*>(&acValue), sizeof(T)); }
    void PutString(const std::string& acValue)
    {
        Put(static_cast<uint32_t>(acValue.size()));
        Out.append(acValue);
    }
    // Kind 0: nothing, 1: plugin + id, 2: a form the game made this session (only its raw id)
    void PutForm(uint32_t aFormId)
    {
        std::string modName;
        uint32_t baseId = 0;
        if (FormToRef(aFormId, modName, baseId))
        {
            Put<uint8_t>(1);
            PutString(modName);
            Put(baseId);
        }
        else if ((aFormId >> 24) == 0xFF)
        {
            Put<uint8_t>(2);
            Put(aFormId);
        }
        else
            Put<uint8_t>(0);
    }
    void PutGameId(World& aWorld, const GameId& acId)
    {
        if (acId.ModId == 0xFFFFFFFF)
        {
            Put<uint8_t>(2);
            Put(acId.BaseId);
            return;
        }
        PutForm(acId ? aWorld.GetModSystem().GetGameId(acId) : 0);
    }
};

struct Reader
{
    const std::string& In;
    size_t Pos{};
    bool Failed{};

    template <class T> T Get()
    {
        T value{};
        if (Failed || Pos + sizeof(T) > In.size())
        {
            Failed = true;
            return value;
        }
        std::memcpy(&value, In.data() + Pos, sizeof(T));
        Pos += sizeof(T);
        return value;
    }
    std::string GetString()
    {
        const uint32_t cSize = Get<uint32_t>();
        if (Failed || Pos + cSize > In.size())
        {
            Failed = true;
            return {};
        }
        std::string value = In.substr(Pos, cSize);
        Pos += cSize;
        return value;
    }
    // Returns the form id in this session, 0 when it's gone (a plugin removed) or was never there;
    // aTemporary receives the raw id of a form the game made at runtime
    uint32_t GetForm(uint32_t* apTemporary = nullptr)
    {
        const uint8_t cKind = Get<uint8_t>();
        if (cKind == 1)
        {
            const std::string cModName = GetString();
            const uint32_t cBaseId = Get<uint32_t>();
            return Failed ? 0 : RefToForm(cModName, cBaseId);
        }
        if (cKind == 2)
        {
            const uint32_t cRaw = Get<uint32_t>();
            if (apTemporary)
                *apTemporary = cRaw;
            return 0;
        }
        if (cKind != 0)
            Failed = true;
        return 0;
    }
    GameId GetGameId(World& aWorld)
    {
        uint32_t temporary = 0;
        const uint32_t cFormId = GetForm(&temporary);
        if (temporary)
            return GameId(0xFFFFFFFF, temporary);
        GameId id{};
        if (cFormId)
            aWorld.GetModSystem().GetServerModId(cFormId, id);
        return id;
    }
};

void SerializeNpc(const TESNPC* apNpc, uint32_t aChangeFlags, std::string& aOut) noexcept
{
    ScopedSaveLoadOverride saveLoadOverride;

    static char s_buffer[1 << 16];
    BGSSaveFormBuffer saveBuffer;
    saveBuffer.buffer = s_buffer;
    saveBuffer.capacity = sizeof(s_buffer);
    saveBuffer.changeFlags = aChangeFlags;

    apNpc->Save(&saveBuffer);

    aOut.assign(saveBuffer.buffer, saveBuffer.position);
    saveBuffer.buffer = nullptr;
}

TESObjectCELL* ResolveCell(uint32_t aCellId, uint32_t aWorldSpaceId, const NiPoint3& acPosition) noexcept
{
    if (aCellId)
    {
        if (TESObjectCELL* pCell = Cast<TESObjectCELL>(TESForm::GetById(aCellId)))
            return pCell;
    }
    if (TESWorldSpace* pWorldSpace = Cast<TESWorldSpace>(TESForm::GetById(aWorldSpaceId)))
    {
        const GridCellCoords cCoordinates = GridCellCoords::CalculateGridCellCoords(acPosition.x, acPosition.y);
        return pWorldSpace->GetCellForMove(cCoordinates.X, cCoordinates.Y);
    }
    return nullptr;
}

// Player tint layers (skin tone, warpaint, dirt...): replaced wholesale, as the race may have changed. The old masks
// are left alone rather than freed, in case something still points at them.
void SetPlayerTints(PlayerCharacter* apPlayer, const Vector<Tint>& acTints) noexcept
{
    if (acTints.empty())
        return;

    GameArray<TintMask*>& tints = apPlayer->baseTints;
    const uint32_t cCount = static_cast<uint32_t>(acTints.size());
    auto** ppData = static_cast<TintMask**>(Memory::Allocate(sizeof(TintMask*) * cCount));
    for (uint32_t i = 0; i < cCount; ++i)
    {
        TintMask* pMask = Memory::New<TintMask>();
        pMask->alpha = acTints[i].Alpha;
        pMask->color = acTints[i].Color;
        pMask->type = acTints[i].Type;

        auto* pTexture = Memory::New<TESTexture>();
        pTexture->Construct();
        pTexture->Init();
        pTexture->name.Set(acTints[i].Name.c_str());
        pMask->texture = pTexture;

        ppData[i] = pMask;
    }
    tints.data = ppData;
    tints.capacity = cCount;
    tints.length = cCount;
}

Tints ToNetTints(const Vector<Tint>& acTints) noexcept
{
    Tints result{};
    for (const auto& tint : acTints)
    {
        Tints::Entry entry{};
        entry.Name = String(tint.Name.c_str());
        entry.Alpha = tint.Alpha;
        entry.Color = tint.Color;
        entry.Type = tint.Type;
        result.Entries.push_back(std::move(entry));
    }
    return result;
}

// Spells, perks or shouts: remove what the world's character had that this one doesn't, add what's missing
template <class THas, class TAdd, class TRemove>
void SyncForms(uint32_t aType, const Vector<uint32_t>& acWanted, THas aHas, TAdd aAdd, TRemove aRemove, const char* acpWhat) noexcept
{
    std::unordered_set<uint32_t> wanted(acWanted.begin(), acWanted.end());
    uint32_t added = 0, removed = 0;
    auto& forms = FormsOfType(aType);
    for (uint32_t i = 0; i < forms.length; ++i)
    {
        TESForm* pForm = forms.data[i];
        if (!pForm)
            continue;
        const bool cHas = aHas(pForm);
        const bool cWant = wanted.count(pForm->formID) != 0;
        if (cHas && !cWant)
        {
            aRemove(pForm);
            ++removed;
        }
        else if (!cHas && cWant)
        {
            aAdd(pForm);
            ++added;
        }
    }
    spdlog::info("Shared world: {} +{} -{}", acpWhat, added, removed);
}

constexpr float kSkillUseCurve = 1.95f; // fSkillUseCurve
constexpr float kXpLevelUpBase = 75.f;  // fXPLevelUpBase
constexpr float kXpLevelUpMult = 25.f;  // fXPLevelUpMult

// The xp a skill needs for its next level, as the game works it out when a skill levels up
float SkillThreshold(uint32_t aActorValue, float aLevel) noexcept
{
    using TCalculate = bool(uint32_t, float*, float*, float*, float*);
    POINTER_SKYRIMSE(TCalculate, s_calculate, 27244);
    float useMult = 1.f, useOffset = 0.f, improveMult = 1.f, improveOffset = 0.f;
    if (!s_calculate.Get()(aActorValue, &useMult, &useOffset, &improveMult, &improveOffset))
        return 0.f;
    return improveMult * std::pow(aLevel, kSkillUseCurve) + improveOffset;
}

// The character's items instead of the ones the world came with. The game never lets go of a quest item, nor of ordinary
// copies in the same stack: what's still there after emptying the bag counts, or they'd double with every login.
void ApplyInventory(PlayerCharacter* apPlayer, const Inventory& acItems) noexcept
{
    ScopedInventoryOverride _;
    apPlayer->RemoveAllItems();

    std::map<uint32_t, int32_t> kept; // form id, how many
    std::map<uint32_t, GameId> keptIds;
    const auto& modSystem = World::Get().GetModSystem();
    for (const auto& entry : apPlayer->GetInventory().Entries)
    {
        if (const uint32_t cFormId = modSystem.GetGameId(entry.BaseId))
        {
            kept[cFormId] += entry.Count;
            keptIds[cFormId] = entry.BaseId;
            spdlog::info("Shared world: {:X} x{} stays in the bag (quest item: {})", cFormId, entry.Count, entry.IsQuestItem);
        }
    }

    // What they're wearing last, so the copies already there stand for the ones in the bag
    for (const bool cWorn : {false, true})
    {
        for (const auto& wanted : acItems.Entries)
        {
            if (wanted.IsWorn() != cWorn || wanted.Count <= 0)
                continue;
            Inventory::Entry entry = wanted;
            if (const auto it = kept.find(modSystem.GetGameId(entry.BaseId)); it != kept.end())
            {
                const int32_t cThere = std::clamp(it->second, 0, entry.Count);
                it->second -= cThere;
                entry.Count -= cThere;
            }
            if (entry.Count > 0)
                apPlayer->AddOrRemoveItem(entry, true);
        }
    }

    for (const auto& [formId, count] : kept)
    {
        if (count <= 0)
            continue;
        Inventory::Entry extra{};
        extra.BaseId = keptIds[formId];
        extra.Count = -count;
        apPlayer->AddOrRemoveItem(extra, true);
    }
    apPlayer->SetMagicEquipment(acItems.CurrentMagicEquipment);
}

// ---- Favorites: items carry an extra (type 0x49, with the hotkey 0 to 7 in it or -1), spells and shouts are in a list
// of their own. 1.7.104, as the favorites, inventory and magic menus do it (0x92E110, 0x9139D6, 0x954710).
constexpr auto kExtraHotkey = static_cast<ExtraDataType>(0x49);

int8_t GetHotkey(ExtraDataList* apList) noexcept
{
    TP_THIS_FUNCTION(TGetHotkey, int8_t, ExtraDataList);
    POINTER_SKYRIMSE(TGetHotkey, s_getHotkey, 11666);
    return TiltedPhoques::ThisCall(s_getHotkey, apList);
}

struct FavoriteSpells
{
    uint8_t pad0[0x10];
    GameArray<TESForm*> Forms;   // sorted by address
    GameArray<TESForm*> Hotkeys; // by slot, null where there's none

    static FavoriteSpells* Get() noexcept
    {
        POINTER_SKYRIMSE(FavoriteSpells*, s_favorites, 403337);
        return *s_favorites.Get();
    }
    void Add(TESForm* apForm) noexcept
    {
        TP_THIS_FUNCTION(TSetFavorite, void, FavoriteSpells, TESForm*);
        POINTER_SKYRIMSE(TSetFavorite, s_setFavorite, 52004);
        TiltedPhoques::ThisCall(s_setFavorite, this, apForm);
    }
    void Remove(TESForm* apForm) noexcept
    {
        TP_THIS_FUNCTION(TRemoveFavorite, void, FavoriteSpells, TESForm*);
        POINTER_SKYRIMSE(TRemoveFavorite, s_removeFavorite, 52005);
        TiltedPhoques::ThisCall(s_removeFavorite, this, apForm);
    }
    void SetHotkey(TESForm* apForm, uint8_t aSlot) noexcept
    {
        TP_THIS_FUNCTION(TSetSpellHotkey, void, FavoriteSpells, TESForm*, uint8_t);
        POINTER_SKYRIMSE(TSetSpellHotkey, s_setSpellHotkey, 52009);
        TiltedPhoques::ThisCall(s_setSpellHotkey, this, apForm, aSlot);
    }
    void ClearHotkey(uint8_t aSlot) noexcept
    {
        TP_THIS_FUNCTION(TClearHotkey, void, FavoriteSpells, uint8_t);
        POINTER_SKYRIMSE(TClearHotkey, s_clearHotkey, 52010);
        TiltedPhoques::ThisCall(s_clearHotkey, this, aSlot);
    }
};
static_assert(offsetof(FavoriteSpells, Hotkeys) == 0x28);

void DescribeExtras(ExtraDataList* apList, float& aHealth, bool& aEnchanted) noexcept
{
    Inventory::Entry entry{};
    if (apList)
        TESObjectREFR::GetItemFromExtraData(entry, apList);
    aHealth = entry.ExtraHealth;
    aEnchanted = static_cast<bool>(entry.ExtraEnchantId);
}

void ListFavorites(PlayerCharacter* apPlayer, Data& aOut) noexcept
{
    if (ExtraContainerChanges::Data* pChanges = apPlayer->GetContainerChanges(); pChanges && pChanges->entries)
    {
        for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
        {
            if (!pEntry || !pEntry->form || !pEntry->dataList || pEntry->count <= 0 || pEntry->form->IsTemporary())
                continue;
            for (ExtraDataList* pList : *pEntry->dataList)
            {
                if (!pList || !pList->Contains(kExtraHotkey))
                    continue;
                Data::FavoriteItem item{};
                item.FormId = pEntry->form->formID;
                item.Hotkey = GetHotkey(pList);
                DescribeExtras(pList, item.Health, item.Enchanted);
                aOut.FavoriteItems.push_back(item);
            }
        }
    }
    if (FavoriteSpells* pMagic = FavoriteSpells::Get())
    {
        for (uint32_t i = 0; i < pMagic->Forms.length; ++i)
        {
            TESForm* pForm = pMagic->Forms[i];
            if (!pForm)
                continue;
            Data::FavoriteSpell magic{};
            magic.FormId = pForm->formID;
            for (uint32_t slot = 0; slot < pMagic->Hotkeys.length && slot < 8; ++slot)
            {
                if (pMagic->Hotkeys[slot] == pForm)
                    magic.Hotkey = static_cast<int8_t>(slot);
            }
            aOut.FavoriteMagic.push_back(magic);
        }
    }
}

void ApplyFavorites(PlayerCharacter* apPlayer, const Data& acData) noexcept
{
    TP_THIS_FUNCTION(TSetFavorite, void, ExtraContainerChanges::Data, ExtraContainerChanges::Entry*, ExtraDataList*);
    POINTER_SKYRIMSE(TSetFavorite, s_setFavorite, 16098);
    TP_THIS_FUNCTION(TSetHotkey, void, ExtraDataList, int8_t);
    POINTER_SKYRIMSE(TSetHotkey, s_setHotkey, 11664);

    uint32_t items = 0;
    ExtraContainerChanges::Data* pChanges = apPlayer->GetContainerChanges();
    for (const auto& wanted : acData.FavoriteItems)
    {
        ExtraContainerChanges::Entry* pFound = nullptr;
        for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
        {
            if (pEntry && pEntry->form && pEntry->form->formID == wanted.FormId && pEntry->count > 0)
                pFound = pEntry;
        }
        if (!pFound)
            continue;
        // The very one, when there are several: same upgrade, enchanted or not, and not a favorite yet
        ExtraDataList* pBest = nullptr;
        if (pFound->dataList)
        {
            for (ExtraDataList* pList : *pFound->dataList)
            {
                float health = 0.f;
                bool enchanted = false;
                if (!pList || pList->Contains(kExtraHotkey))
                    continue;
                DescribeExtras(pList, health, enchanted);
                if (health == wanted.Health && enchanted == wanted.Enchanted)
                    pBest = pList;
            }
        }
        if (!pBest && (wanted.Health > 0.f || wanted.Enchanted))
            continue;
        TiltedPhoques::ThisCall(s_setFavorite, pChanges, pFound, pBest);
        ++items;
        if (wanted.Hotkey < 0 || !pFound->dataList)
            continue;
        for (ExtraDataList* pList : *pFound->dataList)
        {
            if (pList && (pList == pBest || !pBest) && pList->Contains(kExtraHotkey))
            {
                TiltedPhoques::ThisCall(s_setHotkey, pList, wanted.Hotkey);
                break;
            }
        }
    }

    uint32_t spells = 0;
    if (FavoriteSpells* pMagic = FavoriteSpells::Get())
    {
        // First the ones the world came with, someone else's
        for (uint8_t slot = 0; slot < 8; ++slot)
            pMagic->ClearHotkey(slot);
        Vector<TESForm*> old;
        for (uint32_t i = 0; i < pMagic->Forms.length; ++i)
            old.push_back(pMagic->Forms[i]);
        for (TESForm* pForm : old)
            pMagic->Remove(pForm);
        for (const auto& wanted : acData.FavoriteMagic)
        {
            TESForm* pForm = TESForm::GetById(wanted.FormId);
            if (!pForm || !HasSpellOrShout(apPlayer, pForm))
                continue;
            pMagic->Add(pForm);
            if (wanted.Hotkey >= 0)
                pMagic->SetHotkey(pForm, static_cast<uint8_t>(wanted.Hotkey));
            ++spells;
        }
    }
    spdlog::info("Shared world: favorites on: {} of {} items, {} of {} spells and shouts", items, acData.FavoriteItems.size(), spells, acData.FavoriteMagic.size());
}
} // namespace

bool IsLoadingScreenUp() noexcept
{
    UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(BSFixedString("Loading Menu"));
}

bool IsRaceMenuOpen() noexcept
{
    UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(BSFixedString("RaceSex Menu"));
}

bool IsInBeastForm() noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    return pPlayer && IsBeastRace(pPlayer->race);
}

bool CanCapture() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || IsLoadingScreenUp() || IsRaceMenuOpen())
        return false;
    return pPlayer->race && !IsBeastRace(pPlayer->race);
}

std::string Capture(World& aWorld) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESNPC* pNpc = pPlayer ? Cast<TESNPC>(pPlayer->baseForm) : nullptr;
    if (!pNpc)
        return {};

    Writer w;
    w.Out.append("STRC", 4);
    w.Put(kVersion);

    // Looks
    w.Put(kNpcFlags);
    std::string npcBuffer;
    SerializeNpc(pNpc, kNpcFlags, npcBuffer);
    w.PutString(npcBuffer);
    w.PutForm(pPlayer->race ? pPlayer->race->formID : 0);

    const GameArray<TintMask*>& tints = pPlayer->baseTints;
    w.Put(tints.length);
    for (uint32_t i = 0; i < tints.length; ++i)
    {
        TintMask* pMask = tints.data[i];
        const char* cpName = pMask && pMask->texture ? pMask->texture->name.AsAscii() : nullptr;
        w.PutString(cpName ? cpName : "");
        w.Put(pMask ? pMask->alpha : 0.f);
        w.Put(pMask ? pMask->color : 0u);
        w.Put(pMask ? pMask->type : 0u);
    }

    // Progress
    Skills* pSkills = *pPlayer->pSkills;
    w.Put(pSkills->xp);
    w.Put(pSkills->levelThreshold);
    for (uint32_t i = 0; i < 18; ++i)
    {
        w.Put(pSkills->skills[i].level);
        w.Put(pSkills->skills[i].xp);
        w.Put(pSkills->skills[i].levelThreshold);
        w.Put(pSkills->legendaryLevels[i]);
    }

    w.Put<uint32_t>(21);
    for (uint32_t av = ActorValueInfo::kOneHanded; av <= ActorValueInfo::kStamina; ++av)
    {
        w.Put(av);
        w.Put(pPlayer->actorValueOwner.GetBaseValue(av));
    }
    w.Put(pPlayer->GetActorValue(ActorValueInfo::kDragonSouls));
    w.Put(PerkPoints(pPlayer));

    // Perks, spells, shouts
    Vector<uint32_t> owned;
    auto& perks = FormsOfType(kFormTypePerk);
    for (uint32_t i = 0; i < perks.length; ++i)
    {
        if (perks.data[i] && pPlayer->GetPerkRank(perks.data[i]->formID) != 0)
            owned.push_back(perks.data[i]->formID);
    }
    w.Put(static_cast<uint32_t>(owned.size()));
    for (uint32_t id : owned)
        w.PutForm(id);

    for (uint32_t type : {kFormTypeSpell, kFormTypeShout})
    {
        owned.clear();
        auto& forms = FormsOfType(type);
        for (uint32_t i = 0; i < forms.length; ++i)
        {
            if (forms.data[i] && HasSpellOrShout(pPlayer, forms.data[i]))
                owned.push_back(forms.data[i]->formID);
        }
        w.Put(static_cast<uint32_t>(owned.size()));
        for (uint32_t id : owned)
            w.PutForm(id);
    }

    // Inventory and what's equipped
    const Inventory cInventory = pPlayer->GetActorInventory();
    w.Put(static_cast<uint32_t>(cInventory.Entries.size()));
    for (const auto& entry : cInventory.Entries)
    {
        w.PutGameId(aWorld, entry.BaseId);
        w.Put(entry.Count);
        w.Put(entry.ExtraCharge);
        w.PutGameId(aWorld, entry.ExtraEnchantId);
        w.Put(entry.ExtraEnchantCharge);
        w.Put<uint8_t>(entry.EnchantData.IsWeapon);
        w.Put(static_cast<uint32_t>(entry.EnchantData.Effects.size()));
        for (const auto& effect : entry.EnchantData.Effects)
        {
            w.Put(effect.Magnitude);
            w.Put(effect.Area);
            w.Put(effect.Duration);
            w.Put(effect.RawCost);
            w.PutGameId(aWorld, effect.EffectId);
        }
        w.Put(entry.ExtraHealth);
        w.PutGameId(aWorld, entry.ExtraPoisonId);
        w.Put(entry.ExtraPoisonCount);
        w.Put(entry.ExtraSoulLevel);
        const uint8_t cFlags = (entry.ExtraEnchantRemoveUnequip ? 1 : 0) | (entry.ExtraWorn ? 2 : 0) | (entry.ExtraWornLeft ? 4 : 0) | (entry.IsQuestItem ? 8 : 0);
        w.Put(cFlags);
        w.PutString(std::string(entry.CustomName.c_str(), entry.CustomName.size()));
        w.Put(static_cast<uint32_t>(entry.PoisonEffects.size()));
        for (const auto& effect : entry.PoisonEffects)
        {
            w.Put(effect.Magnitude);
            w.Put(effect.Area);
            w.Put(effect.Duration);
            w.Put(effect.RawCost);
            w.PutGameId(aWorld, effect.EffectId);
        }
    }
    w.PutGameId(aWorld, cInventory.CurrentMagicEquipment.LeftHandSpell);
    w.PutGameId(aWorld, cInventory.CurrentMagicEquipment.RightHandSpell);
    w.PutGameId(aWorld, cInventory.CurrentMagicEquipment.Shout);

    // Where they are
    TESObjectCELL* pCell = pPlayer->parentCell;
    const bool cInterior = pCell && !pCell->worldspace;
    w.Put<uint8_t>(pCell ? 1 : 0);
    w.PutForm(cInterior ? pCell->formID : 0);
    w.PutForm(!cInterior && pCell && pCell->worldspace ? pCell->worldspace->formID : 0);
    w.Put(pPlayer->position.x);
    w.Put(pPlayer->position.y);
    w.Put(pPlayer->position.z);
    w.Put(pPlayer->rotation.z);

    // v2
    BGSTextureSet* pComplexion = Complexion(pPlayer);
    w.PutForm(pComplexion ? reinterpret_cast<TESForm*>(pComplexion)->formID : 0);

    // v3
    Vector<Data::Bounty> bounties;
    ForEachCrimeFaction([&](TESFaction* apFaction) {
        const int32_t cViolent = CallNative<int32_t>("Faction", "GetCrimeGoldViolent", 0, apFaction);
        const int32_t cNonViolent = CallNative<int32_t>("Faction", "GetCrimeGoldNonViolent", 0, apFaction);
        if (cViolent > 0 || cNonViolent > 0)
            bounties.push_back({apFaction->formID, cViolent, cNonViolent});
    });
    w.Put(static_cast<uint32_t>(bounties.size()));
    for (const auto& bounty : bounties)
    {
        w.PutForm(bounty.FactionId);
        w.Put(bounty.Violent);
        w.Put(bounty.NonViolent);
    }

    // v4
    w.Put(pPlayer->actorValueOwner.GetBaseValue(ActorValueInfo::kCarryWeight));
    w.PutForm(CharGenRace(pPlayer) ? reinterpret_cast<TESForm*>(CharGenRace(pPlayer))->formID : 0);
    Data favorites{};
    ListFavorites(pPlayer, favorites);
    w.Put(static_cast<uint32_t>(favorites.FavoriteItems.size()));
    for (const auto& item : favorites.FavoriteItems)
    {
        w.PutForm(item.FormId);
        w.Put(item.Hotkey);
        w.Put(item.Health);
        w.Put<uint8_t>(item.Enchanted);
    }
    w.Put(static_cast<uint32_t>(favorites.FavoriteMagic.size()));
    for (const auto& magic : favorites.FavoriteMagic)
    {
        w.PutForm(magic.FormId);
        w.Put(magic.Hotkey);
    }

    // v6
    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        const Actor* pFollower = CurrentFollower(slot);
        w.PutForm(pFollower && !pFollower->IsTemporary() ? pFollower->formID : 0);
    }

    // v8
    const OwnNature::State cNature = OwnNature::Capture();
    w.Put(cNature.VampireStatus);
    w.Put(cNature.LastFed);
    w.Put(cNature.TurnsOn);
    w.Put(static_cast<uint32_t>(cNature.Values.size()));
    for (const float cValue : cNature.Values)
        w.Put(cValue);
    w.Put<uint8_t>(cNature.IsCureRunning);
    w.Put<uint8_t>(cNature.IsCureCompleted);
    w.Put(cNature.CureStage);
    w.Put(static_cast<uint32_t>(cNature.CureDone.size()));
    for (const uint16_t cStage : cNature.CureDone)
        w.Put(cStage);
    w.Put(static_cast<uint32_t>(cNature.CureObjectives.size()));
    for (const auto& [index, state] : cNature.CureObjectives)
    {
        w.Put(index);
        w.Put(state);
    }

    return std::move(w.Out);
}

bool Parse(World& aWorld, const std::string& acBlob, Data& aOut) noexcept
{
    if (acBlob.size() < 8 || acBlob.compare(0, 4, "STRC") != 0)
        return false;

    Reader r{acBlob, 4};
    const uint32_t cVersion = r.Get<uint32_t>();
    if (cVersion < 1 || cVersion > kVersion)
    {
        spdlog::error("Shared world: character version {} isn't supported", cVersion);
        return false;
    }

    aOut.NpcChangeFlags = r.Get<uint32_t>();
    aOut.NpcBuffer = r.GetString();
    aOut.RaceId = r.GetForm();

    const uint32_t cTints = r.Get<uint32_t>();
    for (uint32_t i = 0; i < cTints && !r.Failed && i < 1024; ++i)
    {
        Tint tint{};
        tint.Name = r.GetString();
        tint.Alpha = r.Get<float>();
        tint.Color = r.Get<uint32_t>();
        tint.Type = r.Get<uint32_t>();
        aOut.Tints.push_back(std::move(tint));
    }

    aOut.Xp = r.Get<float>();
    aOut.XpThreshold = r.Get<float>();
    for (auto& skill : aOut.Skills)
    {
        skill.Level = r.Get<float>();
        skill.Xp = r.Get<float>();
        skill.Threshold = r.Get<float>();
        skill.Legendary = r.Get<uint32_t>();
    }

    const uint32_t cValues = r.Get<uint32_t>();
    for (uint32_t i = 0; i < cValues && !r.Failed && i < 256; ++i)
    {
        const uint32_t cActorValue = r.Get<uint32_t>();
        const float cValue = r.Get<float>();
        aOut.BaseValues.emplace_back(cActorValue, cValue);
    }
    aOut.DragonSouls = r.Get<float>();
    aOut.PerkPoints = r.Get<uint8_t>();

    for (Vector<uint32_t>* pList : {&aOut.Perks, &aOut.Spells, &aOut.Shouts})
    {
        const uint32_t cCount = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cCount && !r.Failed && i < 100000; ++i)
        {
            if (const uint32_t cId = r.GetForm())
                pList->push_back(cId);
        }
    }

    const uint32_t cEntries = r.Get<uint32_t>();
    for (uint32_t i = 0; i < cEntries && !r.Failed && i < 100000; ++i)
    {
        Inventory::Entry entry{};
        entry.BaseId = r.GetGameId(aWorld);
        entry.Count = r.Get<int32_t>();
        entry.ExtraCharge = r.Get<float>();
        entry.ExtraEnchantId = r.GetGameId(aWorld);
        entry.ExtraEnchantCharge = r.Get<uint16_t>();
        entry.EnchantData.IsWeapon = r.Get<uint8_t>() != 0;
        const uint32_t cEffects = r.Get<uint32_t>();
        for (uint32_t e = 0; e < cEffects && !r.Failed && e < 64; ++e)
        {
            Inventory::EffectItem effect{};
            effect.Magnitude = r.Get<float>();
            effect.Area = r.Get<int32_t>();
            effect.Duration = r.Get<int32_t>();
            effect.RawCost = r.Get<float>();
            effect.EffectId = r.GetGameId(aWorld);
            entry.EnchantData.Effects.push_back(effect);
        }
        entry.ExtraHealth = r.Get<float>();
        entry.ExtraPoisonId = r.GetGameId(aWorld);
        entry.ExtraPoisonCount = r.Get<uint32_t>();
        entry.ExtraSoulLevel = r.Get<int32_t>();
        const uint8_t cFlags = r.Get<uint8_t>();
        entry.ExtraEnchantRemoveUnequip = (cFlags & 1) != 0;
        entry.ExtraWorn = (cFlags & 2) != 0;
        entry.ExtraWornLeft = (cFlags & 4) != 0;
        entry.IsQuestItem = (cFlags & 8) != 0;
        if (cVersion >= 5)
            entry.CustomName = r.GetString().c_str();
        if (cVersion >= 7)
        {
            const uint32_t cPoisonEffects = r.Get<uint32_t>();
            for (uint32_t e = 0; e < cPoisonEffects && !r.Failed && e < 64; ++e)
            {
                Inventory::EffectItem effect{};
                effect.Magnitude = r.Get<float>();
                effect.Area = r.Get<int32_t>();
                effect.Duration = r.Get<int32_t>();
                effect.RawCost = r.Get<float>();
                effect.EffectId = r.GetGameId(aWorld);
                entry.PoisonEffects.push_back(effect);
            }
        }

        // Items from a plugin that's gone are dropped. Home-made potions and poisons, also those on a weapon, come with
        // their effects and get made again.
        if (!entry.BaseId || (entry.BaseId.ModId == 0xFFFFFFFF && entry.EnchantData.Effects.empty()))
            continue;
        if (entry.ExtraPoisonId.ModId == 0xFFFFFFFF && entry.PoisonEffects.empty())
        {
            entry.ExtraPoisonId = GameId{};
            entry.ExtraPoisonCount = 0;
        }
        aOut.Items.Entries.push_back(std::move(entry));
    }
    aOut.Items.CurrentMagicEquipment.LeftHandSpell = r.GetGameId(aWorld);
    aOut.Items.CurrentMagicEquipment.RightHandSpell = r.GetGameId(aWorld);
    aOut.Items.CurrentMagicEquipment.Shout = r.GetGameId(aWorld);

    aOut.HasPosition = r.Get<uint8_t>() != 0;
    aOut.CellId = r.GetForm();
    aOut.WorldSpaceId = r.GetForm();
    aOut.Position[0] = r.Get<float>();
    aOut.Position[1] = r.Get<float>();
    aOut.Position[2] = r.Get<float>();
    aOut.RotationZ = r.Get<float>();
    if (!aOut.CellId && !aOut.WorldSpaceId)
        aOut.HasPosition = false;

    if (cVersion >= 2)
        aOut.ComplexionId = r.GetForm();

    if (cVersion >= 3)
    {
        const uint32_t cBounties = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cBounties && !r.Failed && i < 1000; ++i)
        {
            Data::Bounty bounty{};
            bounty.FactionId = r.GetForm();
            bounty.Violent = r.Get<int32_t>();
            bounty.NonViolent = r.Get<int32_t>();
            if (bounty.FactionId)
                aOut.Bounties.push_back(bounty);
        }
    }

    if (cVersion >= 4)
    {
        aOut.CarryWeight = r.Get<float>();
        aOut.CharGenRaceId = r.GetForm();
        const uint32_t cItems = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cItems && !r.Failed && i < 1000; ++i)
        {
            Data::FavoriteItem item{};
            item.FormId = r.GetForm();
            item.Hotkey = r.Get<int8_t>();
            item.Health = r.Get<float>();
            item.Enchanted = r.Get<uint8_t>() != 0;
            if (item.FormId)
                aOut.FavoriteItems.push_back(item);
        }
        const uint32_t cMagic = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cMagic && !r.Failed && i < 1000; ++i)
        {
            Data::FavoriteSpell magic{};
            magic.FormId = r.GetForm();
            magic.Hotkey = r.Get<int8_t>();
            if (magic.FormId)
                aOut.FavoriteMagic.push_back(magic);
        }
        aOut.HasFavorites = !r.Failed;
    }

    if (cVersion >= 6)
    {
        for (uint32_t& follower : aOut.Followers)
            follower = r.GetForm();
    }

    if (cVersion >= 8)
    {
        aOut.Nature.IsKnown = true;
        aOut.Nature.VampireStatus = r.Get<int32_t>();
        aOut.Nature.LastFed = r.Get<float>();
        aOut.Nature.TurnsOn = r.Get<float>();
        const uint32_t cNatureValues = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cNatureValues && !r.Failed && i < 256; ++i)
            aOut.Nature.Values.push_back(r.Get<float>());
        aOut.Nature.IsCureRunning = r.Get<uint8_t>() != 0;
        aOut.Nature.IsCureCompleted = r.Get<uint8_t>() != 0;
        aOut.Nature.CureStage = r.Get<uint16_t>();
        const uint32_t cCureDone = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cCureDone && !r.Failed && i < 256; ++i)
            aOut.Nature.CureDone.push_back(r.Get<uint16_t>());
        const uint32_t cCureObjectives = r.Get<uint32_t>();
        for (uint32_t i = 0; i < cCureObjectives && !r.Failed && i < 256; ++i)
        {
            const uint16_t cIndex = r.Get<uint16_t>();
            aOut.Nature.CureObjectives.push_back({cIndex, r.Get<uint8_t>()});
        }
    }

    if (r.Failed)
    {
        spdlog::error("Shared world: the stored character is cut short or damaged");
        return false;
    }
    return true;
}

bool ApplyRace(World& aWorld, const Data& acData) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESRace* pRace = Cast<TESRace>(TESForm::GetById(acData.RaceId));
    if (!pPlayer || !pRace)
        return false;

    // Like the race menu: the race the character is made as first, then the switch. For a vampire the first one is what
    // they were before.
    TESRace* pMadeAs = acData.CharGenRaceId ? Cast<TESRace>(TESForm::GetById(acData.CharGenRaceId)) : nullptr;
    if (!pMadeAs)
        pMadeAs = pRace;
    const bool cCharGenChanged = CharGenRace(pPlayer) != pMadeAs;
    CharGenRace(pPlayer) = pMadeAs;
    if (pRace == pPlayer->race)
        return cCharGenChanged;

    spdlog::info("Shared world: switching race to {:X}", pRace->formID);
    CallNativeVoid("Actor", "SetRace", static_cast<Actor*>(pPlayer), pRace);
    return true;
}

void RebuildBody() noexcept
{
    if (PlayerCharacter* pPlayer = PlayerCharacter::Get())
        pPlayer->QueueUpdate();
}

bool ApplyAppearance(World& aWorld, const Data& acData) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESNPC* pNpc = pPlayer ? Cast<TESNPC>(pPlayer->baseForm) : nullptr;
    if (!pNpc)
        return false;

    // Did the world come with someone who looks different? Then the head has to be rebuilt by a reload.
    std::string currentNpc;
    SerializeNpc(pNpc, acData.NpcChangeFlags, currentNpc);
    bool changed = currentNpc != acData.NpcBuffer;
    BGSTextureSet* pCurrentComplexion = Complexion(pPlayer);
    if (acData.ComplexionId && (!pCurrentComplexion || reinterpret_cast<TESForm*>(pCurrentComplexion)->formID != acData.ComplexionId))
        changed = true;
    const GameArray<TintMask*>& currentTints = pPlayer->baseTints;
    if (currentTints.length != acData.Tints.size())
        changed = true;
    for (uint32_t i = 0; !changed && i < currentTints.length; ++i)
    {
        const TintMask* pMask = currentTints.data[i];
        const Tint& wanted = acData.Tints[i];
        if (!pMask || pMask->color != wanted.Color || pMask->alpha != wanted.Alpha || pMask->type != wanted.Type ||
            !pMask->texture || wanted.Name != (pMask->texture->name.AsAscii() ? pMask->texture->name.AsAscii() : ""))
            changed = true;
    }
    if (!changed)
    {
        spdlog::info("Shared world: the world's character already looks like this one");
        return false;
    }

    if (acData.ComplexionId)
    {
        if (TESForm* pComplexion = TESForm::GetById(acData.ComplexionId))
            Complexion(pPlayer) = reinterpret_cast<BGSTextureSet*>(pComplexion);
    }

    if (!acData.NpcBuffer.empty())
    {
        // The face itself: head parts, hair colour, skin, sliders, sex. Without this only the race changed and
        // the reload rebuilt the world's old head on the new race.
        pNpc->Deserialize(String(acData.NpcBuffer.data(), acData.NpcBuffer.size()), acData.NpcChangeFlags);
        pNpc->MarkChanged(acData.NpcChangeFlags);
        std::string appliedNpc;
        SerializeNpc(pNpc, acData.NpcChangeFlags, appliedNpc);
        spdlog::info("Shared world: face applied, {} head parts, matches the character: {}", pNpc->headpartsCount,
                     appliedNpc == acData.NpcBuffer);
    }

    SetPlayerTints(pPlayer, acData.Tints);

    spdlog::info("Shared world: rebuilding the player's body");
    pPlayer->QueueUpdate();
    return true;
}

void ApplyState(World& aWorld, const Data& acData) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    // The face tint texture, in case the rebuilt head didn't pick the new tints up
    if (!acData.Tints.empty())
    {
        FaceGenComponent faceGen{};
        faceGen.FaceTints = ToNetTints(acData.Tints);
        FaceGenSystem::Update(aWorld, pPlayer, faceGen);
    }

    Skills* pSkills = *pPlayer->pSkills;
    pSkills->xp = acData.Xp;
    pSkills->levelThreshold = acData.XpThreshold;
    for (uint32_t i = 0; i < 18; ++i)
    {
        pSkills->skills[i].level = acData.Skills[i].Level;
        pSkills->skills[i].xp = acData.Skills[i].Xp;
        pSkills->skills[i].levelThreshold = acData.Skills[i].Threshold;
        pSkills->legendaryLevels[i] = acData.Skills[i].Legendary;
    }
    for (const auto& [actorValue, value] : acData.BaseValues)
    {
        if (actorValue >= ActorValueInfo::kOneHanded && actorValue <= ActorValueInfo::kStamina)
            pPlayer->actorValueOwner.SetBaseValue(actorValue, value);
    }
    // Stamina picked at a level-up adds 5 to it. Older characters don't have it written down, but their stamina tells.
    float carryWeight = acData.CarryWeight;
    if (carryWeight <= 0.f)
    {
        carryWeight = 300.f;
        for (const auto& [actorValue, value] : acData.BaseValues)
        {
            if (actorValue == ActorValueInfo::kStamina && pPlayer->race)
                carryWeight += std::max(0.f, (value - RaceStarting(pPlayer->race, 2) - 50.f) / 2.f);
        }
    }
    pPlayer->actorValueOwner.SetBaseValue(ActorValueInfo::kCarryWeight, carryWeight);
    pPlayer->actorValueOwner.ModValue(ActorValueInfo::kDragonSouls, acData.DragonSouls - pPlayer->GetActorValue(ActorValueInfo::kDragonSouls));
    PerkPoints(pPlayer) = acData.PerkPoints;

    Actor* pActor = pPlayer;
    SyncForms(
        kFormTypePerk, acData.Perks, [pActor](TESForm* apForm) { return pActor->GetPerkRank(apForm->formID) != 0; },
        [pActor](TESForm* apForm) { CallNativeVoid("Actor", "AddPerk", pActor, apForm); },
        [pActor](TESForm* apForm) { CallNativeVoid("Actor", "RemovePerk", pActor, apForm); }, "perks");
    SyncForms(
        kFormTypeSpell, acData.Spells, [pActor](TESForm* apForm) { return HasSpellOrShout(pActor, apForm); },
        [pActor](TESForm* apForm) { CallNative<bool>("Actor", "AddSpell", false, pActor, apForm, false); },
        [pActor](TESForm* apForm) { CallNative<bool>("Actor", "RemoveSpell", false, pActor, apForm); }, "spells");
    SyncForms(
        kFormTypeShout, acData.Shouts, [pActor](TESForm* apForm) { return HasSpellOrShout(pActor, apForm); },
        [pActor](TESForm* apForm) { CallNative<bool>("Actor", "AddShout", false, pActor, apForm); },
        [pActor](TESForm* apForm) { CallNative<bool>("Actor", "RemoveShout", false, pActor, apForm); }, "shouts");

    spdlog::info("Shared world: setting {} inventory entries", acData.Items.Entries.size());
    ApplyInventory(pPlayer, acData.Items);
    if (acData.HasFavorites)
        ApplyFavorites(pPlayer, acData);

    ApplyBounties(acData);
    OwnNature::Apply(acData.Nature, [&acData](uint32_t aId) { return std::find(acData.Spells.begin(), acData.Spells.end(), aId) != acData.Spells.end(); });

    // Full health, magicka and stamina
    for (uint32_t actorValue : {ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina})
        pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, actorValue, pPlayer->GetActorPermanentValue(actorValue));
}

void ApplyBounties(const Data& acData) noexcept
{
    uint32_t cleared = 0;
    ForEachCrimeFaction([&](TESFaction* apFaction) {
        const auto it = std::find_if(acData.Bounties.begin(), acData.Bounties.end(), [&](const Data::Bounty& acBounty) { return acBounty.FactionId == apFaction->formID; });
        const int32_t cViolent = it != acData.Bounties.end() ? it->Violent : 0;
        const int32_t cNonViolent = it != acData.Bounties.end() ? it->NonViolent : 0;
        const int32_t cOldViolent = CallNative<int32_t>("Faction", "GetCrimeGoldViolent", 0, apFaction);
        const int32_t cOldNonViolent = CallNative<int32_t>("Faction", "GetCrimeGoldNonViolent", 0, apFaction);
        if (cOldViolent == cViolent && cOldNonViolent == cNonViolent)
            return;
        CallNativeVoid("Faction", "SetCrimeGoldViolent", apFaction, cViolent);
        CallNativeVoid("Faction", "SetCrimeGold", apFaction, cNonViolent);
        ++cleared;
        spdlog::info("Shared world: bounty with {:X} set to {} + {} (the world had {} + {})", apFaction->formID, cNonViolent, cViolent, cOldNonViolent, cOldViolent);
    });
    spdlog::info("Shared world: this player's own bounties are on ({} holds, {} changed)", acData.Bounties.size(), cleared);
}

// Being hired comes with a hunting bow and arrows, once. Not again at every login.
constexpr uint32_t kFollowerGifts[2] = {0x10E2DD, 0x10E2DE};
struct RepeatedGift
{
    uint32_t FollowerId{};
    Vector<std::pair<uint32_t, int64_t>> Had;
    std::chrono::steady_clock::time_point At{};
};
static RepeatedGift s_repeatedGift;

void TakeBackGifts() noexcept
{
    if (!s_repeatedGift.FollowerId || std::chrono::steady_clock::now() - s_repeatedGift.At < 3s)
        return;
    Actor* pFollower = Cast<Actor>(TESForm::GetById(s_repeatedGift.FollowerId));
    s_repeatedGift.FollowerId = 0;
    if (!pFollower)
        return;
    for (const auto& [formId, had] : s_repeatedGift.Had)
    {
        Inventory::Entry item{};
        TESForm* pForm = TESForm::GetById(formId);
        if (!pForm || !had || !World::Get().GetModSystem().GetServerModId(formId, item.BaseId))
            continue;
        item.Count = static_cast<int32_t>(had - pFollower->GetItemCountInInventory(pForm));
        spdlog::info("Shared world: follower had {} of {:X} before, {} now", had, formId, pFollower->GetItemCountInInventory(pForm));
        if (item.Count < 0)
            pFollower->AddOrRemoveItem(item);
    }
}

// The way the game's own follower script hires and dismisses, without the goodbye message
void ApplyFollowers(const Data& acData) noexcept
{
    for (uint32_t slot = 0; slot < 2; ++slot)
    {
        TESForm* pAlias = FollowerAlias(slot);
        auto* pCount = reinterpret_cast<TESGlobal*>(TESForm::GetById(kFollowerCounts[slot]));
        TESForm* pDismissed = TESForm::GetById(kDismissedFaction);
        TESForm* pHireling = TESForm::GetById(kHirelingFaction);
        if (!pAlias || !pCount || !pDismissed || !pHireling)
            continue;

        Actor* pCurrent = CurrentFollower(slot);
        Actor* pOwn = Cast<Actor>(TESForm::GetById(acData.Followers[slot]));
        if (pOwn && pOwn->IsDead())
            pOwn = nullptr;
        if (pCurrent != pOwn)
        {
            if (pCurrent)
            {
                CallNativeVoid("ReferenceAlias", "Clear", pAlias);
                pCurrent->SetPlayerTeammate(false);
                if (slot == 0)
                {
                    pCurrent->SetFactionRank(Cast<TESFaction>(pDismissed), 0);
                    CallNativeVoid("Actor", "RemoveFromFaction", pCurrent, pHireling);
                }
                CallNativeVoid("Actor", "EvaluatePackage", pCurrent);
                spdlog::info("Shared world: {:X} follows another player, not this one", pCurrent->formID);
            }
            if (pOwn)
            {
                if (slot == 0)
                {
                    s_repeatedGift = {pOwn->formID, {}, std::chrono::steady_clock::now()};
                    for (const uint32_t cGift : kFollowerGifts)
                    {
                        if (TESForm* pForm = TESForm::GetById(cGift))
                            s_repeatedGift.Had.push_back({cGift, pOwn->GetItemCountInInventory(pForm)});
                    }
                    // And a fresh suit of what they usually wear
                    if (const auto* pNpc = Cast<TESNPC>(pOwn->baseForm); pNpc && pNpc->defaultOutfit)
                    {
                        for (uint32_t i = 0; i < pNpc->defaultOutfit->outfitItems.length; ++i)
                        {
                            TESForm* pForm = pNpc->defaultOutfit->outfitItems.data[i];
                            if (pForm && pForm->formType == FormType::Armor)
                                s_repeatedGift.Had.push_back({pForm->formID, pOwn->GetItemCountInInventory(pForm)});
                        }
                    }
                }
                CallNativeVoid("Actor", "RemoveFromFaction", pOwn, pDismissed);
                pOwn->SetPlayerTeammate(true);
                CallNativeVoid("ReferenceAlias", "ForceRefTo", pAlias, static_cast<TESObjectREFR*>(pOwn));
                CallNativeVoid("Actor", "EvaluatePackage", pOwn);
                spdlog::info("Shared world: {:X} follows this player", pOwn->formID);
            }
        }
        pCount->f = pOwn ? 1.f : 0.f;
    }
}

void Reconsider(Actor* apActor) noexcept
{
    CallNativeVoid("Actor", "EvaluatePackage", apActor);
}

uint32_t GetFollower(uint32_t aSlot) noexcept
{
    const Actor* pFollower = CurrentFollower(aSlot);
    return pFollower && !pFollower->IsTemporary() && !pFollower->IsDead() ? pFollower->formID : 0;
}

void ApplyPosition(World& aWorld, const Data& acData) noexcept
{
    ApplyFollowers(acData);
    if (!acData.HasPosition)
        return;
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;

    NiPoint3 cPosition;
    cPosition.x = acData.Position[0];
    cPosition.y = acData.Position[1];
    cPosition.z = acData.Position[2];
    TESObjectCELL* pCell = ResolveCell(acData.CellId, acData.WorldSpaceId, cPosition);
    if (!pCell)
    {
        spdlog::warn("Shared world: the character's last place doesn't exist any more, staying here");
        return;
    }
    pPlayer->rotation.z = acData.RotationZ;
    pPlayer->MoveTo(pCell, cPosition);

    // Followers come along, unless they were told to wait
    for (const uint32_t followerId : acData.Followers)
    {
        Actor* pFollower = Cast<Actor>(TESForm::GetById(followerId));
        if (!pFollower || pFollower->IsDead() || pFollower->IsDisabled() || pFollower->actorValueOwner.GetValue(kWaitingForPlayer) > 0.f)
            continue;
        const float cX = pFollower->position.x - cPosition.x, cY = pFollower->position.y - cPosition.y;
        const bool cSameWorld = pFollower->parentCell && (pFollower->parentCell == pCell || (pCell->worldspace && pFollower->GetWorldSpace() == pCell->worldspace));
        if (!cSameWorld || cX * cX + cY * cY > 3000.f * 3000.f)
            pFollower->MoveTo(pCell, cPosition);
    }
}

// The world comes with the character of whoever sent it last. A new player starts like in a new game: a Nord nobody has
// touched yet. The race menu looks at the face sliders when it opens: only while they were never moved does it lay the
// race's first face, its tints and its hair on the player (1.7.104: 0x9686BD, the same call as after picking another race).
// The rest is what the menu itself does when a race is picked (0x9694C0). The body needs a moment afterwards.
void StartWithNewFace() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESNPC* pNpc = pPlayer ? Cast<TESNPC>(pPlayer->baseForm) : nullptr;
    if (!pNpc)
        return;

    using TNpcCall = void(TESNPC*);
    // A list of the game: whose heap it's on, the pointers, room, how many. With room enough the game never makes it grow.
    struct HeadPartList
    {
        void* pHeap{};
        BGSHeadPart** ppParts{};
        uint32_t Room{};
        uint32_t Pad{};
        uint32_t Count{};
        uint32_t Pad2{};
    };
    static_assert(offsetof(HeadPartList, Count) == 0x18);
    using THeadParts = void(TESNPC*, HeadPartList*);
    POINTER_SKYRIMSE(TNpcCall, s_forgetSliders, 24686);
    POINTER_SKYRIMSE(TNpcCall, s_forgetHeadParts, 24744);
    POINTER_SKYRIMSE(THeadParts, s_getHeadPartsOfRace, 24730);
    POINTER_SKYRIMSE(THeadParts, s_setHeadParts, 24749);

    const uint32_t cOldRace = pPlayer->race ? pPlayer->race->formID : 0;
    const uint32_t cOldParts = pNpc->headpartsCount;
    s_forgetHeadParts.Get()(pNpc);

    constexpr uint32_t cNord = 0x13746;
    if (TESRace* pNord = Cast<TESRace>(TESForm::GetById(cNord)))
    {
        CharGenRace(pPlayer) = pNord;
        if (pPlayer->race != pNord)
            CallNativeVoid("Actor", "SetRace", static_cast<Actor*>(pPlayer), pNord);
    }

    BGSHeadPart* parts[128]{};
    HeadPartList list{};
    list.ppParts = parts;
    list.Room = 128;
    s_forgetHeadParts.Get()(pNpc);
    s_getHeadPartsOfRace.Get()(pNpc, &list);
    s_setHeadParts.Get()(pNpc, &list);
    s_forgetSliders.Get()(pNpc);
    Complexion(pPlayer) = nullptr;
    pNpc->MarkChanged(kChangeFace);

    spdlog::info("Shared world: a new face for the new character (race {:X} to {:X}, {} head parts to {})", cOldRace,
                 pPlayer->race ? pPlayer->race->formID : 0, cOldParts, pNpc->headpartsCount);
    pPlayer->QueueUpdate();
}

// What new players start with
constexpr const char* kFlutedPlugin = "TogetherFlutedArmor.esp";
constexpr const char* kMetalsPlugin = "TogetherMetals.esp";
constexpr uint32_t kIronHelm = 0x824, kIronBody = 0x825, kIronGauntlets = 0x826, kIronGreaves = 0x827;
constexpr uint32_t kIronScimitar = 0x811, kIronKiteshield = 0x821;

static uint32_t StartGear(const char* acpPlugin, uint32_t aId) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(acpPlugin);
    return pMod && pMod->IsLoaded() ? pMod->GetFormId(aId) : 0;
}

void PutOnStartHelm() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const uint32_t cHelm = StartGear(kFlutedPlugin, kIronHelm);
    TESForm* pHelm = pPlayer && cHelm ? TESForm::GetById(cHelm) : nullptr;
    if (pHelm)
        EquipManager::Get()->Equip(pPlayer, pHelm, nullptr, 1, nullptr, false, true, false, false);
}

void ResetForNewCharacter(World& aWorld) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESNPC* pNpc = pPlayer ? Cast<TESNPC>(pPlayer->baseForm) : nullptr;
    if (!pNpc)
        return;

    pNpc->actorData.level = 1;
    pNpc->MarkChanged(kChangeBaseData);

    Data fresh{};
    fresh.Xp = 0.f;
    fresh.XpThreshold = kXpLevelUpBase + kXpLevelUpMult * 1.f;
    // Flames and Healing, like a new game (racial powers come with the race); no perks, shouts or dragon souls
    for (uint32_t spellId : {0x00012FCDu, 0x00012FCCu})
        fresh.Spells.push_back(spellId);
    // Iron fluted armor, the iron scimitar and kiteshield worn, a hunting bow with iron arrows in the bag. The helmet goes on
    // after the race menu (PutOnStartHelm), or nobody sees the face they're making.
    const auto cGive = [&](uint32_t aFormId, int32_t aCount, bool aWorn)
    {
        Inventory::Entry entry{};
        if (!aFormId || !TESForm::GetById(aFormId) || !aWorld.GetModSystem().GetServerModId(aFormId, entry.BaseId))
            return false;
        entry.Count = aCount;
        entry.ExtraWorn = aWorn;
        fresh.Items.Entries.push_back(std::move(entry));
        return true;
    };
    if (cGive(StartGear(kFlutedPlugin, kIronBody), 1, true))
    {
        cGive(StartGear(kFlutedPlugin, kIronGauntlets), 1, true);
        cGive(StartGear(kFlutedPlugin, kIronGreaves), 1, true);
        cGive(StartGear(kFlutedPlugin, kIronHelm), 1, false);
    }
    else // the armor's plugin is missing: prisoner's rags and shoes
        for (uint32_t itemId : {0x0003C9FEu, 0x0003CA00u})
            cGive(itemId, 1, true);
    if (!cGive(StartGear(kMetalsPlugin, kIronScimitar), 1, true))
        cGive(0x00012EB7, 1, true); // Iron Sword
    cGive(StartGear(kMetalsPlugin, kIronKiteshield), 1, true);
    cGive(0x00013985, 1, false);  // Hunting Bow
    cGive(0x0001397D, 60, false); // Iron Arrow
    fresh.Nature = OwnNature::MakeNone();
    ApplyState(aWorld, fresh);
    ApplyFollowers(fresh);
    FinishNewCharacter(aWorld);
}

void OpenRaceMenu() noexcept
{
    // What Papyrus Game.ShowRaceMenu() runs (its native just jumps here): queues the race menu to open.
    // 1.7.104: 0x14096A770, takes no arguments.
    using TShowRaceMenu = void();
    POINTER_SKYRIMSE(TShowRaceMenu, s_showRaceMenu, 52366);
    s_showRaceMenu.Get()();
}

void FinishNewCharacter(World& aWorld) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->race)
        return;

    TESRace* pRace = pPlayer->race;
    Skills* pSkills = *pPlayer->pSkills;
    for (uint32_t i = 0; i < 18; ++i)
    {
        const uint32_t cActorValue = ActorValueInfo::kOneHanded + i;
        const float cLevel = 15.f + RaceSkillBonus(pRace, cActorValue);
        pPlayer->actorValueOwner.SetBaseValue(cActorValue, cLevel);
        pSkills->skills[i].level = 0.f;
        pSkills->skills[i].xp = 0.f;
        pSkills->skills[i].levelThreshold = SkillThreshold(cActorValue, cLevel);
        pSkills->legendaryLevels[i] = 0;
    }
    pSkills->xp = 0.f;
    pSkills->levelThreshold = kXpLevelUpBase + kXpLevelUpMult * 1.f;
    pPlayer->actorValueOwner.SetBaseValue(ActorValueInfo::kCarryWeight, 300.f);

    for (int i = 0; i < 3; ++i)
    {
        const uint32_t cActorValue = ActorValueInfo::kHealth + i;
        pPlayer->actorValueOwner.SetBaseValue(cActorValue, RaceStarting(pRace, i) + 50.f);
        pPlayer->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, cActorValue, pPlayer->GetActorPermanentValue(cActorValue));
    }
}
// ---- Quest rewards ---------------------------------------------------------------------------------------------

namespace
{
// SpellItem data at 0xC0: cost override, flags, then the spell type (MagicSystem::SpellType)
uint32_t SpellType(const SpellItem* apSpell) noexcept
{
    return apSpell->unk6C[2];
}
} // namespace

void ListGivenSpells(Vector<uint32_t>& aOut) noexcept
{
    aOut.clear();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    auto& spells = pPlayer->addedSpells;
    for (uint32_t i = 0; i < spells.size; ++i)
    {
        TESForm* pForm = reinterpret_cast<TESForm*>(spells.Get(i));
        if (!pForm || static_cast<uint32_t>(pForm->formType) != kFormTypeSpell || OwnNature::IsOwnPower(pForm->formID))
            continue;
        const SpellItem* pSpell = reinterpret_cast<const SpellItem*>(pForm);
        // Spells, powers, lesser powers and abilities. Not diseases, poisons and the like.
        const uint32_t cType = SpellType(pSpell);
        if (cType == 0 || cType == 2 || cType == 3 || cType == 4)
            aOut.push_back(pForm->formID);
    }
}

void ListShouts(Vector<uint32_t>& aOut) noexcept
{
    aOut.clear();
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return;
    auto& shouts = FormsOfType(kFormTypeShout);
    for (uint32_t i = 0; i < shouts.length; ++i)
    {
        if (shouts.data[i] && !OwnNature::IsOwnPower(shouts.data[i]->formID) && HasSpellOrShout(pPlayer, shouts.data[i]))
            aOut.push_back(shouts.data[i]->formID);
    }
}

bool IsQuestItem(World& aWorld, uint32_t aFormId) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    GameId id{};
    if (!pPlayer || !aWorld.GetModSystem().GetServerModId(aFormId, id))
        return false;
    const Inventory cInventory = pPlayer->GetActorInventory();
    for (const auto& entry : cInventory.Entries)
    {
        if (entry.BaseId == id && entry.IsQuestItem)
            return true;
    }
    return false;
}

void ListQuestItems(Vector<QuestItem>& aOut) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    ExtraContainerChanges::Data* pChanges = pPlayer ? pPlayer->GetContainerChanges() : nullptr;
    if (!pChanges || !pChanges->entries)
        return;

    auto& quests = FormsOfType(kFormTypeQuest);
    for (ExtraContainerChanges::Entry* pEntry : *pChanges->entries)
    {
        if (!pEntry || !pEntry->form || !pEntry->dataList || pEntry->count <= 0)
            continue;
        for (ExtraDataList* pList : *pEntry->dataList)
        {
            if (!pList || !pList->HasQuestObjectAlias())
                continue;

            auto* pArray = static_cast<ExtraAliasInstanceArray*>(pList->GetByType(ExtraDataType::AliasInstanceArray));
            if (!pArray)
            {
                auto* pHandle = static_cast<ExtraReferenceHandle*>(pList->GetByType(ExtraDataType::ReferenceHandle));
                TESObjectREFR* pReference = pHandle ? TESObjectREFR::GetByHandle(pHandle->handle) : nullptr;
                if (pReference)
                    pArray = static_cast<ExtraAliasInstanceArray*>(pReference->extraData.GetByType(ExtraDataType::AliasInstanceArray));
            }
            if (!pArray)
                continue;

            pArray->lock.LockForRead();
            for (uint32_t i = 0; i < pArray->aliases.length; ++i)
            {
                const auto* pInstance = pArray->aliases.data[i];
                if (!pInstance || !pInstance->pAlias || !(pInstance->pAlias->flags & BGSBaseAlias::kQuestObject))
                    continue;
                // Only a quest the game's own list has
                for (uint32_t j = 0; j < quests.length; ++j)
                {
                    if (reinterpret_cast<void*>(quests.data[j]) == reinterpret_cast<void*>(pInstance->pQuest) && quests.data[j])
                    {
                        aOut.push_back({quests.data[j]->formID, pInstance->pAlias->aliasId, pEntry->form->formID});
                        break;
                    }
                }
            }
            pArray->lock.UnlockRead();
        }
    }
}

int32_t CountItem(uint32_t aFormId) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return 0;
    int32_t count = 0;
    const Inventory cInventory = pPlayer->GetInventory([aFormId](TESForm& aForm) { return aForm.formID == aFormId; });
    for (const auto& entry : cInventory.Entries)
        count += entry.Count;
    return count;
}

struct Unlearning
{
    uint32_t Form{};
    int Tries{};
    std::chrono::steady_clock::time_point Next{};
};
static std::vector<Unlearning> s_unlearning;
static std::mutex s_unlearningLock; // the main thread puts them back

void UpdateUnlearning() noexcept
{
    if (!CanCapture())
        return;
    const auto cNow = std::chrono::steady_clock::now();
    std::vector<Unlearning> due;
    {
        std::lock_guard _(s_unlearningLock);
        std::erase_if(s_unlearning, [&](const Unlearning& acOne) { return acOne.Next <= cNow && (due.push_back(acOne), true); });
    }
    for (auto& one : due)
    {
        ++one.Tries;
        one.Next = cNow + std::chrono::seconds(1);
        // Taking a spell away that is in a hand or being cast isn't safe next to the game's own update of the player
        QueueMainLoopTask(
            [one]()
            {
                Actor* pPlayer = PlayerCharacter::Get();
                TESForm* pForm = TESForm::GetById(one.Form);
                if (!pPlayer || !pForm)
                    return;
                bool isHeld = false;
                for (int32_t hand : {0, 1})
                {
                    if (CallNative<TESForm*>("Actor", "GetEquippedSpell", nullptr, pPlayer, hand) != pForm)
                        continue;
                    if (!isHeld)
                        CallNativeVoid("ObjectReference", "InterruptCast", static_cast<TESObjectREFR*>(pPlayer));
                    isHeld = true;
                    CallNativeVoid("Actor", "UnequipSpell", pPlayer, pForm, hand);
                }
                // The hand has to be free of it for a second before the spell itself goes
                if (isHeld && one.Tries < 10)
                {
                    spdlog::info("Shared world: {:X} is still in a hand, it goes in a moment", one.Form);
                    std::lock_guard _(s_unlearningLock);
                    s_unlearning.push_back(one);
                    return;
                }
                CallNative<bool>("Actor", "RemoveSpell", false, pPlayer, pForm);
            });
    }
}

bool GiveReward(uint8_t aKind, uint32_t aFormId, int32_t aCount) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pForm = TESForm::GetById(aFormId);
    if (!pPlayer || !pForm)
        return false;
    if (OwnNature::IsOwnPower(aFormId)) // from before these stayed with their owner
    {
        spdlog::info("Shared world: {:X} is what a vampire or werewolf can do, not a reward", aFormId);
        return true;
    }

    switch (aKind)
    {
    case 0: // an item or gold, with the usual "added" message
    case 3: // a quest item: an ordinary copy, only the finder's own is tied to the quest
        CallNativeVoid("ObjectReference", "AddItem", static_cast<TESObjectREFR*>(pPlayer), pForm, std::max(1, aCount), false);
        return true;
    case 1:
        if (HasSpellOrShout(pPlayer, pForm))
            return true;
        return CallNative<bool>("Actor", "AddSpell", false, static_cast<Actor*>(pPlayer), pForm, true);
    case 2:
        if (HasSpellOrShout(pPlayer, pForm))
            return true;
        CallNative<bool>("Actor", "AddShout", false, static_cast<Actor*>(pPlayer), pForm);
        return true;
    case 4: // QuestReward::kUnlearn, the Dragonborn takes it out of their head
    {
        std::lock_guard _(s_unlearningLock);
        s_unlearning.push_back({aFormId, 0, {}});
        return true;
    }
    case 5: // QuestReward::kTakeBack, and what is his out of their bag
        CallNativeVoid("ObjectReference", "RemoveItem", static_cast<TESObjectREFR*>(pPlayer), pForm, std::max(1, aCount), true, static_cast<TESObjectREFR*>(nullptr));
        return true;
    case 7: // QuestReward::kFine, a piece of theirs with its smithing still on it
    {
        Inventory::Entry piece{};
        if (!World::Get().GetModSystem().GetServerModId(aFormId, piece.BaseId))
            return false;
        piece.Count = 1;
        piece.ExtraHealth = static_cast<float>(std::clamp(aCount, 101, 2000)) / 100.f;
        pPlayer->AddOrRemoveItem(piece);
        return true;
    }
    default: return false;
    }
}

std::string Imbue(uint32_t aFormId, const std::string& acHow) noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(aFormId));
    if (!pPlayer || !pObject || (pObject->formType != FormType::Armor && pObject->formType != FormType::Weapon))
        return {};
    const auto cSplit = [](const std::string& acText, char aBy)
    {
        std::vector<std::string> parts;
        std::istringstream in(acText);
        for (std::string part; std::getline(in, part, aBy);)
            parts.push_back(part);
        return parts;
    };
    const auto cBar = acHow.find('|');
    const std::string cWords = cBar == std::string::npos ? std::string() : acHow.substr(cBar + 1);
    const auto cPart = cSplit(acHow.substr(0, cBar), ';');
    if (cPart.size() < 4)
        return {};

    ModSystem& modSystem = World::Get().GetModSystem();
    Inventory::EnchantmentData enchantment{};
    enchantment.IsWeapon = pObject->formType == FormType::Weapon;
    if (enchantment.IsWeapon != (cPart[0] == "W"))
        return {};
    for (size_t i = 3; i < cPart.size() && enchantment.Effects.size() < 4; ++i)
    {
        const auto cValue = cSplit(cPart[i], ':');
        const uint32_t cEffect = cValue.size() == 5 ? static_cast<uint32_t>(std::strtoul(cValue[0].c_str(), nullptr, 16)) : 0;
        if (!cEffect || !Cast<EffectSetting>(TESForm::GetById(cEffect)))
            return {};
        Inventory::EffectItem effect{};
        effect.Magnitude = std::strtof(cValue[1].c_str(), nullptr);
        effect.Duration = std::atoi(cValue[2].c_str());
        effect.Area = std::atoi(cValue[3].c_str());
        effect.RawCost = std::strtof(cValue[4].c_str(), nullptr);
        modSystem.GetServerModId(cEffect, effect.EffectId);
        enchantment.Effects.push_back(effect);
    }

    // The best one of its kind that has nothing in it yet, the one they wear before the one in the bag
    const Inventory cInventory = pPlayer->GetInventory([aFormId](TESForm& aForm) { return aForm.formID == aFormId; });
    const Inventory::Entry* pBest = nullptr;
    for (const auto& entry : cInventory.Entries)
    {
        if (entry.Count <= 0 || entry.ExtraEnchantId || entry.IsQuestItem)
            continue;
        if (!pBest || entry.ExtraHealth > pBest->ExtraHealth || (entry.ExtraHealth == pBest->ExtraHealth && entry.IsWorn() && !pBest->IsWorn()))
            pBest = &entry;
    }
    if (!pBest)
        return "The Dragonborn wanted to enchant something for you, but you don't have it with you any more.";

    std::vector<std::pair<TESForm*, int32_t>> costs;
    TESBoundObject* pGem = nullptr;
    Inventory::Entry gem{};
    for (const auto& cOne : cSplit(cPart[2], ','))
    {
        const auto cColon = cOne.find(':');
        if (cColon == std::string::npos)
            continue;
        const uint32_t cForm = static_cast<uint32_t>(std::strtoul(cOne.c_str(), nullptr, 16));
        const int32_t cCount = std::max(1, std::atoi(cOne.c_str() + cColon + 1));
        TESForm* pCost = TESForm::GetById(cForm);
        if (pCost && cForm == 0x2E4FF && CountItem(cForm) < cCount) // a grand soul gem somebody filled in a fight is still an empty one, with a soul in it
        {
            const Inventory cGems = pPlayer->GetInventory([](TESForm& aForm) { return aForm.formID == 0x2E4FC; });
            const auto cFull = std::find_if(cGems.Entries.begin(), cGems.Entries.end(), [](const Inventory::Entry& acGem) { return acGem.Count > 0 && acGem.ExtraSoulLevel == 5; });
            if (cCount == 1 && cFull != cGems.Entries.end())
            {
                pGem = Cast<TESBoundObject>(TESForm::GetById(0x2E4FC));
                gem = *cFull;
                continue;
            }
        }
        if (!pCost || cForm == aFormId || CountItem(cForm) < cCount)
            return "The Dragonborn can't enchant it yet: you don't have with you what you agreed on.";
        costs.emplace_back(pCost, cCount);
    }

    Inventory::Entry piece = *pBest;
    piece.Count = 1;
    ExtraDataList* pExtra = piece.ContainsExtraData() ? pPlayer->FindExtraData(pObject, piece) : nullptr;
    if (piece.ContainsExtraData() && !pExtra)
        return {};
    for (const auto& [pCost, cCount] : costs)
        CallNativeVoid("ObjectReference", "RemoveItem", static_cast<TESObjectREFR*>(pPlayer), pCost, cCount, false, static_cast<TESObjectREFR*>(nullptr));
    if (pGem)
        pPlayer->RemoveItem(pGem, 1, ITEM_REMOVE_REASON::kRemove, pPlayer->FindExtraData(pGem, gem), nullptr);
    pPlayer->RemoveItem(pObject, 1, ITEM_REMOVE_REASON::kRemove, pExtra, nullptr);
    piece.ExtraEnchantId = GameId(0xFFFFFFFF, 1); // made here, out of what's in EnchantData
    piece.EnchantData = enchantment;
    if (enchantment.IsWeapon)
    {
        piece.ExtraEnchantCharge = static_cast<uint16_t>(std::clamp(std::atoi(cPart[1].c_str()), 1, 10000));
        piece.ExtraCharge = piece.ExtraEnchantCharge;
    }
    pPlayer->AddOrRemoveItem(piece);
    spdlog::info("Shared world: the Dragonborn enchanted {:X} ({})", aFormId, acHow);
    return cWords;
}

// The light that goes out of a slain dragon, this time out of the player
void ShowTaken() noexcept
{
    PlayerCharacter* pPlayer = PlayerCharacter::Get();
    TESForm* pShader = TESForm::GetById(0x91870);
    TESForm* pFlash = TESForm::GetById(0x280BE);
    if (pPlayer && pShader)
        CallNativeVoid("EffectShader", "Play", pShader, static_cast<TESObjectREFR*>(pPlayer), 6.f);
    if (pFlash)
        CallNativeVoid("ImageSpaceModifier", "Apply", pFlash, 1.f);
}

bool IsMenuOpen(const char* acpName) noexcept
{
    UI* pUI = UI::Get();
    return pUI && pUI->GetMenuOpen(BSFixedString(acpName));
}
} // namespace SharedCharacter
