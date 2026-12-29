#include <Services/HandsService.h>
#include <Components.h>
#include <GameServer.h>
#include <World.h>

#include <Events/UpdateEvent.h>
#include <Messages/NotifyHands.h>
#include <Messages/RequestHands.h>

#include <algorithm>

namespace
{
constexpr float kTakes = 400.f;  // so close they are when it begins, whoever is led walks the rest of the way
constexpr float kLoses = 900.f;  // further apart for a while and it's over
constexpr auto kApartFor = 6s;
constexpr auto kNotAgain = 8s;   // after one of them let go
} // namespace

HandsService::HandsService(World& aWorld, entt::dispatcher& aDispatcher) noexcept
    : m_world(aWorld)
{
    m_requestConnection = aDispatcher.sink<PacketEvent<RequestHands>>().connect<&HandsService::OnRequest>(this);
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&HandsService::OnUpdate>(this);
}

bool HandsService::AreClose(entt::entity aWho, entt::entity aWhom, float aHowFar) const noexcept
{
    if (aWho == aWhom || !m_world.valid(aWho) || !m_world.valid(aWhom))
        return false;
    const auto* pCharacter = m_world.try_get<CharacterComponent>(aWho);
    const auto* pOther = m_world.try_get<CharacterComponent>(aWhom);
    const auto *pHere = m_world.try_get<CellIdComponent>(aWho), *pThere = m_world.try_get<CellIdComponent>(aWhom);
    const auto *pAt = m_world.try_get<MovementComponent>(aWho), *pTo = m_world.try_get<MovementComponent>(aWhom);
    if (!pCharacter || !pOther || !pHere || !pThere || !pAt || !pTo || pCharacter->IsDead() || pOther->IsDead())
        return false;
    // Outside every square of land is a cell of its own
    const bool cIsOnePlace = pHere->WorldSpaceId ? pHere->WorldSpaceId == pThere->WorldSpaceId : !pThere->WorldSpaceId && pHere->Cell == pThere->Cell;
    return cIsOnePlace && glm::distance(static_cast<const glm::vec3&>(pAt->Position), static_cast<const glm::vec3&>(pTo->Position)) < aHowFar;
}

bool HandsService::AreHolding(entt::entity aWho, entt::entity aWhom) const noexcept
{
    return std::any_of(m_pairs.begin(), m_pairs.end(), [&](const Pair& acPair) { return !acPair.IsOffer && ((acPair.Who == aWho && acPair.Whom == aWhom) || (acPair.Who == aWhom && acPair.Whom == aWho)); });
}

bool HandsService::IsHolding(entt::entity aWho) const noexcept
{
    return std::any_of(m_pairs.begin(), m_pairs.end(), [&](const Pair& acPair) { return !acPair.IsOffer && (acPair.Who == aWho || acPair.Whom == aWho); });
}

void HandsService::Tell(uint8_t aWhat, entt::entity aWho, entt::entity aWhom) const noexcept
{
    NotifyHands notify{};
    notify.What = aWhat;
    notify.Who = World::ToInteger(aWho);
    notify.Whom = World::ToInteger(aWhom);
    if (m_world.valid(aWho))
        GameServer::Get()->SendToPlayersInRange(notify, aWho);
    else if (m_world.valid(aWhom))
        GameServer::Get()->SendToPlayersInRange(notify, aWhom);
}

void HandsService::Begin(const Pair& acPair) noexcept
{
    const auto cIsIt = [&](const auto& acOther) { return acOther.Who == acPair.Who && acOther.Whom == acPair.Whom; };
    std::erase_if(m_pairs, cIsIt); // the offer is taken, the arm stays where it is
    // An offer leaves the other one's hands alone
    if (!acPair.IsOffer)
        LetGo(acPair.Whom);
    LetGo(acPair.Who);
    std::erase_if(m_ended, cIsIt);
    m_pairs.push_back(acPair);
    m_pairs.back().Began = Clock::now();
    Tell(acPair.IsOffer ? NotifyHands::kOffer : acPair.IsLed ? NotifyHands::kLed : NotifyHands::kHold, acPair.Who, acPair.Whom);
    spdlog::info("Hands: {:X} {} {:X}", World::ToInteger(acPair.Who), acPair.IsOffer ? "holds out a hand to" : acPair.IsLed ? "goes hand in hand with" : "and a player hold hands,", World::ToInteger(acPair.Whom));
}

