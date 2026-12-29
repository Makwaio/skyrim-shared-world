#include <TiltedOnlinePCH.h>

#include <Services/NpcShows.h>
#include <Services/PapyrusService.h>

#include <Forms/ActorValueInfo.h>
#include <Forms/TESFaction.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <Games/ActorExtension.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <NetImmerse/BSShaderProperty.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <Structs/GridCellCoords.h>
#include <World.h>

#include <filesystem>
#include <fstream>

namespace
{
using namespace std::chrono_literals;

constexpr size_t kMostFlights = 40;
constexpr float kLongest = 180.f;        // seconds one of them may take
constexpr float kAhead = 0.2f;           // it's always on the way to where it should be this much later
constexpr auto kStep = 80ms;             // so often it gets a new aim
constexpr float kTooFar = 9000.f;        // nobody sees that any more
constexpr int32_t kKeyframed = 4;        // moved by us, not by its weight
constexpr uint32_t kRattles = 0x27EB8;   // TRPBoneAlarm
constexpr uint32_t kGuards = 0x86EEE;    // IsGuardFaction
constexpr uint32_t kGuardTalk = 0x2BE3B; // GuardDialogueFaction
constexpr float kShove = 1.5f;           // enough to lose the ground, not enough to fly
constexpr float kLeastHealth = 15.f;     // a cord kills nobody
constexpr auto kGetsUpWithin = 12s;
constexpr uint32_t kRate = 22050;
constexpr float kPi = 3.14159265f;

template <class TReturn, class TType, class... TArgs> TReturn Ask(const char* acpType, const char* acpName, TReturn aDefault, const TType* apThis, TArgs... aArgs) noexcept
{
    const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName);
    if (!pFunction || !apThis)
    {
        if (!pFunction)
            spdlog::error("No Papyrus function {}", acpName);
        return aDefault;
    }
    const PapyrusFunction<TReturn, TType, TArgs...> cFunction(pFunction);
    return cFunction(apThis, std::move(aArgs)...);
}

template <class TType, class... TArgs> void Call(const char* acpType, const char* acpName, const TType* apThis, TArgs... aArgs) noexcept
{
    if (const void* pFunction = World::Get().ctx().at<PapyrusService>().Get(acpType, acpName))
    {
        const PapyrusFunction<void, TType, TArgs...> cFunction(pFunction);
        cFunction(apThis, std::move(aArgs)...);
    }
    else
        spdlog::error("No Papyrus function {}", acpName);
}

glm::vec3 PlaceOf(const TESObjectREFR* apRef) noexcept
{
    return {apRef->position.x, apRef->position.y, apRef->position.z};
}

TESObjectREFR* Put(TESObjectREFR* apWhere, uint32_t aBase) noexcept
{
    TESForm* pBase = TESForm::GetById(aBase);
    return pBase ? Ask<TESObjectREFR*, TESObjectREFR, TESForm*, int32_t, bool, bool>("ObjectReference", "PlaceAtMe", nullptr, apWhere, pBase, 1, false, false) : nullptr;
}

// Where the game keeps the color of somebody's skin. Only what has the shader for skin has one
struct SkinMaterial
{
    virtual ~SkinMaterial();
    virtual void sub_1();
    virtual void sub_2();
    virtual void sub_3();
    virtual void sub_4();
    virtual void sub_5();
    virtual uint32_t GetFeature() const;

    static constexpr uint32_t kSkin = 5;

    uint8_t pad8[0xA0 - 0x8];
    glm::vec3 Tint;
};
static_assert(offsetof(SkinMaterial, Tint) == 0xA0);

constexpr size_t kNameOf = 0x10;    // NiObjectNET
constexpr size_t kShaderOf = 0x128; // BSGeometry, the second of its two properties

