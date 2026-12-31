// How the men of an army stand that waits (31/12/2026 14:55, the commands of Age of Empires): in a line, a box, far apart, or in two wings.
// Everybody has a place of his own that he keeps, shields and swords in front, bows, mages and healers behind them, whoever commands ahead of all.

namespace
{
bool ShootsFromBehind(uint8_t aKind) noexcept
{
    const uint8_t cIs = aKind & ~BattleSide::kBetter;
    return cIs == BattleSide::kBow || cIs == BattleSide::kSword || cIs == BattleSide::kMage || cIs == BattleSide::kHealer || (cIs == BattleSide::kEliteBow && aKind != BattleSide::kLord);
}

// Ahead and to the right of where the first of them stand, whoever is most exposed first
std::vector<std::pair<float, float>> PlacesIn(uint8_t aForm, size_t aCount) noexcept
{
    enum : uint8_t { kLine = 1, kBox, kStaggered, kFlank };
    struct Spot
    {
        float Ahead{}, Right{}, Exposed{};
    };
    const float cBeside = aForm == kStaggered ? 260.f : 130.f, cBehind = aForm == kStaggered ? 240.f : 150.f;
    const auto cSquare = static_cast<size_t>(std::ceil(std::sqrt(static_cast<double>(std::max<size_t>(aCount, 1)))));
    const size_t cWide = aForm == kBox ? cSquare : aForm == kStaggered ? size_t{8} : aForm == kFlank ? size_t{6} : std::max<size_t>(10, std::min<size_t>(16, (aCount + 2) / 3));
    std::vector<Spot> spots;
    const auto cBlock = [&](size_t aMen, float aAside) {
        const size_t cRows = (aMen + cWide - 1) / cWide;
        for (size_t i = 0; i < aMen; ++i)
        {
            const size_t cRow = i / cWide, cIn = i % cWide, cHere = std::min(cWide, aMen - cRow * cWide);
            Spot spot;
            spot.Ahead = -cBehind * static_cast<float>(cRow);
            spot.Right = aAside + (static_cast<float>(cIn) - static_cast<float>(cHere - 1) / 2.f) * cBeside + (aForm == kStaggered && cRow % 2 ? cBeside / 2.f : 0.f);
            const float cMiddle = std::abs(spot.Right - aAside);
            if (aForm == kBox) // all around are those who can take it
                spot.Exposed = std::max(std::abs(static_cast<float>(cRow) - static_cast<float>(cRows - 1) / 2.f) * cBeside, cMiddle) - 0.01f * static_cast<float>(cRow);
            else
                spot.Exposed = -10000.f * static_cast<float>(cRow) - cMiddle;
            spots.push_back(spot);
        }
    };
    if (aForm == kFlank)
    {
        cBlock((aCount + 1) / 2, -700.f);
        cBlock(aCount / 2, 700.f);
    }
    else
        cBlock(aCount, 0.f);
    std::stable_sort(spots.begin(), spots.end(), [](const Spot& acA, const Spot& acB) { return acA.Exposed > acB.Exposed; });
    std::vector<std::pair<float, float>> places;
    for (const Spot& spot : spots)
        places.emplace_back(spot.Ahead, spot.Right);
    return places;
}
}

void BattleService::KeepRows() noexcept
{
    constexpr size_t kLeads = 1000; // places of those who command
    std::set<uint32_t> waiting;
    for (const War::Army& army : m_war.GetArmies())
    {
        if (army.Is != War::State::kMarch || !army.Own.Form || !army.Walk.IsOn() || !army.Walk.IsHalting() || army.Walk.AreHiding())
            continue;
        const auto cHead = army.Walk.Head();
        if (!cHead)
            continue;
        waiting.insert(army.Id);
        Rows& rows = m_rows[army.Id];
        if (!rows.Form) // they stay where they stopped, however they move up now
        {
            const BattleRoad& road = army.Walk.GetRoad();
            const double cWay = std::min(army.Walk.GetWay(), road.GetLength() - 300.);
            const auto cFrom = road.At(std::max(cWay, 0.)), cTo = road.At(std::max(cWay, 0.) + 300.);
            rows.At = *cHead;
            rows.Turn = std::atan2(cTo.X - cFrom.X, cTo.Y - cFrom.Y);
        }
        const size_t cMen = std::max<size_t>(army.Walk.GetAlive(), 1);
        if (rows.Form != army.Own.Form || rows.Places.size() < cMen)
        {
            rows.Form = army.Own.Form;
            rows.Places = PlacesIn(rows.Form, cMen);
            rows.Of.clear();
        }
        std::set<uint32_t> here;
        std::vector<const Someone*> unplaced;
        for (const Someone& someone : m_everybody)
        {
            if (!someone.IsSoldier || someone.IsDead || someone.IsLed || someone.IsConjured || !IsMarcher(someone.Tag) || ArmyIdOf(someone.Tag) != army.Id)
                continue;
            here.insert(someone.Id);
            if (!rows.Of.count(someone.Id))
                unplaced.push_back(&someone);
        }
        std::erase_if(rows.Of, [&](const auto& acOne) { return !here.count(acOne.first); });
        std::set<size_t> taken;
        for (const auto& [_, place] : rows.Of)
            taken.insert(place);
        for (const Someone* pOne : unplaced)
        {
            const uint8_t cIs = pOne->Kind & ~BattleSide::kBetter;
            size_t place = 0;
            if (cIs == BattleSide::kCaptain || pOne->Kind == BattleSide::kLord)
            {
                for (place = kLeads; taken.count(place);)
                    ++place;
            }
            else if (ShootsFromBehind(pOne->Kind))
            {
                for (place = rows.Places.size(); place > 0 && taken.count(place - 1);)
                    --place;
                if (!place)
                    continue;
                --place;
            }
            else
            {
                while (place < rows.Places.size() && taken.count(place))
                    ++place;
                if (place == rows.Places.size())
                    continue;
            }
            taken.insert(place);
            rows.Of[pOne->Id] = place;
        }
    }
    std::erase_if(m_rows, [&](const auto& acOne) { return !waiting.count(acOne.first); });
}

void BattleService::TellRows(NotifyBattle::Army& aArmy, uint32_t aId) const noexcept
{
    const auto it = m_rows.find(aId);
    if (it == m_rows.end())
        return;
    const Rows& rows = it->second;
    aArmy.Height = static_cast<int32_t>(rows.At.Z);
    aArmy.Turn = static_cast<int32_t>(std::lround(rows.Turn * 1000.f));
    const float cSin = std::sin(rows.Turn), cCos = std::cos(rows.Turn);
    for (const auto& [id, place] : rows.Of)
    {
        float ahead = 200.f, right = 0.f;
        if (place < rows.Places.size())
            std::tie(ahead, right) = rows.Places[place];
        else // one ahead of the middle, the others to his left and right
            right = 280.f * static_cast<float>((place - 1000 + 1) / 2) * ((place - 1000) % 2 ? 1.f : -1.f);
        aArmy.Rows.push_back({id, static_cast<int32_t>(rows.At.X + cSin * ahead + cCos * right), static_cast<int32_t>(rows.At.Y + cCos * ahead - cSin * right)});
    }
}
