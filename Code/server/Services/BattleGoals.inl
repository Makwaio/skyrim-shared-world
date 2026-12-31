// Part of BattleService.cpp. Where a commander has sent each player (31/12/2026): orders of the War Table, a patrol they walk with, whoever
// waits for them after they said yes, and the commander whose platoon they have joined. Their game shows it on the compass and the map

// The commander whose platoon a player has joined, 0: none. Whoever has built that says so (fix64_guest.py), this works without it
uint32_t BattleService::ChiefOf(const std::string& acAccount) const noexcept
{
    return [&](const auto& acSelf) -> uint32_t {
        if constexpr (requires { acSelf.PlatoonChiefOf(acAccount); })
            return acSelf.PlatoonChiefOf(acAccount);
        else
            return 0u;
    }(*this);
}

// The side they fight for as long as they are with him, whatever they have sworn to. -1: none
int BattleService::GuestOf(const std::string& acAccount) const noexcept
{
    const uint32_t cChief = ChiefOf(acAccount);
    const auto cOfficer = cChief ? m_war.FindOfficer(cChief) : std::nullopt;
    if (cOfficer && cOfficer->Side < BattleSide::All().size())
        return cOfficer->Side;
    // Or they walk with an army and fight under its commander (serve64.py)
    return [&](const auto& acSelf) -> int {
        if constexpr (requires { acSelf.ServesUnder(acAccount); })
        {
            const auto cSide = acSelf.ServesUnder(acAccount);
            return cSide && *cSide < BattleSide::All().size() ? static_cast<int>(*cSide) : -1;
        }
        else
            return -1;
    }(*this);
}