// The skin of the hands, and nothing else of them: the parts of a body have names like "MaleHands" and "FemaleHands"
template <class T> void ForEachHand(NiAVObject* apObject, const T& acCallback, int aDepth = 0) noexcept
{
    if (!apObject || aDepth > 24)
        return;
    if (NiNode* pNode = apObject->AsNode())
    {
        for (uint32_t i = 0; pNode->children.data && i < pNode->children.length; ++i)
            ForEachHand(pNode->children[i], acCallback, aDepth + 1);
        return;
    }
    if (!apObject->AsGeometry())
        return;
    const char* cpName = *reinterpret_cast<const char* const*>(reinterpret_cast<const uint8_t*>(apObject) + kNameOf);
    if (!cpName)
        return;
    std::string name(cpName);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char aChar) { return static_cast<char>(std::tolower(aChar)); });
    if (name.find("hand") == std::string::npos)
        return;
    const auto* pShader = *reinterpret_cast<BSShaderProperty* const*>(reinterpret_cast<const uint8_t*>(apObject) + kShaderOf);
    auto* pMaterial = pShader ? static_cast<SkinMaterial*>(pShader->material) : nullptr;
    if (pMaterial && pMaterial->GetFeature() == SkinMaterial::kSkin)
        acCallback(*pMaterial);
}
} // namespace

bool NpcShows::Start(Actor* apHost, const std::string& acWhat) noexcept
{
    if (acWhat.rfind("fly ", 0) == 0)
    {
        if (!Fly(apHost, acWhat))
            spdlog::warn("Can't show {}", acWhat);
        return true;
    }
    uint32_t color = 0, seconds = 0, percent = 0;
    if (std::sscanf(acWhat.c_str(), "fall %u %u", &percent, &seconds) == 2)
    {
        Fall(apHost, std::min(percent, 60u), std::clamp(seconds, 1u, 12u));
        return true;
    }
    if (acWhat == "serves 1" || acWhat == "serves 0")
    {
        Serve(apHost, acWhat.back() == '1');
        return true;
    }
    if (std::sscanf(acWhat.c_str(), "dye %x %u", &color, &seconds) != 2)
        return false;
    auto& dyed = m_dyed[apHost->formID];
    dyed.Color = glm::vec3((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF) / 255.f;
    dyed.Until = Clock::now() + std::chrono::seconds(std::min(seconds, 3600u));
    m_nextPaint = {};
    return true;
}

// Crimes in the Dragonborn's town are its own business: whoever keeps watch there belongs to its law, and to nobody else's. The
// game asks for the two factions of its own when it wants to know who is a guard
void NpcShows::Serve(Actor* apActor, bool aServes) noexcept
{
    const Mod* pMod = ModManager::Get()->GetByName("TogetherDragonbornHome.esp");
    const auto cFaction = [](uint32_t aFormId) { return Cast<TESFaction>(TESForm::GetById(aFormId)); };
    TESFaction* pLaw = pMod && pMod->IsLoaded() ? cFaction(pMod->GetFormId(0x5000)) : nullptr;
    if (!pLaw || Ask<bool, Actor, TESFaction*>("Actor", "IsInFaction", false, apActor, pLaw) == aServes)
        return;
    if (aServes)
    {
        TESFaction* pOld = Ask<TESFaction*, Actor>("Actor", "GetCrimeFaction", nullptr, apActor);
        m_oldLaw[apActor->formID] = pOld;
        if (pOld)
            Call<Actor, TESFaction*>("Actor", "RemoveFromFaction", apActor, pOld);
        Call<Actor, TESFaction*>("Actor", "SetCrimeFaction", apActor, pLaw);
    }
    else
    {
        const auto cOld = m_oldLaw.find(apActor->formID);
        TESFaction* pOld = cOld != m_oldLaw.end() ? cOld->second : nullptr;
        if (pOld)
            apActor->SetFactionRank(pOld, 0);
        Call<Actor, TESFaction*>("Actor", "SetCrimeFaction", apActor, pOld);
        m_oldLaw.erase(apActor->formID);
    }
    for (TESFaction* pFaction : {pLaw, cFaction(pMod->GetFormId(0x5005)), cFaction(kGuards), cFaction(kGuardTalk)})
        if (pFaction && aServes)
            apActor->SetFactionRank(pFaction, 0);
        else if (pFaction)
            Call<Actor, TESFaction*>("Actor", "RemoveFromFaction", apActor, pFaction);
    spdlog::info("{:X} {} the Dragonborn's town", apActor->formID, aServes ? "serves" : "no longer serves");
}

void NpcShows::Fall(Actor* apActor, uint32_t aPercent, uint32_t aSeconds) noexcept
{
    if (apActor->IsDead() || !apActor->GetNiNode())
        return;
    const auto cNow = Clock::now();
    auto& fallen = m_fallen[apActor->formID];
    fallen = {cNow, cNow + std::chrono::seconds(aSeconds)};
    if (TESForm* pRattle = TESForm::GetById(kRattles))
        Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pRattle, apActor);
    if (Ask<bool, Actor>("Actor", "IsOnMount", false, apActor))
    {
        // The horse under them is the closest one
        const ProcessLists* pLists = ProcessLists::Get();
        float closest = 200.f;
        for (uint32_t i = 0; pLists && i < pLists->highActorHandleArray.length; ++i)
        {
            Actor* pHorse = Cast<Actor>(TESObjectREFR::GetByHandle(pLists->highActorHandleArray[i]));
            const float cFar = pHorse && pHorse != apActor && pHorse->IsMount() ? glm::distance(PlaceOf(pHorse), PlaceOf(apActor)) : closest;
            if (cFar < closest)
            {
                closest = cFar;
                fallen.HorseId = pHorse->formID;
            }
        }
        Ask<bool, Actor>("Actor", "Dismount", false, apActor);
        fallen.Next = cNow + 350ms;
    }
    const bool cIsMine = apActor == PlayerCharacter::Get() || (apActor->GetExtension() && !apActor->GetExtension()->IsRemote());
    const float cHas = apActor->GetActorValue(ActorValueInfo::kHealth);
    if (const float cHurts = std::min(apActor->GetActorPermanentValue(ActorValueInfo::kHealth) * aPercent / 100.f, cHas - kLeastHealth); cIsMine && cHurts > 0.f)
        apActor->ForceActorValue(ActorValueOwner::ForceMode::DAMAGE, ActorValueInfo::kHealth, cHas - cHurts); // this sets what is left
    spdlog::info("{:X} walks into a cord and falls, horse {:X}, mine {}, health {:.0f}", apActor->formID, fallen.HorseId, cIsMine, cHas);
}

