#pragma once

#include <Games/Skyrim/AtOnce.h>

struct TESObjectREFR;
struct TESForm;

// Put one where the game changes somebody's belongings
class BelongingsAtOnce
{
public:
    BelongingsAtOnce(const TESObjectREFR* apWho, const TESForm* apItem, const char* acpWhat) noexcept;

private:
    AtOnce::Scope m_scope;
};
