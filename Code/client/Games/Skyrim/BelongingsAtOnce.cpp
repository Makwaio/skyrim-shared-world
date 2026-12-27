#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/BelongingsAtOnce.h>
#include <Games/Skyrim/TESObjectREFR.h>

BelongingsAtOnce::BelongingsAtOnce(const TESObjectREFR* apWho, const TESForm* apItem, const char* acpWhat) noexcept
    : m_scope(apWho, acpWhat, GetCurrentThreadId())
{
    static std::atomic<uint32_t> s_said{0};
    constexpr uint32_t kMost = 30;
    if (const AtOnce::Other& cOther = m_scope.GetOther(); cOther.What && s_said < kMost && s_said++ < kMost)
        spdlog::warn("Two threads change the belongings of {:X} at once: {} {:X} ({}), and {} ({})", apWho ? apWho->formID : 0, acpWhat, apItem ? apItem->formID : 0, GetCurrentThreadId(), cOther.What, cOther.Thread);
}
