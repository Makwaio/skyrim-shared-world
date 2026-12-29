#include <TiltedOnlinePCH.h>

#include <Services/PapyrusService.h>
#include <Services/TransportService.h>

#include <Forms/ActorValueInfo.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <PlayerCharacter.h>
#include <World.h>

// Over and over Skyrim measures how far somebody is from whoever they might notice, as a squared distance. With that one number it cuts
// off what is too far, weighs the line of sight and scores how much is noticed. Where an enemy looks for a player the number is made
// smaller here, so the player counts as that many times nearer. Nothing changes between NPCs, or for anybody who is no enemy
namespace
{
using TSquaredDistance = float(Actor*, Actor*, bool, bool);
TSquaredDistance* RealSquaredDistance = nullptr;

// What GetFactionReaction answers
constexpr int32_t kEnemy = 1;
constexpr int32_t kAlly = 2; // 3 is friend

template <class TReturn> TReturn Ask(std::atomic<const void*>& aFunction, const char* acpName, TReturn aDefault, const Actor* apThis, Actor* apOther) noexcept
{
    const void* pFunction = aFunction.load(std::memory_order_relaxed);
    if (!pFunction)
    {
        pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", acpName);
        if (!pFunction)
            return aDefault;
        aFunction.store(pFunction, std::memory_order_relaxed);
    }
    return PapyrusFunction<TReturn, Actor, Actor*>(pFunction)(apThis, std::move(apOther));
}

bool IsEnemyOf(Actor* apActor, Actor* apPlayer) noexcept
{
    static std::atomic<const void*> s_hostile{};
    static std::atomic<const void*> s_reaction{};

    if (Ask<bool>(s_hostile, "IsHostileToActor", false, apActor, apPlayer))
        return true;

    const int32_t reaction = Ask<int32_t>(s_reaction, "GetFactionReaction", 0, apActor, apPlayer);
    if (reaction >= kAlly) // followers and the own side
        return false;
    // the very aggressive ones attack whoever they aren't friends with
    return reaction == kEnemy || apActor->GetActorValue(ActorValueInfo::kAggression) >= 2.f;
}

float HookSquaredDistance(Actor* apObserver, Actor* apTarget, bool aArg3, bool aArg4)
{
    const float squared = RealSquaredDistance(apObserver, apTarget, aArg3, aArg4);

    const uint32_t times = World::Get().GetServerSettings().EnemyNoticeTimes;
    if (times <= 1 || !apObserver || !apTarget || !World::Get().GetTransport().IsOnline())
        return squared;

    Actor* pMe = PlayerCharacter::Get();
    const auto* pTarget = apTarget->GetExtension();
    const auto* pObserver = apObserver->GetExtension();
    if (apObserver == pMe || (pObserver && pObserver->IsPlayer()) || !(apTarget == pMe || (pTarget && pTarget->IsPlayer())))
        return squared;

    // another player's stand-in here may not carry their factions, then what holds for the own player counts
    if (!IsEnemyOf(apObserver, apTarget) && !(pMe && apTarget != pMe && IsEnemyOf(apObserver, pMe)))
        return squared;

    static std::atomic<bool> s_told{};
    if (!s_told.exchange(true))
        spdlog::info("Enemy {:X} counts a player as {} times nearer than they are, the first of them", apObserver->formID, times);

    return squared / static_cast<float>(times * times);
}
} // namespace

static TiltedPhoques::Initializer s_detectionHook(
    []()
    {
        // inside the function that decides who notices whom (1.7.104)
        const VersionDbPtr<uint8_t> detect(37774);
        uint8_t* pCall = detect.Get() + 0x154;
        if (*pCall != 0xE8)
        {
            spdlog::error("Enemies can't notice players from further away: no call where the distance is measured");
            return;
        }
        TiltedPhoques::SwapCall(pCall, RealSquaredDistance, &HookSquaredDistance);
    });
