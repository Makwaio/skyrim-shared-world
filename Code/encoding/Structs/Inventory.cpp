#include <Structs/ReadCount.h>
#include <Structs/Inventory.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

void Inventory::EffectItem::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteFloat(aWriter, Magnitude);
    Serialization::WriteVarInt(aWriter, Area);
    Serialization::WriteVarInt(aWriter, Duration);
    Serialization::WriteFloat(aWriter, RawCost);
    EffectId.Serialize(aWriter);
}

void Inventory::EffectItem::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Magnitude = Serialization::ReadFloat(aReader);
    Area = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Duration = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    RawCost = Serialization::ReadFloat(aReader);
    EffectId.Deserialize(aReader);
}

void Inventory::Entry::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    BaseId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Count);

    Serialization::WriteFloat(aWriter, ExtraCharge);

    ExtraEnchantId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ExtraEnchantCharge);
    Serialization::WriteVarInt(aWriter, EnchantData.Effects.size());
    for (const EffectItem& effect : EnchantData.Effects)
    {
        effect.Serialize(aWriter);
    }

    Serialization::WriteFloat(aWriter, ExtraHealth);

    ExtraPoisonId.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, ExtraPoisonCount);
    Serialization::WriteVarInt(aWriter, PoisonEffects.size());
    for (const EffectItem& effect : PoisonEffects)
        effect.Serialize(aWriter);

    Serialization::WriteVarInt(aWriter, ExtraSoulLevel);

    Serialization::WriteBool(aWriter, EnchantData.IsWeapon);
    Serialization::WriteBool(aWriter, ExtraEnchantRemoveUnequip);
    Serialization::WriteBool(aWriter, ExtraWorn);
    Serialization::WriteBool(aWriter, ExtraWornLeft);
    Serialization::WriteBool(aWriter, IsQuestItem);
    Serialization::WriteBool(aWriter, !CustomName.empty());
    if (!CustomName.empty())
        Serialization::WriteString(aWriter, CustomName);
}

void Inventory::Entry::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    BaseId.Deserialize(aReader);
    Count = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    ExtraCharge = Serialization::ReadFloat(aReader);

    ExtraEnchantId.Deserialize(aReader);
    ExtraEnchantCharge = Serialization::ReadVarInt(aReader) & 0xFFFF;
    uint64_t effectCount = ReadCount(aReader);
    for (uint64_t i = 0; i < effectCount; i++)
    {
        EffectItem effect;
        effect.Deserialize(aReader);
        EnchantData.Effects.push_back(effect);
    }

    ExtraHealth = Serialization::ReadFloat(aReader);

    ExtraPoisonId.Deserialize(aReader);
    ExtraPoisonCount = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    const uint32_t cPoisonEffects = ReadCount(aReader);
    for (uint32_t i = 0; i < cPoisonEffects; i++)
    {
        EffectItem effect;
        effect.Deserialize(aReader);
        PoisonEffects.push_back(effect);
    }

    ExtraSoulLevel = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;

    EnchantData.IsWeapon = Serialization::ReadBool(aReader);
    ExtraEnchantRemoveUnequip = Serialization::ReadBool(aReader);
    ExtraWorn = Serialization::ReadBool(aReader);
    ExtraWornLeft = Serialization::ReadBool(aReader);
    IsQuestItem = Serialization::ReadBool(aReader);
    CustomName = Serialization::ReadBool(aReader) ? Serialization::ReadString(aReader) : String{};
}

bool Inventory::operator==(const Inventory& acRhs) const noexcept
{
    return Entries == acRhs.Entries;
}

bool Inventory::operator!=(const Inventory& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

bool Inventory::Entry::operator==(const Inventory::Entry& acRhs) const noexcept
{
    return BaseId == acRhs.BaseId && Count == acRhs.Count && IsExtraDataEquals(acRhs);
}

bool Inventory::Entry::operator!=(const Inventory::Entry& acRhs) const noexcept
{
    return !this->operator==(acRhs);
}

void Inventory::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Entries.size());
    for (const Entry& entry : Entries)
    {
        entry.Serialize(aWriter);
    }

    CurrentMagicEquipment.Serialize(aWriter);
}