// The game gets them up again by itself once nobody pushes. Whoever still lies there long after that is helped
void NpcShows::UpdateFallen() noexcept
{
    const auto cNow = Clock::now();
    const auto cShove = [](Actor* apActor) { Call<TESObjectREFR, Actor*, float>("ObjectReference", "PushActorAway", apActor, apActor, kShove); };
    for (auto it = m_fallen.begin(); it != m_fallen.end();)
    {
        auto& fallen = it->second;
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        if (!pActor || pActor->IsDead() || !pActor->GetNiNode())
        {
            it = m_fallen.erase(it);
            continue;
        }
        if (cNow < fallen.Next)
        {
            ++it;
            continue;
        }
        fallen.Next = cNow + 300ms;
        const bool cLies = pActor->actorState.IsKnockedDown();
        if (cNow < fallen.Until)
        {
            if (!cLies)
            {
                cShove(pActor);
                fallen.Next = cNow + 700ms;
            }
            if (!std::exchange(fallen.IsDown, true))
                if (Actor* pHorse = fallen.HorseId ? Cast<Actor>(TESForm::GetById(fallen.HorseId)) : nullptr; pHorse && !pHorse->IsDead() && pHorse->GetNiNode())
                    cShove(pHorse);
            ++it;
            continue;
        }
        if (!cLies || cNow > fallen.Until + 2 * kGetsUpWithin)
        {
            spdlog::info("{:X} is {} after the fall", it->first, cLies ? "still down" : "up again");
            it = m_fallen.erase(it);
            continue;
        }
        if (cNow > fallen.Until + kGetsUpWithin && !std::exchange(fallen.WasHelped, true))
        {
            BSFixedString up("GetUpBegin");
            spdlog::warn("{:X} doesn't get up by itself: {}", it->first, pActor->SendAnimationEvent(&up));
        }
        ++it;
    }
}