bool HandsService::Take(entt::entity aWho, entt::entity aWhom) noexcept
{
    if (AreHolding(aWho, aWhom))
        return true;
    const auto cNow = Clock::now();
    const bool cIsOver = std::any_of(m_ended.begin(), m_ended.end(), [&](const Ended& acEnded) { return cNow - acEnded.At < kNotAgain && ((acEnded.Who == aWho && acEnded.Whom == aWhom) || (acEnded.Who == aWhom && acEnded.Whom == aWho)); });
    if (cIsOver || !AreClose(aWho, aWhom, kTakes))
        return false;
    Begin({aWho, aWhom, true, false});
    return true;
}

void HandsService::LetGo(entt::entity aWho) noexcept
{
    for (auto it = m_pairs.begin(); it != m_pairs.end();)
    {
        // An offer that somebody gets isn't theirs to take back
        if (it->Who != aWho && (it->IsOffer || it->Whom != aWho))
        {
            ++it;
            continue;
        }
        const Pair cPair = *it;
        it = m_pairs.erase(it);
        m_ended.push_back({cPair.Who, cPair.Whom, Clock::now()});
        Tell(NotifyHands::kLetGo, cPair.Who, cPair.Whom);
        spdlog::info("Hands: {:X} and {:X} let go", World::ToInteger(cPair.Who), World::ToInteger(cPair.Whom));
    }
}

void HandsService::OnRequest(const PacketEvent<RequestHands>& acMessage) noexcept
{
    const RequestHands& cMessage = acMessage.Packet;
    const auto cMe = acMessage.pPlayer->GetCharacter();
    const auto cWho = static_cast<entt::entity>(cMessage.Who);
    if (!cMe || !m_world.valid(*cMe) || !m_world.valid(cWho))
        return;
    if (cMessage.What == RequestHands::kLetGo)
    {
        const auto* pOwner = m_world.try_get<OwnerComponent>(cWho);
        if (cWho == *cMe || (pOwner && pOwner->GetOwner() == acMessage.pPlayer))
            LetGo(cWho);
        return;
    }
    const auto* pCharacter = m_world.try_get<CharacterComponent>(cWho);
    if (cMessage.What != RequestHands::kOffer || !pCharacter || !pCharacter->IsPlayer() || !AreClose(*cMe, cWho, kTakes))
        return;
    // The other one held out a hand first: that's a yes
    const bool cIsYes = std::any_of(m_pairs.begin(), m_pairs.end(), [&](const Pair& acPair) { return acPair.IsOffer && acPair.Who == cWho && acPair.Whom == *cMe; });
    if (cIsYes)
        Begin({cWho, *cMe, false, false});
    else
        Begin({*cMe, cWho, false, true});
}

void HandsService::OnUpdate(const UpdateEvent&) noexcept
{
    const auto cNow = Clock::now();
    if (cNow < m_nextLook)
        return;
    m_nextLook = cNow + 1s;
    std::erase_if(m_ended, [&](const Ended& acEnded) { return cNow - acEnded.At > kNotAgain; });
    std::vector<entt::entity> over;
    for (auto& pair : m_pairs)
    {
        if (pair.IsOffer && cNow - pair.Began > std::chrono::seconds(NotifyHands::kOfferSeconds))
            over.push_back(pair.Who);
        else if (AreClose(pair.Who, pair.Whom, kLoses))
            pair.ApartSince = {};
        else if (pair.ApartSince == Clock::time_point{})
            pair.ApartSince = cNow;
        else if (cNow - pair.ApartSince > kApartFor)
            over.push_back(pair.Who);
    }
    for (const auto cWho : over)
        LetGo(cWho);
}
