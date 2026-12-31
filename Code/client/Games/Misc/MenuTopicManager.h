#pragma once

struct TESObjectREFR;

struct MenuTopicManager
{
    static MenuTopicManager* Get() noexcept;
    static bool IsPlayerDialogueSpeaker(const TESObjectREFR* apSpeaker) noexcept;
    // Our own people's answers are played by us: the game's menu shows the question, but says nothing back
    static void NoteLine(uint32_t aActorId, const char* apName) noexcept;
    static void UpdateAnswers() noexcept;
    // A guard who knows this player's face: straight on to the bounty, jail and fight
    static void SkipToPlea() noexcept;
    // What a click on that line does. Without aTells no one else gets to know
    void Choose(int32_t aIndex, bool aTells) noexcept;

    bool IsCurrentSpeaker(const BSPointerHandle<TESObjectREFR>& acHandle) const noexcept
    {
        return menuOpen && acHandle && speaker.handle.iBits == acHandle.handle.iBits;
    }

    struct DialogueOption
    {
        const char* text;
    };

    uint8_t pad0[0x20];
    GameList<DialogueOption>* pOptions;

    uint8_t pad28[0x68 - 0x28];
    BSPointerHandle<TESObjectREFR> speaker;
    uint8_t pad6C[0xB1 - 0x6C];
    bool menuOpen;
};

static_assert(offsetof(MenuTopicManager, pOptions) == 0x20);
static_assert(offsetof(MenuTopicManager, speaker) == 0x68);
static_assert(offsetof(MenuTopicManager, menuOpen) == 0xB1);