void BattleService::TellGoals(NotifyBattle& aNotify, const Watcher& acPlayer) noexcept
{
    using Goal = NotifyBattle::Goal;
    constexpr size_t kMostGoals = 6;
    constexpr float kWithMen = 3500.f, kWithChief = 8000.f, kRounds = 1024.f; // whoever walks isn't told anew at every step
    const auto cAdd = [&](uint8_t aIs, uint8_t aSide, bool aIsLater, double aX, double aY, uint32_t aMen, const std::string& acPlace, const std::string& acBy) {
        const bool cIsKnown = std::any_of(aNotify.Goals.begin(), aNotify.Goals.end(), [&](const Goal& acOne) { return acOne.Is == aIs && acOne.Place == acPlace.c_str(); });
        if (aNotify.Goals.size() < kMostGoals && !cIsKnown)
            aNotify.Goals.push_back({aIs, aSide, aIsLater, static_cast<int32_t>(aX), static_cast<int32_t>(aY), aMen, acPlace.c_str(), acBy.c_str()});
    };
    const auto cAddPlace = [&](uint8_t aIs, uint8_t aSide, bool aIsLater, size_t aPlace, uint32_t aMen, const std::string& acBy) {
        if (const auto cMiddle = War::MiddleOf(aPlace))
            cAdd(aIs, aSide, aIsLater, cMiddle->X, cMiddle->Y, aMen, War::NameOf(aPlace), acBy);
    };
    const auto cWalks = [&](float aAt) { return std::round(aAt / kRounds) * kRounds; };
    const auto cIsFar = [&](float aX, float aY, float aLeast) { return std::hypot(aX - acPlayer.At.X, aY - acPlayer.At.Y) > aLeast; };

    const int cHis = m_table.SideOf(acPlayer.Account);
    const auto cIsHis = [&](uint8_t aSide) { return cHis >= 0 && (aSide == cHis || m_war.GetRelation(aSide, static_cast<uint8_t>(cHis)) == War::Relation::kAlly); }; // whoever has left takes no orders

    // The newest order first
    const auto& orders = m_war.GetIssued();
    for (auto it = orders.rbegin(); it != orders.rend(); ++it)
    {
        const auto& [order, issued] = *it;
        const War::Command& command = issued.Cmd;
        if (command.To != acPlayer.Account || !cIsHis(command.Side) || issued.Status >= War::Status::kDone || m_war.IsRiding(order)) // or the courier isn't here yet
            continue;
        const std::string cBy = command.Player.empty() ? std::string("your leader") : command.Player == command.To ? std::string("you") : command.Player;
        if (const War::Route* pRoute = command.Route ? m_war.RouteOf(command.Route) : nullptr)
        {
            if (pRoute->Is == War::Route::State::kHome || !pRoute->Men)
                continue;
            if (cIsFar(pRoute->X, pRoute->Y, kWithMen))
                cAdd(Goal::kMeet, command.Side, false, cWalks(pRoute->X), cWalks(pRoute->Y), pRoute->Men, War::NameOf(pRoute->From), cBy);
            const size_t cNext = pRoute->Next < pRoute->Stops.size() ? pRoute->Stops[pRoute->Next].Place : pRoute->From;
            cAddPlace(Goal::kPatrol, command.Side, !aNotify.Goals.empty(), cNext, pRoute->Men, cBy);
            continue;
        }
        const War::Army* pArmy = issued.Army ? m_war.Find(issued.Army) : nullptr;
        if (pArmy && (pArmy->Is > War::State::kSiege || pArmy->Why == War::Purpose::kHome))
            continue;
        const uint32_t cMen = pArmy ? pArmy->Walk.GetAlive() : command.Count;
        bool isLater = false;
        if (pArmy && pArmy->Is == War::State::kMarch && pArmy->Waits > 0.)
        {
            const auto cAt = m_war.WhereIs(pArmy->Id);
            const auto cHome = War::MiddleOf(pArmy->From);
            if (cAt || cHome)
            {
                const float cX = cAt ? cAt->X : static_cast<float>(cHome->X), cY = cAt ? cAt->Y : static_cast<float>(cHome->Y);
                isLater = cIsFar(cX, cY, kWithMen);
                if (isLater)
                    cAdd(Goal::kMeet, command.Side, false, cX, cY, cMen, War::NameOf(pArmy->From), cBy);
            }
        }
        uint8_t is = Goal::kHold;
        switch (command.What)
        {
        case War::Command::Kind::kAttack: is = Goal::kAttack; break;
        case War::Command::Kind::kDefend: is = Goal::kDefend; break;
        case War::Command::Kind::kReinforce: is = Goal::kReinforce; break;
        case War::Command::Kind::kPatrol: is = Goal::kPatrol; break;
        default: break;
        }
        cAddPlace(is, command.Side, isLater, pArmy ? pArmy->To : command.Target, cMen, cBy);
    }

    for (const WarAsks::Mark& mark : m_war.Asks().MarksOf(acPlayer.Account))
    {
        if (mark.Now == WarAsks::State::kAccepted)
            cAddPlace(Goal::kHelp, mark.Side, false, mark.Place, 0, mark.By);
    }

    // The commander whose platoon they are in
    const uint32_t cChief = ChiefOf(acPlayer.Account);
    const auto cOfficer = cChief ? m_war.FindOfficer(cChief) : std::nullopt;
    if (!cOfficer)
        return;
    const std::string cName = m_war.OfficerName(cChief);
    const War::Army* pArmy = cOfficer->Army ? m_war.Find(cOfficer->Army) : nullptr;
    const auto cAt = pArmy ? m_war.WhereIs(pArmy->Id) : std::nullopt;
    bool isLater = false;
    if (cAt && cIsFar(cAt->X, cAt->Y, kWithChief))
    {
        isLater = true;
        cAdd(Goal::kStay, cOfficer->Side, false, cWalks(cAt->X), cWalks(cAt->Y), pArmy->Walk.GetAlive(), cName, cName);
    }
    if (!pArmy)
        cAddPlace(Goal::kHold, cOfficer->Side, false, cOfficer->Home, cOfficer->Men, cName);
    else if (pArmy->Is <= War::State::kSiege)
        cAddPlace(pArmy->Why == War::Purpose::kAttack ? Goal::kAttack : pArmy->Why == War::Purpose::kHome ? Goal::kHold : Goal::kDefend, cOfficer->Side, isLater, pArmy->To, pArmy->Walk.GetAlive(), cName);
}