bool NpcShows::Fly(Actor* apHost, const std::string& acWhat) noexcept
{
    Flight flight{};
    char flags[9]{}, sound[13]{};
    int read = 0;
    if (std::sscanf(acWhat.c_str(), "fly %x %8s %12s %x %x %f %f %n", &flight.Base, flags, sound, &flight.Shine, &flight.Burst, &flight.Scale, &flight.Hop, &read) != 7 || !read)
        return false;
    for (const char* cpAt = acWhat.c_str() + read; *cpAt;)
    {
        Point point{};
        int used = 0;
        if (std::sscanf(cpAt, "%f,%f,%f,%f%n", &point.At.x, &point.At.y, &point.At.z, &point.When, &used) != 4 || (!flight.Path.empty() && point.When < flight.Path.back().When))
            return false;
        flight.Path.push_back(point);
        cpAt += used;
        if (*cpAt == ';')
            ++cpAt;
        else if (*cpAt)
            return false;
    }
    if (flight.Path.size() < 2 || flight.Path.front().When < 0.f || flight.Path.back().When > kLongest || m_flights.size() >= kMostFlights || !TESForm::GetById(flight.Base))
        return false;
    flight.Host = apHost->formID;
    flight.Flags = flags;
    flight.Sound = sound;
    flight.Scale = std::clamp(flight.Scale, 0.1f, 5.f);
    flight.Began = Clock::now();
    m_flights.push_back(std::move(flight));
    return true;
}

glm::vec3 NpcShows::PlaceAt(const Flight& acFlight, float aTime) noexcept
{
    const auto& path = acFlight.Path;
    if (aTime <= path.front().When)
        return path.front().At;
    for (size_t i = 1; i < path.size(); ++i)
    {
        if (aTime >= path[i].When)
            continue;
        const float cPart = (aTime - path[i - 1].When) / (path[i].When - path[i - 1].When);
        glm::vec3 at = glm::mix(path[i - 1].At, path[i].At, cPart);
        if (path[i - 1].At != path[i].At)
            at.z += acFlight.Hop * 4.f * cPart * (1.f - cPart);
        return at;
    }
    return path.back().At;
}

void NpcShows::Appear(Flight& aFlight) noexcept
{
    auto* pPlayer = PlayerCharacter::Get();
    const glm::vec3 cStart = aFlight.Path.front().At;
    TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    const auto cCoords = GridCellCoords::CalculateGridCellCoords(cStart.x, cStart.y);
    TESObjectCELL* pCell = pWorld ? pWorld->GetCellForMove(cCoords.X, cCoords.Y) : pPlayer->parentCell;
    TESObjectREFR* pRef = pCell ? Put(pPlayer, aFlight.Base) : nullptr;
    if (!pRef)
        return;
    NiPoint3 at;
    at.x = cStart.x;
    at.y = cStart.y;
    at.z = cStart.z;
    pRef->MoveTo(pCell, at);
    if (aFlight.Scale != 1.f)
        Call<TESObjectREFR, float>("ObjectReference", "SetScale", pRef, aFlight.Scale);
    aFlight.Ref = pRef->formID;
}

// Takes away only what is still that thing: the numbers of references made for a moment are given out again
void NpcShows::TakeAway(Flight& aFlight) noexcept
{
    auto* pRef = aFlight.Ref ? Cast<TESObjectREFR>(TESForm::GetById(std::exchange(aFlight.Ref, 0))) : nullptr;
    if (!pRef || pRef->IsDeleted() || !pRef->IsTemporary() || !pRef->baseForm || pRef->baseForm->formID != aFlight.Base)
        return;
    pRef->Disable();
    pRef->Delete();
}

