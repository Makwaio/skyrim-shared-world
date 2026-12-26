// Generated from the game's plugins: every reference with a map marker, and the worldspaces drawn on another one's map
#pragma once

struct MapMarkerEntry
{
    const char* Plugin;
    uint32_t BaseId;
};

struct MapWorldEntry
{
    const char* Plugin;
    uint32_t BaseId;
    const char* ParentPlugin;
    uint32_t ParentBaseId;
    float Scale;
    float X, Y, Z;
};

constexpr MapMarkerEntry kMapMarkers[] = {
    {"Dawnguard.esm", 0x002F6F}, {"Dawnguard.esm", 0x003CFE}, {"Dawnguard.esm", 0x004BA5}, {"Dawnguard.esm", 0x004C0F}, {"Dawnguard.esm", 0x00777E},
    {"Dawnguard.esm", 0x007B23}, {"Dawnguard.esm", 0x008257}, {"Dawnguard.esm", 0x0088E0}, {"Dawnguard.esm", 0x008E41}, {"Dawnguard.esm", 0x00BA4D},
    {"Dawnguard.esm", 0x00D0AE}, {"Dawnguard.esm", 0x00D165}, {"Dawnguard.esm", 0x00FC6C}, {"Dawnguard.esm", 0x013F21}, {"Dawnguard.esm", 0x016864},
    {"Dawnguard.esm", 0x016866}, {"Dawnguard.esm", 0x019AA5}, {"Dragonborn.esm", 0x0143BD}, {"Dragonborn.esm", 0x0143BE},
    {"Dragonborn.esm", 0x0143BF}, {"Dragonborn.esm", 0x0143C0}, {"Dragonborn.esm", 0x0143C1}, {"Dragonborn.esm", 0x0143C2},
    {"Dragonborn.esm", 0x0143C3}, {"Dragonborn.esm", 0x0143C4}, {"Dragonborn.esm", 0x0143C5}, {"Dragonborn.esm", 0x0143C6},
    {"Dragonborn.esm", 0x0143C7}, {"Dragonborn.esm", 0x0143C9}, {"Dragonborn.esm", 0x0143CA}, {"Dragonborn.esm", 0x0143CB},
    {"Dragonborn.esm", 0x0143CC}, {"Dragonborn.esm", 0x0143CD}, {"Dragonborn.esm", 0x0143CE}, {"Dragonborn.esm", 0x0143CF},
    {"Dragonborn.esm", 0x0143D0}, {"Dragonborn.esm", 0x0143D1}, {"Dragonborn.esm", 0x0143D4}, {"Dragonborn.esm", 0x0143D5},
    {"Dragonborn.esm", 0x0143D6}, {"Dragonborn.esm", 0x0143D7}, {"Dragonborn.esm", 0x0143D8}, {"Dragonborn.esm", 0x0143D9},
    {"Dragonborn.esm", 0x0143DA}, {"Dragonborn.esm", 0x0143DC}, {"Dragonborn.esm", 0x0143E2}, {"Dragonborn.esm", 0x0143E3},
    {"Dragonborn.esm", 0x0143E4}, {"Dragonborn.esm", 0x0143E5}, {"Dragonborn.esm", 0x0143E6}, {"Dragonborn.esm", 0x0143E7},
    {"Dragonborn.esm", 0x0143E8}, {"Dragonborn.esm", 0x0143E9}, {"Dragonborn.esm", 0x016FE6}, {"Dragonborn.esm", 0x016FE7},
    {"Dragonborn.esm", 0x017B68}, {"Dragonborn.esm", 0x017BB0}, {"Dragonborn.esm", 0x018ED8}, {"Dragonborn.esm", 0x019D1C},
    {"Dragonborn.esm", 0x01A562}, {"Dragonborn.esm", 0x01BC48}, {"Dragonborn.esm", 0x0247C8}, {"Dragonborn.esm", 0x0296DE},
    {"Dragonborn.esm", 0x0296E0}, {"Dragonborn.esm", 0x02C49B}, {"Dragonborn.esm", 0x034EE4}, {"Dragonborn.esm", 0x0365F1},
    {"Dragonborn.esm", 0x039F96}, {"Dragonborn.esm", 0x03A2C7}, {"Dragonborn.esm", 0x03A2C9}, {"Dragonborn.esm", 0x03A2CB},
    {"HearthFires.esm", 0x0030AA}, {"HearthFires.esm", 0x00B8B0}, {"HearthFires.esm", 0x010DE8}, {"Skyrim.esm", 0x015D4A}, {"Skyrim.esm", 0x015D4D},
    {"Skyrim.esm", 0x015D51}, {"Skyrim.esm", 0x015D56}, {"Skyrim.esm", 0x01620C}, {"Skyrim.esm", 0x01620D}, {"Skyrim.esm", 0x01620E},
    {"Skyrim.esm", 0x01620F}, {"Skyrim.esm", 0x016211}, {"Skyrim.esm", 0x016213}, {"Skyrim.esm", 0x016214}, {"Skyrim.esm", 0x016215},
    {"Skyrim.esm", 0x016216}, {"Skyrim.esm", 0x016217}, {"Skyrim.esm", 0x016218}, {"Skyrim.esm", 0x016219}, {"Skyrim.esm", 0x01621A},
    {"Skyrim.esm", 0x01621B}, {"Skyrim.esm", 0x01621C}, {"Skyrim.esm", 0x01621D}, {"Skyrim.esm", 0x01621F}, {"Skyrim.esm", 0x016220},
    {"Skyrim.esm", 0x016222}, {"Skyrim.esm", 0x016223}, {"Skyrim.esm", 0x016224}, {"Skyrim.esm", 0x016225}, {"Skyrim.esm", 0x016226},
    {"Skyrim.esm", 0x016227}, {"Skyrim.esm", 0x016228}, {"Skyrim.esm", 0x016229}, {"Skyrim.esm", 0x01622A}, {"Skyrim.esm", 0x01622C},
    {"Skyrim.esm", 0x01622D}, {"Skyrim.esm", 0x01622E}, {"Skyrim.esm", 0x01622F}, {"Skyrim.esm", 0x016230}, {"Skyrim.esm", 0x016231},
    {"Skyrim.esm", 0x016232}, {"Skyrim.esm", 0x016233}, {"Skyrim.esm", 0x016234}, {"Skyrim.esm", 0x016235}, {"Skyrim.esm", 0x016237},
    {"Skyrim.esm", 0x016238}, {"Skyrim.esm", 0x016239}, {"Skyrim.esm", 0x01623A}, {"Skyrim.esm", 0x01623B}, {"Skyrim.esm", 0x01623C},
    {"Skyrim.esm", 0x01623D}, {"Skyrim.esm", 0x01623E}, {"Skyrim.esm", 0x01623F}, {"Skyrim.esm", 0x016241}, {"Skyrim.esm", 0x016242},
    {"Skyrim.esm", 0x016243}, {"Skyrim.esm", 0x016244}, {"Skyrim.esm", 0x016245}, {"Skyrim.esm", 0x016246}, {"Skyrim.esm", 0x016247},
    {"Skyrim.esm", 0x016248}, {"Skyrim.esm", 0x016249}, {"Skyrim.esm", 0x01624A}, {"Skyrim.esm", 0x01624B}, {"Skyrim.esm", 0x01624C},
    {"Skyrim.esm", 0x01624D}, {"Skyrim.esm", 0x01624F}, {"Skyrim.esm", 0x016250}, {"Skyrim.esm", 0x016251}, {"Skyrim.esm", 0x016252},
    {"Skyrim.esm", 0x016253}, {"Skyrim.esm", 0x016254}, {"Skyrim.esm", 0x016255}, {"Skyrim.esm", 0x016256}, {"Skyrim.esm", 0x016257},
    {"Skyrim.esm", 0x016258}, {"Skyrim.esm", 0x016259}, {"Skyrim.esm", 0x01625A}, {"Skyrim.esm", 0x01625B}, {"Skyrim.esm", 0x01625C},
    {"Skyrim.esm", 0x01625D}, {"Skyrim.esm", 0x01625E}, {"Skyrim.esm", 0x01625F}, {"Skyrim.esm", 0x016260}, {"Skyrim.esm", 0x016261},
    {"Skyrim.esm", 0x016262}, {"Skyrim.esm", 0x016263}, {"Skyrim.esm", 0x016264}, {"Skyrim.esm", 0x016265}, {"Skyrim.esm", 0x016266},
    {"Skyrim.esm", 0x016267}, {"Skyrim.esm", 0x016269}, {"Skyrim.esm", 0x01626A}, {"Skyrim.esm", 0x01626B}, {"Skyrim.esm", 0x01626C},
    {"Skyrim.esm", 0x01626D}, {"Skyrim.esm", 0x01626E}, {"Skyrim.esm", 0x01626F}, {"Skyrim.esm", 0x016270}, {"Skyrim.esm", 0x016271},
    {"Skyrim.esm", 0x016273}, {"Skyrim.esm", 0x016274}, {"Skyrim.esm", 0x016275}, {"Skyrim.esm", 0x016276}, {"Skyrim.esm", 0x016277},
    {"Skyrim.esm", 0x016279}, {"Skyrim.esm", 0x01627A}, {"Skyrim.esm", 0x01627B}, {"Skyrim.esm", 0x01627C}, {"Skyrim.esm", 0x01627D},
    {"Skyrim.esm", 0x01627E}, {"Skyrim.esm", 0x016280}, {"Skyrim.esm", 0x016281}, {"Skyrim.esm", 0x016282}, {"Skyrim.esm", 0x016283},
    {"Skyrim.esm", 0x016284}, {"Skyrim.esm", 0x016286}, {"Skyrim.esm", 0x016287}, {"Skyrim.esm", 0x016288}, {"Skyrim.esm", 0x016289},
    {"Skyrim.esm", 0x01628A}, {"Skyrim.esm", 0x01628B}, {"Skyrim.esm", 0x01628C}, {"Skyrim.esm", 0x01628D}, {"Skyrim.esm", 0x01628F},
    {"Skyrim.esm", 0x016290}, {"Skyrim.esm", 0x016291}, {"Skyrim.esm", 0x016292}, {"Skyrim.esm", 0x016293}, {"Skyrim.esm", 0x016294},
    {"Skyrim.esm", 0x016295}, {"Skyrim.esm", 0x01629A}, {"Skyrim.esm", 0x01629B}, {"Skyrim.esm", 0x01629C}, {"Skyrim.esm", 0x01629D},
    {"Skyrim.esm", 0x01629E}, {"Skyrim.esm", 0x01629F}, {"Skyrim.esm", 0x0162A0}, {"Skyrim.esm", 0x0162A1}, {"Skyrim.esm", 0x0162A4},
    {"Skyrim.esm", 0x0162A5}, {"Skyrim.esm", 0x0162A6}, {"Skyrim.esm", 0x0162A7}, {"Skyrim.esm", 0x0162A8}, {"Skyrim.esm", 0x0162A9},
    {"Skyrim.esm", 0x0162AA}, {"Skyrim.esm", 0x0162AB}, {"Skyrim.esm", 0x0162AC}, {"Skyrim.esm", 0x0162AD}, {"Skyrim.esm", 0x0162AE},
    {"Skyrim.esm", 0x0162AF}, {"Skyrim.esm", 0x0162B0}, {"Skyrim.esm", 0x0162B1}, {"Skyrim.esm", 0x0162B3}, {"Skyrim.esm", 0x0162B4},
    {"Skyrim.esm", 0x0162B5}, {"Skyrim.esm", 0x0162B6}, {"Skyrim.esm", 0x0162B7}, {"Skyrim.esm", 0x0162B8}, {"Skyrim.esm", 0x0162BB},
    {"Skyrim.esm", 0x0162BF}, {"Skyrim.esm", 0x0162C0}, {"Skyrim.esm", 0x0162C1}, {"Skyrim.esm", 0x0162C2}, {"Skyrim.esm", 0x0162C3},
    {"Skyrim.esm", 0x0162C4}, {"Skyrim.esm", 0x0162C5}, {"Skyrim.esm", 0x0162C6}, {"Skyrim.esm", 0x0162C7}, {"Skyrim.esm", 0x0162C8},
    {"Skyrim.esm", 0x0162C9}, {"Skyrim.esm", 0x0162CA}, {"Skyrim.esm", 0x0162CB}, {"Skyrim.esm", 0x0162CC}, {"Skyrim.esm", 0x0162CD},
    {"Skyrim.esm", 0x0162CE}, {"Skyrim.esm", 0x0162D1}, {"Skyrim.esm", 0x0162D2}, {"Skyrim.esm", 0x0162D3}, {"Skyrim.esm", 0x0162D6},
    {"Skyrim.esm", 0x016332}, {"Skyrim.esm", 0x016339}, {"Skyrim.esm", 0x01633C}, {"Skyrim.esm", 0x016349}, {"Skyrim.esm", 0x01634C},
    {"Skyrim.esm", 0x01634F}, {"Skyrim.esm", 0x016352}, {"Skyrim.esm", 0x016355}, {"Skyrim.esm", 0x016358}, {"Skyrim.esm", 0x01635E},
    {"Skyrim.esm", 0x016364}, {"Skyrim.esm", 0x016367}, {"Skyrim.esm", 0x01636D}, {"Skyrim.esm", 0x016370}, {"Skyrim.esm", 0x016373},
    {"Skyrim.esm", 0x016376}, {"Skyrim.esm", 0x016379}, {"Skyrim.esm", 0x01637C}, {"Skyrim.esm", 0x016382}, {"Skyrim.esm", 0x016385},
    {"Skyrim.esm", 0x016EB2}, {"Skyrim.esm", 0x017082}, {"Skyrim.esm", 0x017732}, {"Skyrim.esm", 0x01773A}, {"Skyrim.esm", 0x017753},
    {"Skyrim.esm", 0x017760}, {"Skyrim.esm", 0x017780}, {"Skyrim.esm", 0x017785}, {"Skyrim.esm", 0x017791}, {"Skyrim.esm", 0x01779A},
    {"Skyrim.esm", 0x0177A1}, {"Skyrim.esm", 0x0177B0}, {"Skyrim.esm", 0x0177C3}, {"Skyrim.esm", 0x0177CC}, {"Skyrim.esm", 0x0177D7},
    {"Skyrim.esm", 0x0177E4}, {"Skyrim.esm", 0x0177EF}, {"Skyrim.esm", 0x01A710}, {"Skyrim.esm", 0x01BAB9}, {"Skyrim.esm", 0x01BABB},
    {"Skyrim.esm", 0x01BABD}, {"Skyrim.esm", 0x01BAC0}, {"Skyrim.esm", 0x01C38A}, {"Skyrim.esm", 0x01C390}, {"Skyrim.esm", 0x01C3B0},
    {"Skyrim.esm", 0x02051D}, {"Skyrim.esm", 0x0246A5}, {"Skyrim.esm", 0x0268FF}, {"Skyrim.esm", 0x02C652}, {"Skyrim.esm", 0x02D511},
    {"Skyrim.esm", 0x02DDD1}, {"Skyrim.esm", 0x032875}, {"Skyrim.esm", 0x033E45}, {"Skyrim.esm", 0x034896}, {"Skyrim.esm", 0x038436},
    {"Skyrim.esm", 0x038593}, {"Skyrim.esm", 0x03F076}, {"Skyrim.esm", 0x03F510}, {"Skyrim.esm", 0x046BAB}, {"Skyrim.esm", 0x046BDF},
    {"Skyrim.esm", 0x04781E}, {"Skyrim.esm", 0x047875}, {"Skyrim.esm", 0x047880}, {"Skyrim.esm", 0x04788C}, {"Skyrim.esm", 0x0479BB},
    {"Skyrim.esm", 0x047D25}, {"Skyrim.esm", 0x04B6EB}, {"Skyrim.esm", 0x04D0F4}, {"Skyrim.esm", 0x04D8DA}, {"Skyrim.esm", 0x04FEF2},
    {"Skyrim.esm", 0x05254D}, {"Skyrim.esm", 0x05E0A6}, {"Skyrim.esm", 0x068094}, {"Skyrim.esm", 0x06CCC8}, {"Skyrim.esm", 0x072879},
    {"Skyrim.esm", 0x07BC2D}, {"Skyrim.esm", 0x080E56}, {"Skyrim.esm", 0x080F13}, {"Skyrim.esm", 0x082213}, {"Skyrim.esm", 0x08D5D6},
    {"Skyrim.esm", 0x08E03C}, {"Skyrim.esm", 0x09003B}, {"Skyrim.esm", 0x090595}, {"Skyrim.esm", 0x092496}, {"Skyrim.esm", 0x094A1F},
    {"Skyrim.esm", 0x094C29}, {"Skyrim.esm", 0x094F96}, {"Skyrim.esm", 0x095885}, {"Skyrim.esm", 0x095A08}, {"Skyrim.esm", 0x096A46},
    {"Skyrim.esm", 0x09846F}, {"Skyrim.esm", 0x0A0E46}, {"Skyrim.esm", 0x0A7CE5}, {"Skyrim.esm", 0x0A8844}, {"Skyrim.esm", 0x0AD066},
    {"Skyrim.esm", 0x0AF89B}, {"Skyrim.esm", 0x0B238B}, {"Skyrim.esm", 0x0B238F}, {"Skyrim.esm", 0x0B2393}, {"Skyrim.esm", 0x0B23A1},
    {"Skyrim.esm", 0x0B23A3}, {"Skyrim.esm", 0x0B23A7}, {"Skyrim.esm", 0x0B6046}, {"Skyrim.esm", 0x0B6295}, {"Skyrim.esm", 0x0B629F},
    {"Skyrim.esm", 0x0B6CDF}, {"Skyrim.esm", 0x0B77C3}, {"Skyrim.esm", 0x0B83C8}, {"Skyrim.esm", 0x0BB47C}, {"Skyrim.esm", 0x0BC0AA},
    {"Skyrim.esm", 0x0C016D}, {"Skyrim.esm", 0x0C2EE9}, {"Skyrim.esm", 0x0C2EEC}, {"Skyrim.esm", 0x0C2EEF}, {"Skyrim.esm", 0x0C2EF6},
    {"Skyrim.esm", 0x0C2EFA}, {"Skyrim.esm", 0x0C33FF}, {"Skyrim.esm", 0x0C342A}, {"Skyrim.esm", 0x0C44AB}, {"Skyrim.esm", 0x0C44AD},
    {"Skyrim.esm", 0x0C44AF}, {"Skyrim.esm", 0x0C44B1}, {"Skyrim.esm", 0x0C44B3}, {"Skyrim.esm", 0x0C4D20}, {"Skyrim.esm", 0x0CF27D},
    {"Skyrim.esm", 0x0D28B7}, {"Skyrim.esm", 0x0D30DA}, {"Skyrim.esm", 0x0D392D}, {"Skyrim.esm", 0x0D3930}, {"Skyrim.esm", 0x0D3931},
    {"Skyrim.esm", 0x0D3934}, {"Skyrim.esm", 0x0D3935}, {"Skyrim.esm", 0x0D3938}, {"Skyrim.esm", 0x0D3939}, {"Skyrim.esm", 0x0D393C},
    {"Skyrim.esm", 0x0D9531}, {"Skyrim.esm", 0x0DB889}, {"Skyrim.esm", 0x0DD99A}, {"Skyrim.esm", 0x0DD9D5}, {"Skyrim.esm", 0x0DED8E},
    {"Skyrim.esm", 0x0DED90}, {"Skyrim.esm", 0x0E0ED5}, {"Skyrim.esm", 0x0E0F47}, {"Skyrim.esm", 0x0E0F4C}, {"Skyrim.esm", 0x0E0F69},
    {"Skyrim.esm", 0x0E1B80}, {"Skyrim.esm", 0x0E66A3}, {"Skyrim.esm", 0x0E66A7}, {"Skyrim.esm", 0x0E66AD}, {"Skyrim.esm", 0x0E962F},
    {"Skyrim.esm", 0x0EAA63}, {"Skyrim.esm", 0x0EC192}, {"Skyrim.esm", 0x0EC193}, {"Skyrim.esm", 0x0EC194}, {"Skyrim.esm", 0x0EC195},
    {"Skyrim.esm", 0x0EC196}, {"Skyrim.esm", 0x0ECF49}, {"Skyrim.esm", 0x0ECF4F}, {"Skyrim.esm", 0x0ECF51}, {"Skyrim.esm", 0x0ECF86},
    {"Skyrim.esm", 0x0EE79C}, {"Skyrim.esm", 0x0EF0A7}, {"Skyrim.esm", 0x0EF0AE}, {"Skyrim.esm", 0x0EF0BA}, {"Skyrim.esm", 0x0EF543},
    {"Skyrim.esm", 0x0EF549}, {"Skyrim.esm", 0x0EF570}, {"Skyrim.esm", 0x0F4FE7}, {"Skyrim.esm", 0x0F52B2}, {"Skyrim.esm", 0x0F52D8},
    {"Skyrim.esm", 0x0F5B8D}, {"Skyrim.esm", 0x0F5EA8}, {"Skyrim.esm", 0x0F5EAF}, {"Skyrim.esm", 0x0F5EB1}, {"Skyrim.esm", 0x0F5FEF},
    {"Skyrim.esm", 0x0F6698}, {"Skyrim.esm", 0x0F6F11}, {"Skyrim.esm", 0x0F81D9}, {"Skyrim.esm", 0x0F81DA}, {"Skyrim.esm", 0x0F81DB},
    {"Skyrim.esm", 0x0FDA48}, {"Skyrim.esm", 0x0FDBDE}, {"Skyrim.esm", 0x105F3A}, {"Skyrim.esm", 0x108A58}, {"Skyrim.esm", 0x10B2C8},
};

