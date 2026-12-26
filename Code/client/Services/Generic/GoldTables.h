#pragma once

// Generated from the game's plugins (mapwork\\qi9.py): the levelled lists that put gold on bodies, in chests, urns and
// coin purses. Shopkeepers' gold (Vendor...), quest rewards (LvlQuestReward..., TGReward..., DLC2RR...) and the
// merchant perks are left out.
struct GoldList
{
    const char* Plugin;
    uint32_t BaseId;
};

inline constexpr GoldList kGoldLists[] = {
    {"Skyrim.esm", 0x10FE87}, // LootWarlockCorpseGoldSublist
    {"Skyrim.esm", 0x10FD8B}, // LootPerkGoldenTouch
    {"Skyrim.esm", 0x10FCFD}, // LootUrnGoldChange
    {"Skyrim.esm", 0x10F9D5}, // LootFalmerCorpseGoldSublist
    {"Skyrim.esm", 0x10F150}, // LItemCoffin75
    {"Skyrim.esm", 0x10E8A8}, // LootGoldChange50
    {"Skyrim.esm", 0x1046E9}, // LootCitizenChildToysList75
    {"Skyrim.esm", 0x1046E7}, // LootCitizenChildToysList
    {"Skyrim.esm", 0x101DAA}, // LootDwarvenGoldBoss
    {"Skyrim.esm", 0x101C26}, // LootGoldChangeUrns
    {"Skyrim.esm", 0x0F77F2}, // LootDragonGold
    {"Skyrim.esm", 0x0F5742}, // DeathContainerList
    {"Skyrim.esm", 0x0D8E89}, // TGCoinPurseGoldSmall
    {"Skyrim.esm", 0x0D8E88}, // TGCoinPurseGoldMedium
    {"Skyrim.esm", 0x0D8E87}, // TGCoinPurseGoldLarge
    {"Skyrim.esm", 0x0D8E7E}, // CoinPurseGoldLarge
    {"Skyrim.esm", 0x0D8E7D}, // CoinPurseGoldMedium
    {"Skyrim.esm", 0x0D790B}, // CoinPurseGoldSmall
    {"Skyrim.esm", 0x0D06FF}, // LootGiantGold
    {"Skyrim.esm", 0x0B8F33}, // LootRiftenGold
    {"Skyrim.esm", 0x0C33AD}, // DA06GiantDeathItems
    {"Skyrim.esm", 0x07161C}, // LootCWSonsGoldBoss
    {"Skyrim.esm", 0x07161B}, // LootCWImperialsGoldBoss
    {"Skyrim.esm", 0x071526}, // LootCWSonsGold
    {"Skyrim.esm", 0x0714EE}, // LootCWImperialsGold
    {"Skyrim.esm", 0x07149A}, // LootHagravenGoldBoss
    {"Skyrim.esm", 0x071483}, // LootHagravenGold
    {"Skyrim.esm", 0x070F87}, // LootVampireGoldBoss
    {"Skyrim.esm", 0x070F85}, // LootVampireGold
    {"Skyrim.esm", 0x070EA8}, // LootWerewolfGoldBoss
    {"Skyrim.esm", 0x070EA3}, // LootWerewolfGold
    {"Skyrim.esm", 0x06A3C6}, // LootForswornGold
    {"Skyrim.esm", 0x035064}, // LootWarlockGold
    {"Skyrim.esm", 0x01ED2A}, // LootFalmerGoldBoss
    {"Skyrim.esm", 0x0BC6E8}, // dunBardsLeapSummitRewardList
    {"Skyrim.esm", 0x0AA02C}, // LootImperialLuck
    {"Skyrim.esm", 0x0A9F22}, // dunHillgrundsTombRewardList
    {"Skyrim.esm", 0x088513}, // LootDraugrGoldBoss01
    {"Skyrim.esm", 0x088512}, // LootDraugrGold
    {"Skyrim.esm", 0x0424EB}, // LootPerkGoldenTouchChange
    {"Skyrim.esm", 0x04F78D}, // LootGoldChange25
    {"Skyrim.esm", 0x04C6C7}, // TG02AringothSafeGoldLoot
    {"Skyrim.esm", 0x043BD3}, // LootForswornGoldBoss
    {"Skyrim.esm", 0x03DED1}, // LootBanditGoldBoss
    {"Skyrim.esm", 0x037C2B}, // LootGoldChange
    {"Skyrim.esm", 0x037C27}, // LootBanditGold
    {"Dawnguard.esm", 0x0181A6}, // DLC1_WESC_DawnguardCacheGold
    {"Dragonborn.esm", 0x0374E0}, // DLC2LootLurkerGold
};

// Treasure chests with plain gold in them
inline constexpr GoldList kGoldChests[] = {
    {"Skyrim.esm", 0x020670}, // TreasDraugrChest
    {"Skyrim.esm", 0x020659}, // TreasFalmerChest
    {"Skyrim.esm", 0x05418E}, // TreasWarlockChest
};
