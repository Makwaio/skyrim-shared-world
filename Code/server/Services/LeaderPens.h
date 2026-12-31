#pragma once

#include <GameServer.h>
#include <Messages/NotifyDodge.h>
#include <Messages/RequestDodge.h>

#include <algorithm>
#include <array>
#include <cmath>

// The leaders of the sides use the War Table with their own hands (31/12/2026): whoever is near sees them take out the scroll
// and the quill and write, sitting or standing. When they have just given an order, and now and then over their plans.
// Called every two seconds from BattleService::SeeLeaders with what it knows. The players' games show it, see MapHands
class LeaderPens
{
  public:
    static constexpr float kNear = 5000.f;     // some player has to be there
    static constexpr float kStill = 12.f;      // nobody writes while walking
    static constexpr double kStands = 3.;      // seconds in one place first
    static constexpr double kOrder = 26.;      // seconds an order takes them
    static constexpr double kPlansLeast = 25., kPlansMore = 25.;
    static constexpr double kRestsLeast = 50., kRestsMore = 90.;
    static constexpr double kSaysEvery = 3.5;  // the games put it away after nine seconds of silence

    template <class TBodies, class TPlayers, class TLeaders, class TWar, class TRandom>
    void Look(const TBodies& acBodies, const TPlayers& acPlayers, const TLeaders& acLeaders, const TWar& acWar, TRandom& aRandom, double aNow) noexcept
    {
        std::array<uint32_t, kMost> orders{};
        for (const auto& [number, issued] : acWar.GetIssued())
            if (issued.Cmd.Player.empty() && issued.Cmd.Side < kMost)
                orders[issued.Cmd.Side] = std::max(orders[issued.Cmd.Side], number);
        std::uniform_real_distribution<double> some(0., 1.);
        for (size_t i = 0; i < acLeaders.size() && i < kMost; ++i)
        {
            One& one = m_all[i];
            const auto body = std::find_if(acBodies.begin(), acBodies.end(), [&](const auto& acOne) { return acOne.Id == acLeaders[i].Body; });
            const bool cIsThere = body != acBodies.end() && !body->IsDead && std::any_of(acPlayers.begin(), acPlayers.end(), [&](const auto& acPlayer) {
                return acPlayer.World == body->World && (body->World || acPlayer.Cell == body->Cell) && std::hypot(acPlayer.Here.X - body->At.X, acPlayer.Here.Y - body->At.Y) < kNear;
            });
            if (!cIsThere)
            {
                one = {};
                continue;
            }
            if (one.Body != body->Id)
            {
                one = {};
                one.Body = body->Id;
                one.Order = orders[i];
                one.Since = aNow;
                one.Next = aNow + 5. + 25. * some(aRandom);
            }
            if (std::hypot(body->At.X - one.X, body->At.Y - one.Y) > kStill)
                one.Since = aNow;
            one.X = body->At.X;
            one.Y = body->At.Y;
            if (orders[i] != one.Order)
            {
                one.Order = orders[i];
                one.Until = std::max(one.Until, aNow + kOrder);
            }
            else if (aNow >= one.Next)
            {
                one.Until = std::max(one.Until, aNow + kPlansLeast + kPlansMore * some(aRandom));
                one.Next = one.Until + kRestsLeast + kRestsMore * some(aRandom);
            }
            const bool cWrites = aNow < one.Until && aNow - one.Since >= kStands;
            if (cWrites == one.Writes && (!cWrites || aNow - one.Said < kSaysEvery))
                continue;
            if (cWrites != one.Writes)
                spdlog::info("Leader {} {}", i, cWrites ? "takes out the war scroll and writes" : "puts the war scroll away");
            one.Writes = cWrites;
            one.Said = aNow;
            NotifyDodge notify{};
            notify.ActorId = one.Body;
            notify.Where = cWrites ? RequestDodge::kScrollOut : RequestDodge::kPutAway;
            GameServer::Get()->SendToPlayersInRange(notify, static_cast<entt::entity>(one.Body));
        }
    }

  private:
    static constexpr size_t kMost = 32;
    struct One
    {
        uint32_t Body{0xFFFFFFFF}, Order{};
        float X{}, Y{};
        double Since{}, Next{}, Until{}, Said{};
        bool Writes{};
    };
    std::array<One, kMost> m_all{};
};