constexpr MapWorldEntry kMapWorlds[] = {
    {"Skyrim.esm", 0x01691D, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // WindhelmWorld
    {"Skyrim.esm", 0x016BB4, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // RiftenWorld
    {"Skyrim.esm", 0x016D71, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // MarkarthWorld
    {"Skyrim.esm", 0x01A26F, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // WhiterunWorld
    {"Skyrim.esm", 0x01CDD3, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, -4096.0f}, // LabyrinthianWorld
    {"Skyrim.esm", 0x01CDD9, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // LabyrinthianWorld03
    {"Skyrim.esm", 0x01E49D, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 8192.0f, 0.0f}, // MossMotherCavernWorld
    {"Skyrim.esm", 0x01EE62, "Skyrim.esm", 0x00003C, 2.50000f, -8192.0f, 73728.0f, -20480.0f}, // Blackreach
    {"Skyrim.esm", 0x01FAE2, "Skyrim.esm", 0x00003C, 1.00000f, -37683.2f, -37683.2f, -4096.0f}, // BloatedMansGrottoWorld
    {"Skyrim.esm", 0x0204C7, "Skyrim.esm", 0x00003C, 0.00010f, 22528.0f, -8192.0f, 10240.0f}, // FallowstoneCaveWorldEnd
    {"Skyrim.esm", 0x020BFE, "Skyrim.esm", 0x00003C, 1.00000f, -110592.0f, -40960.0f, 8192.0f}, // SouthfringeWorld
    {"Skyrim.esm", 0x020DCB, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // BlindCliffCaveWorld
    {"Skyrim.esm", 0x021EDB, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // LabyrinthianWorld04
    {"Skyrim.esm", 0x0243DE, "Skyrim.esm", 0x00003C, 0.00010f, 191283.2f, -87654.4f, 12288.0f}, // FallowstoneCaveWorldStart
    {"Skyrim.esm", 0x0278DD, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // SkuldafnWorld
    {"Skyrim.esm", 0x029AB7, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // DeepwoodRedoubtWorld
    {"Skyrim.esm", 0x02A9D8, "Skyrim.esm", 0x00003C, 1.00000f, -79872.0f, 117760.0f, -12288.0f}, // ShadowgreenCavernWorld
    {"Skyrim.esm", 0x02B101, "Skyrim.esm", 0x00003C, 1.00000f, -126976.0f, 12288.0f, 0.0f}, // RedEagleRedoubtWorld
    {"Skyrim.esm", 0x02C965, "Skyrim.esm", 0x00003C, 0.50000f, 0.0f, 0.0f, 0.0f}, // DarkwaterWorld
    {"Skyrim.esm", 0x034240, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // BluePalaceWingWorld
    {"Skyrim.esm", 0x035699, "Skyrim.esm", 0x00003C, 1.00000f, -272179.2f, 9011.2f, -8192.0f}, // KarthspireRedoubtWorld
    {"Skyrim.esm", 0x037EDF, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // SolitudeWorld
    {"Skyrim.esm", 0x03A9D6, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, -12288.0f}, // EldergleamSanctuaryWorld
    {"Skyrim.esm", 0x0419E1, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // CWSiegeTestWorld
    {"Skyrim.esm", 0x046033, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // WhiterunDragonsreachWorld
    {"Skyrim.esm", 0x04F838, "Skyrim.esm", 0x00003C, 0.00010f, -70451.2f, 94617.6f, -14336.0f}, // EastEmpireWarehouse
    {"Skyrim.esm", 0x050015, "Skyrim.esm", 0x00003C, 0.00000f, -56115.2f, 129433.6f, -12288.0f}, // BrinewaterGrottoWorld
    {"Skyrim.esm", 0x069857, "Skyrim.esm", 0x00003C, 0.00100f, 79872.0f, 77824.0f, -2048.0f}, // AlftandWorld
    {"Skyrim.esm", 0x094B35, "Skyrim.esm", 0x00003C, 1.00000f, 163840.0f, 122880.0f, 0.0f}, // JaphetsFollyWorld
    {"Skyrim.esm", 0x0C350D, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // KatariahWorld
    {"Skyrim.esm", 0x0C97EB, "Skyrim.esm", 0x00003C, 1.00000f, 6144.0f, 65536.0f, -4096.0f}, // FrostmereCryptWorld
    {"Skyrim.esm", 0x0D45F0, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // WindhelmPitWorldspace
    {"Skyrim.esm", 0x104217, "Skyrim.esm", 0x00003C, 1.00000f, -16384.0f, 40960.0f, 0.0f}, // LabyrinthianMazeWorld
    {"Dawnguard.esm", 0x000BB5, "Skyrim.esm", 0x00003C, 0.50000f, -204800.0f, 69632.0f, 0.0f}, // DLC01FalmerValley
    {"Dawnguard.esm", 0x001408, "Skyrim.esm", 0x00003C, 0.00000f, -143360.0f, 139264.0f, 0.0f}, // DLC01SoulCairn
    {"Dawnguard.esm", 0x001DB8, "Skyrim.esm", 0x00003C, 1.00000f, 212992.0f, -110592.0f, 16384.0f}, // DLC1HunterHQWorld
    {"Dawnguard.esm", 0x002F64, "Skyrim.esm", 0x00003C, 0.00010f, -87449.6f, 65945.6f, -10035.2f}, // DLC1ForebearsHoldout
    {"Dawnguard.esm", 0x0048C7, "Skyrim.esm", 0x00003C, 0.00010f, -15564.8f, -97484.8f, 8192.0f}, // DLC1AncestorsGladeWorld
    {"Dawnguard.esm", 0x004BEA, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // DLC1DarkfallPassageWorld
    {"Dawnguard.esm", 0x00528D, "Skyrim.esm", 0x00003C, 1.00000f, 0.0f, 0.0f, 0.0f}, // DLC01Boneyard
    {"Dawnguard.esm", 0x007202, "Skyrim.esm", 0x00003C, 0.00010f, -176128.0f, 147456.0f, -10649.6f}, // DLC1VampireCastleCourtyard
};