// An arrow with a hole in its head. The game has no such sound, and none that could be played higher or lower
void NpcShows::Whistle(Actor* apActor, int aPitch) noexcept
{
    std::error_code error;
    const auto cFolder = std::filesystem::path("Data") / "Sound" / "Voice" / "SkyrimTogether.esp" / std::to_string(GetCurrentProcessId() % 4);
    std::filesystem::create_directories(cFolder, error);
    const auto cPath = cFolder / fmt::format("note{}.wav", aPitch);
    if (!std::filesystem::exists(cPath, error))
    {
        std::vector<int16_t> samples(kRate * 17 / 10);
        double turn = 0.;
        uint32_t noise = 1;
        for (size_t i = 0; i < samples.size(); ++i)
        {
            const double cTime = static_cast<double>(i) / kRate, cPart = static_cast<double>(i) / samples.size();
            turn += 2. * kPi * aPitch * (1.02 - 0.05 * cPart + 0.006 * std::sin(2. * kPi * 6. * cTime)) / kRate;
            noise = noise * 1664525u + 1013904223u;
            const double cBreath = static_cast<double>(noise >> 16) / 32768. - 1.;
            const double cLoud = std::min(1., cTime * 25.) * std::pow(1. - cPart, 1.5);
            samples[i] = static_cast<int16_t>(11000. * cLoud * (std::sin(turn) + 0.18 * std::sin(2. * turn) + 0.10 * cBreath));
        }
        std::ofstream file(cPath, std::ios::binary | std::ios::trunc);
        const auto put = [&](auto aValue) { file.write(reinterpret_cast<const char*>(&aValue), sizeof(aValue)); };
        const auto cSize = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
        file.write("RIFF", 4);
        put(36u + cSize);
        file.write("WAVEfmt ", 8);
        put(16u);
        put(static_cast<uint16_t>(1));
        put(static_cast<uint16_t>(1));
        put(kRate);
        put(kRate * 2);
        put(static_cast<uint16_t>(2));
        put(static_cast<uint16_t>(16));
        file.write("data", 4);
        put(cSize);
        file.write(reinterpret_cast<const char*>(samples.data()), cSize);
        file.close();
        if (!file)
        {
            spdlog::warn("Can't write {}", cPath.string());
            return;
        }
    }
    Actor::SoundHandle sound{};
    apActor->SpeakSound(cPath.string().c_str(), &sound);
}

void NpcShows::Paint(Actor* apActor, Dyed& aDyed, bool aIsOver) noexcept
{
    int count = 0;
    ForEachHand(
        apActor->GetNiNode(),
        [&](SkinMaterial& aMaterial)
        {
            const bool cIsDyed = glm::distance(aMaterial.Tint, aDyed.Color) < 0.002f;
            if (!cIsDyed && !aIsOver)
            {
                aDyed.Own = aMaterial.Tint;
                if (!std::exchange(aDyed.HasOwn, true))
                    spdlog::info("{:X} has dye on the hands", apActor->formID);
                aMaterial.Tint = aDyed.Color;
            }
            else if (cIsDyed && aIsOver && aDyed.HasOwn)
                aMaterial.Tint = aDyed.Own;
            ++count;
        });
    if (count && aIsOver)
        spdlog::info("{:X} has clean hands again", apActor->formID);
}