void Inventory::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    uint32_t count = ReadCount(aReader) & 0xFFFFFFFF;
    for (uint32_t i = 0; i < count; i++)
    {
        Entry entry;
        entry.Deserialize(aReader);
        Entries.push_back(entry);
    }

    CurrentMagicEquipment.Deserialize(aReader);
}

std::optional<Inventory::Entry> Inventory::GetEntryById(GameId& aItemId) const noexcept
{
    auto entry = std::find_if(Entries.begin(), Entries.end(), [aItemId](auto entry) { return entry.BaseId == aItemId; });
    if (entry == Entries.end())
        return std::nullopt;

    return {*entry};
}

int32_t Inventory::GetEntryCountById(GameId& aItemId) const noexcept
{
    auto entry = GetEntryById(aItemId);
    if (!entry)
        return 0;

    return entry->Count;
}

// TODO: unit testing
void Inventory::AddOrRemoveEntry(const Entry& acEntry) noexcept
{
    // Taken away: the very same ones first, then plain ones, then whatever there is of it. One that wasn't found used to go in with
    // a count below zero, and from then on nobody could ever carry what the list said.
    if (acEntry.Count < 0)
    {
        int64_t left = -static_cast<int64_t>(acEntry.Count);
        const auto cTake = [&](auto&& aFits)
        {
            for (auto it = Entries.begin(); it != Entries.end() && left > 0;)
            {
                if (it->Count > 0 && !aFits(*it))
                {
                    ++it;
                    continue;
                }
                const int64_t cGone = std::min<int64_t>(left, std::max(0, it->Count));
                it->Count -= static_cast<int32_t>(cGone);
                left -= cGone;
                it = it->Count <= 0 ? Entries.erase(it) : it + 1;
            }
        };
        cTake([&](const Entry& acThere) { return acThere.CanBeMerged(acEntry); });
        cTake([&](const Entry& acThere) { return acThere.IsSameItem(acEntry) && !acThere.ContainsExtraData(); });
        cTake([&](const Entry& acThere) { return acThere.IsSameItem(acEntry) && !acThere.IsQuestItem && !acThere.IsWorn(); });
        cTake([&](const Entry& acThere) { return acThere.IsSameItem(acEntry) && !acThere.IsQuestItem; });
        cTake([&](const Entry& acThere) { return acThere.IsSameItem(acEntry); });
        return;
    }
    auto duplicate = std::find_if(Entries.begin(), Entries.end(), [acEntry](Entry& entry) { return entry.CanBeMerged(acEntry); });

    if (duplicate != Entries.end())
    {
        duplicate->Count += acEntry.Count;
        if (duplicate->Count <= 0)
            Entries.erase(duplicate);
    }
    else
    {
        Entries.push_back(acEntry);
    }
}

void Inventory::UpdateEquipment(const Inventory& acNewInventory) noexcept
{
    while (true)
    {
        auto wornEntry = std::find_if(Entries.begin(), Entries.end(), [](auto& aEntry) { return aEntry.IsWorn(); });
        if (wornEntry == Entries.end())
            break;

        wornEntry->ExtraWorn = wornEntry->ExtraWornLeft = false;
        const auto same = std::find_if(Entries.begin(), Entries.end(), [&](const auto& acEntry) { return &acEntry != &*wornEntry && acEntry.CanBeMerged(*wornEntry); });
        if (same != Entries.end())
        {
            same->Count += wornEntry->Count;
            Entries.erase(wornEntry);
        }
    }

    for (const auto& newEntry : acNewInventory.Entries)
    {
        if (!newEntry.IsWorn())
            continue;

        // This very one if it's there, or any that isn't on yet
        Entry bare = newEntry;
        bare.ExtraWorn = bare.ExtraWornLeft = false;
        auto entry = std::find_if(Entries.begin(), Entries.end(), [&bare](auto& aEntry) { return aEntry.CanBeMerged(bare); });
        if (entry == Entries.end())
            entry = std::find_if(Entries.begin(), Entries.end(), [&newEntry](auto& aEntry) { return aEntry.IsSameItem(newEntry) && !aEntry.IsWorn(); });
        if (entry == Entries.end())
            entry = std::find_if(Entries.begin(), Entries.end(), [&newEntry](auto& aEntry) { return aEntry.IsSameItem(newEntry); });

        // This shouldn't happen
        if (entry == Entries.end())
            continue;

        // One helmet out of five is on, not all five
        const int32_t cWorn = newEntry.Count > 0 ? newEntry.Count : 1;
        if (!entry->IsWorn() && entry->Count > cWorn)
        {
            Entry worn = *entry;
            worn.Count = cWorn;
            worn.ExtraWorn = newEntry.ExtraWorn;
            worn.ExtraWornLeft = newEntry.ExtraWornLeft;
            entry->Count -= cWorn;
            Entries.push_back(std::move(worn));
            continue;
        }
        entry->ExtraWorn |= newEntry.ExtraWorn;
        entry->ExtraWornLeft |= newEntry.ExtraWornLeft;
    }

    CurrentMagicEquipment = acNewInventory.CurrentMagicEquipment;
}

