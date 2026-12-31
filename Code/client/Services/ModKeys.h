#pragma once

#include <cstdint>
#include <string>

// Every key the mod adds, in one list. Players change them in Skyrim's own Settings, Controls (ControlsMenu.cpp), saved in
// mod-keys.txt next to the program. The older talk-key.txt, command-wheel.txt and martial-arts.txt still count underneath it.
// Codes are Windows virtual keys, mouse buttons included, 0 is no key.
namespace ModKeys
{
enum Action : uint32_t
{
    kSpecial,
    kWeapon,
    kClaws,
    kKick,
    kUpper,
    kFlip,
    kSpin,
    kGrab,
    kSweep,
    kPalm,
    kBody,
    kStyle,
    kTalk,
    kWheel,
    kWarTable,
    kMapColors,
    kHands,
    kHandOver,
    kJoint,
    kShackle,
    kChain,
    kChat,
    kUpdate,
    kPartner,
    kYes,
    kNo,
    kBackup,
    kCount
};

[[nodiscard]] int Code(Action aAction) noexcept;
// Somebody chose this one themselves, in the menu or in a text file
[[nodiscard]] bool IsChosen(Action aAction) noexcept;
void Set(Action aAction, int aKey) noexcept;
void Reset() noexcept;
// Goes up with every change, and when one of the text files was changed by hand
[[nodiscard]] uint32_t Version() noexcept;

// The number the game and DirectInput know the key by, mouse buttons from 256 on. 0 is none
[[nodiscard]] uint32_t Button(int aKey) noexcept;
[[nodiscard]] int FromButton(uint32_t aButton) noexcept;
[[nodiscard]] std::string NameOf(int aKey);
// What the row is called, for the warning
[[nodiscard]] const char* Title(Action aAction) noexcept;
// The other actions that fire together with this one on its key, "" when there is none
[[nodiscard]] std::string Shares(Action aAction);
// Nobody can play without these, no action may take them
[[nodiscard]] bool IsNeeded(int aKey) noexcept;
// The microphone: hold the talk key (false, as ever), or always open with the talk key to mute it
[[nodiscard]] bool IsMicOpen() noexcept;
void SetMicOpen(bool aIsOpen) noexcept;
} // namespace ModKeys
