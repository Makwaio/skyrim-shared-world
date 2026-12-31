#pragma once

#include <Services/PapyrusService.h>

#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Components.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Utils.h>
#include <World.h>

#include <array>
#include <chrono>
#include <cmath>

// What the bare hands (BrawlService) and the thieves' takedown (TakedownService) both need to know of a body
namespace BrawlTools
{
using Clock = std::chrono::steady_clock;

constexpr float kPi = 3.14159265f;
constexpr size_t kWorldAt = 0xA0, kWorldTurn = 0x7C; // 1.7.104: of every node, where it is and how it's turned
constexpr uint32_t kNothingPushes = 1 << 4;          // the game's own mark for "no collision"
constexpr float kTallest = 175.f, kShortest = 95.f; // whom one can grab

// Sounds of the game itself, in TogetherRelics.esp
constexpr const char* kPlugin = "TogetherRelics.esp";
constexpr uint32_t kSwing = 0x8A0, kBlunt = 0x8AE;
// And in Skyrim.esm. These have no sound record of their own to be played by, only what one would point at
enum Sound : uint8_t
{
    kAirPunch,
    kAirKick,
    kFlesh,  // a fist on skin
    kPunched, // a heavy one
    kKicked,
    kHard, // bone on bone, or on a shield
    kShoved,
    kCloth,
    kStruggles,
    kLands,
    kSmash,
    kStabs,
    kPullsOut,
    kSoundMax
};
constexpr std::array<uint32_t, kSoundMax> kDescriptors{0xC06D1, 0x3F209, 0xC190D, 0xAF63E, 0xAF664, 0xC1AD1, 0xE0D24, 0x624AA, 0xDCAFF, 0xDAB80, 0xDCAF7, 0xDAB7E, 0xDAB7F};

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
        return aDefault;
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

inline bool IsActor(const char* acpWhat, const Actor* apActor) noexcept
{
    return Ask<bool>("Actor", acpWhat, false, apActor);
}

inline bool IsVariable(const Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    return Ask<bool, Actor, BSFixedString*>("ObjectReference", "GetAnimationVariableBool", false, apActor, &name);
}

inline bool Tell(Actor* apActor, const char* acpEvent) noexcept
{
    BSFixedString event(acpEvent);
    return apActor->SendAnimationEvent(&event);
}

inline void KeepStill(Actor* apActor, bool aStill) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("Actor", "SetDontMove"))
    {
        const PapyrusFunction<void, Actor, bool> cFunction(pFunction);
        cFunction(apActor, aStill);
    }
}

inline void Stagger(Actor* apActor, float aHard) noexcept
{
    if (apActor->actorState.IsBleedingOut()) // it would shake them out of dying
        return;
    BSFixedString magnitude("staggerMagnitude");
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get("ObjectReference", "SetAnimationVariableFloat"))
    {
        const PapyrusFunction<void, Actor, BSFixedString*, float> cFunction(pFunction);
        cFunction(apActor, &magnitude, std::move(aHard));
    }
    Tell(apActor, "staggerStart");
}

inline std::optional<uint32_t> ServerIdOf(const Actor* apActor) noexcept
{
    auto view = World::Get().view<FormIdComponent>();
    const auto cIt = std::find_if(view.begin(), view.end(), [&](entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == apActor->formID; });
    return cIt == view.end() ? std::nullopt : Utils::GetServerId(*cIt);
}

inline float Width(Actor* apActor) noexcept
{
    const NiPoint3 cMost = apActor->GetBoundMax(), cLeast = apActor->GetBoundMin();
    return std::clamp((cMost.x - cLeast.x + cMost.y - cLeast.y) / 4.f, 10.f, 500.f);
}

inline float Height(Actor* apActor) noexcept
{
    return std::clamp(apActor->GetBoundMax().z, 40.f, 800.f);
}

inline float Wrap(float aAngle) noexcept
{
    return std::remainder(aAngle, 2.f * kPi);
}

inline float Far(const NiPoint3& acOne, const NiPoint3& acOther) noexcept
{
    return std::hypot(acOne.x - acOther.x, acOne.y - acOther.y);
}

// From where they look, -pi to pi
inline float Beside(const Actor* apActor, const NiPoint3& acTo) noexcept
{
    return Wrap(std::atan2(acTo.x - apActor->position.x, acTo.y - apActor->position.y) - apActor->rotation.z);
}

inline NiPoint3 Ahead(const Actor* apActor, float aFar, float aSide = 0.f) noexcept
{
    const float cSin = std::sin(apActor->rotation.z), cCos = std::cos(apActor->rotation.z);
    NiPoint3 at = apActor->position;
    at.x += cSin * aFar + cCos * aSide;
    at.y += cCos * aFar - cSin * aSide;
    return at;
}

inline std::optional<NiPoint3> BoneOf(Actor* apActor, const char* acpName) noexcept
{
    BSFixedString name(acpName);
    NiAVObject* pBone = apActor->GetNiNode() ? apActor->GetNiNode()->GetByName(name) : nullptr;
    if (!pBone)
        return std::nullopt;
    return *reinterpret_cast<const NiPoint3*>(reinterpret_cast<const uint8_t*>(pBone) + kWorldAt);
}