// The game hands out whole uniforms. So there's one too many only when three parts of the body say so (or both, when the outfit has
// just two): a helmet, or a helmet and a shield, that a player left with a guard is no uniform. What isn't in the outfit, is
// improved, enchanted, named, a quest item or on right now stays in any case, and one of every kind too.
uint32_t Inventory::TakeOutSpares(const TiltedPhoques::Map<GameId, uint32_t>& acSlots) noexcept
{
    struct Piece
    {
        Entry* pEntry;
        uint32_t Slots;
    };
    struct Part
    {
        uint32_t Slots;
        int32_t Count;
    };
    std::vector<Piece> pieces;
    std::vector<Part> parts;
    for (auto& entry : Entries)
    {
        const auto it = entry.Count > 0 ? acSlots.find(entry.BaseId) : acSlots.end();
        if (it == acSlots.end() || !it->second)
            continue;
        pieces.push_back({&entry, it->second});
        Part part{it->second, entry.Count};
        for (auto other = parts.begin(); other != parts.end();)
        {
            if (!(other->Slots & it->second))
            {
                ++other;
                continue;
            }
            part.Slots |= other->Slots;
            part.Count += other->Count;
            other = parts.erase(other);
        }
        parts.push_back(part);
    }
    if (parts.size() < 2)
        return 0;

    std::sort(parts.begin(), parts.end(), [](const Part& acLeft, const Part& acRight) { return acLeft.Count > acRight.Count; });
    const int32_t cUniforms = parts[std::min<size_t>(3, parts.size()) - 1].Count - 1;

    const auto cFree = [](const Entry& acEntry)
    {
        Entry bare = acEntry;
        bare.ExtraWorn = bare.ExtraWornLeft = false;
        return !bare.ContainsExtraData() && acEntry.Count > (acEntry.IsWorn() ? 1 : 0);
    };
    uint32_t taken = 0;
    for (const Part& cPart : parts)
    {
        for (int32_t i = std::min(cUniforms, cPart.Count - 1); i > 0; --i)
        {
            // Of what there is most
            Entry* pMost = nullptr;
            int32_t most = 1;
            for (const Piece& cPiece : pieces)
            {
                if (!(cPiece.Slots & cPart.Slots) || !cFree(*cPiece.pEntry))
                    continue;
                int32_t count = 0;
                for (const Piece& cSame : pieces)
                    count += cSame.pEntry->BaseId == cPiece.pEntry->BaseId ? cSame.pEntry->Count : 0;
                if (count > most || (pMost && count == most && !cPiece.pEntry->IsWorn() && pMost->IsWorn()))
                {
                    pMost = cPiece.pEntry;
                    most = count;
                }
            }
            if (!pMost)
                break;
            --pMost->Count;
            ++taken;
        }
    }
    RemoveByFilter([](const Entry& acEntry) { return acEntry.Count == 0; });
    return taken;
}
void Inventory::RemoveByFilter(std::function<bool(const Entry&)> aFilter) noexcept
{
    Entries.erase(std::remove_if(Entries.begin(), Entries.end(), aFilter), Entries.end());
}

bool Inventory::ContainsQuestItems() const noexcept
{
    for (const auto& entry : Entries)
    {
        if (entry.IsQuestItem)
            return true;
    }
    return false;
}