void NpcShows::Update() noexcept
{
    const auto cNow = Clock::now();
    auto* pPlayer = PlayerCharacter::Get();
    if (!pPlayer || !pPlayer->parentCell || !pPlayer->GetNiNode())
        return;
    UpdateFallen();

    for (auto it = m_flights.begin(); it != m_flights.end();)
    {
        Flight& flight = *it;
        const float cTime = std::chrono::duration<float>(cNow - flight.Began).count();
        const bool cIsOver = cTime >= flight.Path.back().When;
        const bool cIsFar = glm::distance(PlaceOf(pPlayer), PlaceAt(flight, cTime)) > kTooFar;
        auto* pRef = flight.Ref ? Cast<TESObjectREFR>(TESForm::GetById(flight.Ref)) : nullptr;
        if (cIsOver || cIsFar || (flight.Ref && (!pRef || pRef->IsDeleted())))
        {
            if (cIsOver && pRef && flight.Burst && pRef->GetNiNode())
                Put(pRef, flight.Burst);
            TakeAway(flight);
            it = m_flights.erase(it);
            continue;
        }
        ++it;
        if (cNow < flight.Next || cTime < flight.Path.front().When)
            continue;
        flight.Next = cNow + kStep;
        if (!flight.Ref)
        {
            Appear(flight);
            continue;
        }
        if (!pRef->GetNiNode()) // still being loaded
            continue;
        if (!std::exchange(flight.IsReady, true))
        {
            Call<TESObjectREFR, int32_t, bool>("ObjectReference", "SetMotionType", pRef, kKeyframed, true);
            Call<TESObjectREFR, bool>("ObjectReference", "BlockActivation", pRef, true);
            if (TESForm* pShine = flight.Shine ? TESForm::GetById(flight.Shine) : nullptr)
                Call<TESForm, TESObjectREFR*, float>("EffectShader", "Play", pShine, pRef, flight.Path.back().When - cTime);
            auto* pHost = Cast<Actor>(TESForm::GetById(flight.Host));
            if (flight.Sound[0] == 'n' && pHost && pHost->GetNiNode() && !pHost->IsDead())
                Whistle(pHost, std::clamp(std::atoi(flight.Sound.c_str() + 1), 200, 3000));
            else if (TESForm* pSound = TESForm::GetById(static_cast<uint32_t>(std::strtoul(flight.Sound.c_str(), nullptr, 16))))
                Ask<int32_t, TESForm, TESObjectREFR*>("Sound", "Play", 0, pSound, pRef);
        }
        const auto cHas = [&](char aFlag) { return flight.Flags.find(aFlag) != std::string::npos; };
        const glm::vec3 cIs = PlaceOf(pRef), cAim = PlaceAt(flight, cTime + kAhead), cWay = cAim - PlaceAt(flight, cTime);
        const float cFar = glm::distance(cIs, cAim);
        glm::vec3 turn = glm::degrees(glm::vec3(pRef->rotation.x, pRef->rotation.y, pRef->rotation.z));
        if ((cHas('y') || cHas('p')) && glm::length(glm::vec2(cWay)) > 1.f)
            turn.z = glm::degrees(std::atan2(cWay.x, cWay.y));
        if (cHas('p') && glm::length(cWay) > 1.f)
            turn.x = -glm::degrees(std::asin(std::clamp(cWay.z / glm::length(cWay), -1.f, 1.f)));
        if (cHas('s'))
            turn.z = std::fmod(cTime * 220.f, 360.f);
        if (cHas('b'))
            turn.y = 7.f * std::sin(cTime * 2.4f);
        if (cFar > 0.5f || cHas('s') || cHas('b'))
            Call<TESObjectREFR, float, float, float, float, float, float, float, float>("ObjectReference", "TranslateTo", pRef, cAim.x, cAim.y, cAim.z, turn.x, turn.y, turn.z, std::max(1.f, cFar / kAhead), 0.f);
    }

    if (m_dyed.empty() || cNow < m_nextPaint)
        return;
    m_nextPaint = cNow + 2s; // who changes clothes gets new hands
    for (auto it = m_dyed.begin(); it != m_dyed.end();)
    {
        Actor* pActor = Cast<Actor>(TESForm::GetById(it->first));
        const bool cIsOver = cNow >= it->second.Until;
        if (pActor && pActor->GetNiNode())
            Paint(pActor, it->second, cIsOver);
        it = !pActor || cIsOver ? m_dyed.erase(it) : std::next(it);
    }
}

void NpcShows::Clear() noexcept
{
    for (auto& flight : m_flights)
        TakeAway(flight);
    m_flights.clear();
    for (auto& [formId, dyed] : m_dyed)
        if (Actor* pActor = Cast<Actor>(TESForm::GetById(formId)); pActor && pActor->GetNiNode())
            Paint(pActor, dyed, true);
    m_dyed.clear();
    m_fallen.clear();
    m_oldLaw.clear();
}