inline bool IsRemotePlayer(Actor* apActor) noexcept
{
    return apActor->GetExtension()->IsRemotePlayer();
}

inline bool IsChild(const Actor* apActor) noexcept
{
    return IsActor("IsChild", apActor);
}

inline bool IsKind(const Actor* apActor, uint32_t aKeyword) noexcept
{
    TESForm* pKeyword = TESForm::GetById(aKeyword);
    return pKeyword && Ask<bool, TESForm>("Form", "HasKeyword", false, static_cast<const TESForm*>(apActor), pKeyword);
}

inline bool IsDragon(const Actor* apActor) noexcept
{
    return IsKind(apActor, 0x35D59);
}

// Horses, bears, cows: nobody wrestles with them
inline bool IsAnimal(const Actor* apActor) noexcept
{
    return IsKind(apActor, 0x13798) || IsKind(apActor, 0x26110);
}

// Tied up, or made to stay where they are: the game never lets them fall, their fall only waits, and until then no blow counts
inline bool IsRestrained(const Actor* apActor) noexcept
{
    return (apActor->actorState.flags1 & ActorState::kLifeState) >> 21 == 6;
}

// Somebody the size of a person, who isn't a child
inline bool CanBeHeld(Actor* apActor) noexcept
{
    const float cHigh = Height(apActor);
    return cHigh < kTallest && cHigh > kShortest && !IsRestrained(apActor) && !apActor->IsDead() && !IsChild(apActor) && !IsDragon(apActor) && !IsAnimal(apActor) && !IsActor("IsOnMount", apActor) && !apActor->actorState.IsInFurniture() &&
           !apActor->actorState.IsBleedingOut() && !IsActor("IsInKillMove", apActor);
}

inline bool IsFirstPerson() noexcept
{
    auto* pCamera = PlayerCamera::Get();
    return pCamera && pCamera->currentState && pCamera->currentState->id == TESCameraState::kFirstPerson;
}

inline void Hear(Actor* apActor, uint32_t aSound) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName(kPlugin);
    TESForm* pSound = pMod && pMod->IsLoaded() ? TESForm::GetById(pMod->GetFormId(aSound)) : nullptr;
    if (pSound && apActor && apActor->GetNiNode())
        Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, apActor);
}

// One of the game's own sounds that only their descriptors are left of: a copy of any sound record, with that one in it instead
inline void Hear(Actor* apActor, Sound aSound, float aLoud = 1.f) noexcept
{
    constexpr uint32_t kSome = 0x5CC66, kIts = 0x5CC65; // a sound record and its descriptor
    constexpr size_t kSize = 0x80;
    struct Copy
    {
        alignas(16) uint8_t Bytes[kSize];
        bool IsMade{};
    };
    static std::array<Copy, kSoundMax> s_copies{};
    static size_t s_at = 0;
    if (!apActor || !apActor->GetNiNode() || aSound >= kSoundMax || aLoud <= 0.f)
        return;
    TESForm* pSome = TESForm::GetById(kSome);
    const TESForm* pIts = TESForm::GetById(kIts);
    TESForm* pWanted = TESForm::GetById(kDescriptors[aSound]);
    if (!pSome || !pIts || !pWanted)
        return;
    if (!s_at)
    {
        for (size_t at = 0x20; at <= 0x60 && !s_at; at += sizeof(void*))
            if (*reinterpret_cast<const TESForm* const*>(reinterpret_cast<const uint8_t*>(pSome) + at) == pIts)
                s_at = at;
        spdlog::info("Martial arts: a sound's descriptor is at {:X}", s_at);
        if (!s_at)
            s_at = 1;
    }
    if (s_at == 1)
        return;
    Copy& copy = s_copies[aSound];
    if (!copy.IsMade)
    {
        std::memcpy(copy.Bytes, pSome, s_at + sizeof(void*));
        *reinterpret_cast<TESForm**>(copy.Bytes + s_at) = pWanted;
        copy.IsMade = true;
    }
    auto* pSound = reinterpret_cast<TESForm*>(copy.Bytes);
    const int32_t cInstance = Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, apActor);
    if (cInstance && aLoud < 0.99f)
    {
        if (const void* pVolume = World::Get().ctx().at<PapyrusService>().Get("Sound", "SetInstanceVolume"))
        {
            const PapyrusFunction<void, TESForm, int32_t, float> cVolume(pVolume);
            cVolume(nullptr, cInstance, aLoud);
        }
    }
}

// How tall their body is drawn, 1 is the size the animations are made for
inline float SizeOf(const Actor* apActor) noexcept
{
    const auto* pNode = reinterpret_cast<const uint8_t*>(const_cast<Actor*>(apActor)->GetNiNode());
    const float cSize = pNode ? *reinterpret_cast<const float*>(pNode + kWorldAt + 0xC) : 1.f;
    return std::isfinite(cSize) && cSize > 0.3f && cSize < 3.f ? cSize : 1.f;
}
} // namespace BrawlTools
