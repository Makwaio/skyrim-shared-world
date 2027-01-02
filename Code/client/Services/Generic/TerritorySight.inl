// Included at the end of TerritoryService.cpp: the soldiers of this war on the map (31/12/2026), as the server lets this player know of
// them (NotifySight), and what the map leaves out while the colors are on: caves, ruins and everything else that has no part in the war.

#include "MovieView.h"

namespace
{
constexpr auto kAsksFor = 1500ms;    // the soldiers, as long as the map is open
constexpr auto kLooksAtMarks = 1s;
constexpr float kMarkReach = 9000.f; // the mark of a place is at most that far from its middle

// Whatever these plugins mark belongs to the war
bool IsOfWarPlugin(uint32_t aFormId) noexcept
{
    static constexpr const char* s_plugins[] = {"TogetherSettlements.esp", "TogetherMarkers.esp", "TogetherPosts.esp"};
    for (const char* cpName : s_plugins)
    {
        const Mod* pMod = ModManager::Get()->GetByName(cpName);
        if (!pMod || !pMod->IsLoaded())
            continue;
        const uint32_t cFirst = pMod->GetFormId(0);
        if (aFormId >= cFirst && aFormId - cFirst < (cFirst >> 24 == 0xFE ? 0x1000u : 0x1000000u))
            return true;
    }
    return false;
}

// What a side sees from its outposts is drawn in its own color and nothing else (31/12 14:09: no white, no black). A bit brighter than its land
// is, so that it shows on that as well. The land of the Thalmor is nearly black, theirs is the gold of their borders
uint32_t LineOf(const TerritorySide& acSide) noexcept
{
    const uint32_t cR = acSide.Fill >> 16 & 0xFF, cG = acSide.Fill >> 8 & 0xFF, cB = acSide.Fill & 0xFF;
    if (std::max({cR, cG, cB}) < 0x30)
        return acSide.Edge;
    const auto cMore = [](uint32_t aPart) { return std::min(aPart * 3 / 2 + 12, 255u); };
    return cMore(cR) << 16 | cMore(cG) << 8 | cMore(cB);
}

constexpr uint32_t Darker(uint32_t aColor) noexcept
{
    return (aColor >> 16 & 0xFF) * 2 / 5 << 16 | (aColor >> 8 & 0xFF) * 2 / 5 << 8 | (aColor & 0xFF) * 2 / 5;
}
} // namespace

// ---- The game's own marks --------------------------------------------------------------------------------------------------

std::vector<bool> TerritoryService::FindOtherMarks(const void* apMap) const noexcept
{
    const OpenMap& map = *static_cast<const OpenMap*>(apMap);
    const size_t cCount = map.pMarks ? std::min(map.MarksCount, 2048u) : 0;
    std::vector<bool> isOther(cCount, false);
    std::vector<const TESObjectREFR*> marks(cCount, nullptr);
    for (size_t i = 0; i < cCount; ++i)
    {
        constexpr uint32_t kMapMarker = 0x10; // quests, players and the mark the player has set are something else
        const TESObjectREFR* const pMark = TESObjectREFR::GetByHandle(map.pMarks[i].Reference);
        if (!pMark || !pMark->baseForm || pMark->baseForm->formID != kMapMarker)
            continue;
        marks[i] = pMark;
        isOther[i] = !m_ownMarks.contains(pMark->formID) && !IsOfWarPlugin(pMark->formID);
    }
    const auto cKeep = [&](float aX, float aY) {
        std::optional<size_t> closest;
        float least = kMarkReach;
        for (size_t i = 0; i < cCount; ++i)
        {
            const float cAway = marks[i] ? std::hypot(marks[i]->position.x - aX, marks[i]->position.y - aY) : least;
            if (cAway < least)
                closest = i, least = cAway;
        }
        if (closest)
            isOther[*closest] = false;
    };
    for (const TerritoryCity& city : kTerritoryCities)
        cKeep(city.X, city.Y);
    for (const BattleMuster& place : BattleMuster::All())
        cKeep(static_cast<float>(place.Middle.X), static_cast<float>(place.Middle.Y));
    return isOther;
}

void TerritoryService::HideMarks(void* apMap) noexcept
{
    OpenMap& map = *static_cast<OpenMap*>(apMap);
    void* const pMovie = static_cast<IMenu*>(apMap)->uiMovie;
    bool isOn = false;
    {
        std::scoped_lock _(m_lock);
        isOn = m_isOn && CanShow();
    }
    const auto cNow = Clock::now();
    // The map makes its marks anew when a quest changes, ten of them for every picture. -1 when it's done
    const auto cNext = MovieView::Read(pMovie, "_root.WorldMap.NextCreateIndex");
    const bool cIsMaking = cNext && *cNext >= 0.;
    if (isOn != m_areMarksHidden || cNow >= m_nextMarks || cIsMaking || m_otherMarks.size() != std::min(map.MarksCount, 2048u))
    {
        const bool cIsNew = isOn != m_areMarksHidden;
        m_nextMarks = cNow + kLooksAtMarks;
        m_otherMarks = FindOtherMarks(apMap);
        size_t hidden = 0;
        for (size_t i = 0; i < m_otherMarks.size() && (isOn || m_areMarksHidden); ++i)
        {
            if (!m_otherMarks[i] || (cIsMaking && i >= static_cast<size_t>(*cNext)))
                continue;
            char path[64];
            std::snprintf(path, sizeof(path), "_root.MarkerClips.Marker%zu._alpha", i);
            MovieView::Write(pMovie, path, isOn ? 0. : 100.);
            // As long as it says that it's still coming, the arrow doesn't open its name either
            std::snprintf(path, sizeof(path), "_root.MarkerClips.Marker%zu._FadingIn", i);
            MovieView::Write(pMovie, path, isOn ? 1. : 0.);
            ++hidden;
        }
        m_areMarksHidden = isOn;
        if (cIsNew)
            spdlog::info("Territories: {} of {} marks on the map {}", hidden, m_otherMarks.size(), isOn ? "left out, they have no part in the war" : "are back");
    }
    // Nobody travels to what isn't there
    if (isOn && map.Chosen >= 0 && static_cast<size_t>(map.Chosen) < m_otherMarks.size() && m_otherMarks[map.Chosen])
        map.Chosen = -1;
}

// ---- The soldiers ----------------------------------------------------------------------------------------------------------

void TerritoryService::AskForSight() noexcept
{
    if (!m_isOpen)
    {
        m_nextSight = {};
        m_sight.clear(), m_posts.clear(), m_ways.clear(), m_plans.clear(), m_open = 0, m_breaches.clear();
        m_known.clear(), m_knownPlace = 255;
        return;
    }
    if (Clock::now() < m_nextSight)
        return;
    m_nextSight = Clock::now() + kAsksFor;
    RequestSight request{};
    if (const size_t cPlace = m_pinned >= 0 ? PlaceOf(static_cast<uint8_t>(m_pinned)) : BattleRoad::kPlaces; cPlace < BattleRoad::kPlaces)
        request.Place = static_cast<uint8_t>(cPlace);
    m_transport.Send(request);
}

void TerritoryService::OnSight(const NotifySight& acMessage) noexcept
{
    std::scoped_lock _(m_lock);
    if (!m_isOpen)
        return;
    if (m_sight.empty() && !acMessage.Units.empty())
    {
        std::array<uint32_t, 10> men{};
        for (const NotifySight::Unit& unit : acMessage.Units)
            men[unit.Is % men.size()] += unit.Men;
        spdlog::info("Territories: {} marks of soldiers. Own platoon {}, own side {} and {} in places, allies {} and {}, enemies {} and {}, others {} and {}", acMessage.Units.size(), men[0], men[1], men[6], men[2], men[7], men[3], men[8], men[4], men[9]);
    }
    if (m_posts.empty() && !acMessage.Posts.empty())
        spdlog::info("Territories: {} outposts with somebody in them", acMessage.Posts.size());
    m_sight.assign(acMessage.Units.begin(), acMessage.Units.end());
    m_posts.assign(acMessage.Posts.begin(), acMessage.Posts.end());
    for (const NotifySight::Leader& leader : acMessage.Leaders)
    {
        if (std::none_of(m_ways.begin(), m_ways.end(), [&](const NotifySight::Leader& acOne) { return acOne.Side == leader.Side; }))
            spdlog::info("Territories: the leader of side {} is seen at {} {}, {} men, {} points ahead, {} behind", leader.Side, leader.X * NotifySight::kStep, leader.Y * NotifySight::kStep, leader.Men, leader.Path.size(), leader.Been.size());
    }
    m_ways.assign(acMessage.Leaders.begin(), acMessage.Leaders.end());
    if (acMessage.Open != m_open)
        spdlog::info("Territories: a spy is with the leaders {:x} (bits), was {:x}. {} plans of theirs are known", acMessage.Open, m_open, acMessage.Plans.size());
    m_open = acMessage.Open;
    m_plans.assign(acMessage.Plans.begin(), acMessage.Plans.end());
    if (acMessage.Place == 255)
        return;
    if (m_knownPlace != acMessage.Place)
    {
        spdlog::info("Territories: of place {} they know {} soldiers", acMessage.Place, acMessage.Soldiers.c_str());
        for (const NotifySight::Line& line : acMessage.Lines)
            spdlog::info("Territories:     {}: {}", line.What.c_str(), line.Says.c_str());
    }
    m_knownPlace = acMessage.Place;
    m_knownSoldiers = Clean(acMessage.Soldiers.c_str());
    m_known.assign(acMessage.Lines.begin(), acMessage.Lines.end());
}

// Dots in the color of their side. The closer the map, the more of them stand by themselves, from far away a company is one dot with a number.
// The player's own men are lighter with a bright hem, enemies have a red one. Who only holds the place where they are is a square below its mark
void TerritoryService::DrawSight(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    using Unit = NotifySight::Unit;
    constexpr uint32_t kWhite = 0xFFFFFF, kPale = 0xE4E1D8, kMineHem = 0xFFF1B8;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cTogether = 11.f * cU;
    struct Group
    {
        float X{}, Y{}; // the middle of them, in pixels
        uint32_t Men{};
        uint8_t Is{}, Side{}, What{};
    };
    std::vector<Group> groups;
    std::map<std::tuple<uint8_t, uint8_t, uint8_t, int, int>, size_t> cells;
    for (const Unit& unit : m_sight)
    {
        const float cX = unit.X * NotifySight::kStep, cY = unit.Y * NotifySight::kStep;
        const auto cAt = OnMap(cX, cY, HeightAt(cX, cY), aWidth, aHeight);
        if (!cAt)
            continue;
        const auto [it, isNew] = cells.try_emplace({unit.Is, unit.Side, unit.What, static_cast<int>(cAt->x / cTogether), static_cast<int>(cAt->y / cTogether)}, groups.size());
        if (isNew)
            groups.push_back({0.f, 0.f, 0, unit.Is, unit.Side, unit.What});
        Group& group = groups[it->second];
        const float cAll = static_cast<float>(group.Men + unit.Men);
        group.X = (group.X * group.Men + cAt->x * unit.Men) / cAll;
        group.Y = (group.Y * group.Men + cAt->y * unit.Men) / cAll;
        group.Men += unit.Men;
    }
    // Friends below, then enemies, their own men on top. Of a kind the larger ones first
    const auto cRank = [](const Group& acOne) {
        static constexpr int s_rank[] = {4, 1, 1, 3, 2};
        if (acOne.What >= Unit::kCheckpoint && acOne.What <= Unit::kAmbush)
            return 6;
        return acOne.Is >= Unit::kPost ? 0 : acOne.What >= Unit::kCourier && acOne.What <= Unit::kTrebuchet ? 5 : s_rank[acOne.Is % 5];
    };
    std::sort(groups.begin(), groups.end(), [&](const Group& acOne, const Group& acOther) { return cRank(acOne) != cRank(acOther) ? cRank(acOne) < cRank(acOther) : acOne.Men > acOther.Men; });
    const std::array<float, 2> cMouse{m_isPad ? aWidth / 2.f : m_cursor[0] * aWidth, m_isPad ? aHeight / 2.f : m_cursor[1] * aHeight};
    const Group* pPointed = nullptr;
    float closest = 11.f * cU;
    for (Group& group : groups)
    {
        const float cAlpha = GetRoom(group.X / cU, aWidth / cU);
        if (cAlpha <= 0.01f)
            continue;
        const TerritorySide& side = GetTerritorySide(group.Side);
        const uint8_t cBond = group.Is % 5;
        if (group.Is >= Unit::kPost)
        {
            group.Y += 17.f * cU; // the game's own mark is above
            const std::string cMen = Count(group.Men);
            const float cHalf = std::max(8.f * cU, cPen.Wide(12.f, cMen) / 2.f + 3.5f * cU), cHigh = 6.5f * cU;
            const auto cBox = [&](float aGrow, uint32_t aColor, float aMuch) { aList.AddRectFilled(ImVec2(group.X - cHalf - aGrow, group.Y - cHigh - aGrow), ImVec2(group.X + cHalf + aGrow, group.Y + cHigh + aGrow), ToInk(aColor, aMuch * cAlpha), 2.f * cU); };
            cBox(2.f * cU, 0x000000, 0.6f);
            cBox(1.f * cU, cBond == Unit::kEnemy ? kEnemyColor : side.Edge, 1.f);
            cBox(0.f, side.Fill, 1.f);
            cPen.Write(12.f, group.X, group.Y + 4.4f * cU, cMen, ToInk(kWhite, cAlpha), 0.5f, 0.7f);
        }
        else if (group.What >= Unit::kCheckpoint && group.What <= Unit::kAmbush)
        {
            // The icon that was put on the War Table, its point where they are to be (01/01/2027)
            static constexpr uint32_t s_fills[] = {0x1F5A33, 0x274A78, 0x6D5416, 0x6E1F1A};
            constexpr uint32_t kGold = 0xD9A945;
            const float cX = group.X, cY = group.Y - 17.f * cU, cR = 8.5f * cU, cLine = 1.7f * cU;
            const ImU32 cInk = ToInk(kPale, cAlpha);
            aList.AddCircleFilled(ImVec2(cX, cY), cR + 2.6f * cU, ToInk(0x000000, 0.85f * cAlpha), 24);
            aList.AddTriangleFilled(ImVec2(cX - 4.f * cU, cY + cR), ImVec2(cX + 4.f * cU, cY + cR), ImVec2(group.X, group.Y), ToInk(kGold, cAlpha));
            aList.AddCircleFilled(ImVec2(cX, cY), cR + 1.4f * cU, ToInk(kGold, cAlpha), 24);
            aList.AddCircleFilled(ImVec2(cX, cY), cR, ToInk(s_fills[group.What - Unit::kCheckpoint], cAlpha), 24);
            const auto cStroke = [&](float aX, float aY, float aToX, float aToY) { aList.AddLine(ImVec2(cX + aX * cU, cY + aY * cU), ImVec2(cX + aToX * cU, cY + aToY * cU), cInk, cLine); };
            if (group.What == Unit::kCheckpoint) // a flag
            {
                cStroke(-3.f, -5.5f, -3.f, 5.5f);
                aList.AddTriangleFilled(ImVec2(cX - 3.f * cU, cY - 5.5f * cU), ImVec2(cX + 5.f * cU, cY - 2.5f * cU), ImVec2(cX - 3.f * cU, cY + 0.5f * cU), cInk);
            }
            else if (group.What == Unit::kGuard) // a shield
                cStroke(-4.5f, -4.5f, 4.5f, -4.5f), cStroke(-4.5f, -4.5f, -4.f, 1.5f), cStroke(4.5f, -4.5f, 4.f, 1.5f), cStroke(-4.f, 1.5f, 0.f, 5.5f), cStroke(4.f, 1.5f, 0.f, 5.5f);
            else if (group.What == Unit::kRounds) // there and back
                cStroke(-5.f, -2.2f, 5.f, -2.2f), cStroke(5.f, -2.2f, 2.2f, -5.f), cStroke(5.f, 2.2f, -5.f, 2.2f), cStroke(-5.f, 2.2f, -2.2f, 5.f);
            else // the way into a cave, and a blade in it
            {
                cStroke(-5.5f, 5.f, -4.5f, -1.5f), cStroke(-4.5f, -1.5f, 0.f, -5.5f), cStroke(0.f, -5.5f, 4.5f, -1.5f), cStroke(4.5f, -1.5f, 5.5f, 5.f);
                cStroke(0.f, -2.f, 0.f, 5.f), cStroke(-2.f, 2.5f, 2.f, 2.5f);
            }
            if (group.Men > 1)
                cPen.Write(12.f, cX + cR + 3.f * cU, cY, Count(group.Men), ToInk(kPale, cAlpha));
        }
        else if (group.What >= Unit::kCourier && group.What <= Unit::kTrebuchet)
        {
            // Not a soldier in a row: a coin with what he is on it
            const float cX = group.X, cY = group.Y, cR = 7.f * cU, cLine = 1.5f * cU;
            const ImU32 cInk = ToInk(kWhite, cAlpha);
            aList.AddCircleFilled(ImVec2(cX, cY), cR + 2.4f * cU, ToInk(0x000000, 0.8f * cAlpha), 24);
            aList.AddCircleFilled(ImVec2(cX, cY), cR + 1.2f * cU, ToInk(cBond == Unit::kEnemy ? kEnemyColor : side.Edge, cAlpha), 24);
            aList.AddCircleFilled(ImVec2(cX, cY), cR, ToInk(side.Fill, cAlpha), 24);
            const auto cStroke = [&](float aX, float aY, float aToX, float aToY) { aList.AddLine(ImVec2(cX + aX * cU, cY + aY * cU), ImVec2(cX + aToX * cU, cY + aToY * cU), cInk, cLine); };
            if (group.What == Unit::kCourier) // a letter
            {
                aList.AddRect(ImVec2(cX - 4.f * cU, cY - 2.8f * cU), ImVec2(cX + 4.f * cU, cY + 2.8f * cU), cInk, 0.f, 0, cLine);
                cStroke(-4.f, -2.8f, 0.f, 0.6f), cStroke(4.f, -2.8f, 0.f, 0.6f);
            }
            else if (group.What == Unit::kSpy) // an eye
            {
                cStroke(-4.6f, 0.f, 0.f, -2.8f), cStroke(0.f, -2.8f, 4.6f, 0.f), cStroke(4.6f, 0.f, 0.f, 2.8f), cStroke(0.f, 2.8f, -4.6f, 0.f);
                aList.AddCircleFilled(ImVec2(cX, cY), 1.4f * cU, cInk, 10);
            }
            else if (group.What == Unit::kThief) // a dagger
                cStroke(-3.4f, 3.4f, 3.8f, -3.8f), cStroke(-3.2f, -0.2f, 0.2f, 3.2f);
            else if (group.What == Unit::kWagon)
            {
                aList.AddRectFilled(ImVec2(cX - 4.2f * cU, cY - 3.f * cU), ImVec2(cX + 4.2f * cU, cY + 1.f * cU), cInk);
                aList.AddCircleFilled(ImVec2(cX - 2.4f * cU, cY + 2.6f * cU), 1.5f * cU, cInk, 10), aList.AddCircleFilled(ImVec2(cX + 2.4f * cU, cY + 2.6f * cU), 1.5f * cU, cInk, 10);
            }
            else if (group.What == Unit::kRam) // a beam under a roof
                cStroke(-4.5f, 1.6f, 4.8f, 1.6f), cStroke(-4.f, -0.6f, 0.f, -3.6f), cStroke(0.f, -3.6f, 4.f, -0.6f);
            else // a trebuchet, its arm up
                cStroke(-3.6f, 3.6f, 0.f, -0.6f), cStroke(3.6f, 3.6f, 0.f, -0.6f), cStroke(-4.2f, 1.6f, 3.8f, -3.8f);
            if (group.Men > 1)
                cPen.Write(12.f, cX + cR + 3.f * cU, cY + 4.f * cU, Count(group.Men), ToInk(kPale, cAlpha));
        }
        else
        {
            const ImVec2 cAt(group.X, group.Y);
            const float cR = (2.7f + 0.75f * std::log2(static_cast<float>(group.Men))) * cU * (cBond == Unit::kMine ? 1.25f : 1.f);
            const auto cDisc = [&](float aSize, uint32_t aColor, float aMuch) { aList.AddCircleFilled(cAt, aSize, ToInk(aColor, aMuch * cAlpha), 20); };
            if (cBond == Unit::kMine)
            {
                cDisc(cR + 5.f * cU, kMineHem, 0.22f);
                cDisc(cR + 2.6f * cU, 0x000000, 0.85f);
                cDisc(cR + 1.5f * cU, kMineHem, 1.f);
                const Rgb cFill = ToRgb(side.Fill);
                aList.AddCircleFilled(cAt, cR, ImGui::ColorConvertFloat4ToU32(ImVec4(cFill.R + (1.f - cFill.R) * 0.3f, cFill.G + (1.f - cFill.G) * 0.3f, cFill.B + (1.f - cFill.B) * 0.3f, cAlpha)), 20);
            }
            else
            {
                cDisc(cR + 2.2f * cU, 0x000000, 0.75f);
                cDisc(cR + 1.1f * cU, cBond == Unit::kEnemy ? kEnemyColor : side.Edge, 1.f);
                cDisc(cR, side.Fill, 1.f);
            }
            if (group.What == Unit::kCommander) // a white point in the middle: here is who leads them
                aList.AddCircleFilled(cAt, std::max(1.6f * cU, cR * 0.36f), ToInk(kWhite, cAlpha), 12);
            if (group.Men >= 5)
                cPen.Write(12.f, cAt.x + cR + 3.f * cU, cAt.y + 4.f * cU, Count(group.Men), ToInk(cBond == Unit::kMine ? kMineHem : kPale, cAlpha));
        }
        const float cFar = std::hypot(group.X - cMouse[0], group.Y - cMouse[1]);
        if (cFar < closest)
            closest = cFar, pPointed = &group;
    }
    if (!pPointed || m_isOnMark || m_pointing > 0.3f)
        return;
    const std::string cWho = pPointed->Is == Unit::kMine ? "Your platoon" : NameOf(pPointed->Side);
    const uint32_t cMen = pPointed->Men;
    static constexpr const char* s_bonds[] = {"", ", your side", ", allies", ", enemies", ""};
    static constexpr const char* s_ones[] = {"soldier", "soldier", "courier", "spy", "thief", "wagon guard", "ram", "trebuchet", "soldier"};
    static constexpr const char* s_many[] = {"soldiers", "soldiers", "couriers", "spies", "thieves", "wagon guards", "rams", "trebuchets", "soldiers"};
    const size_t cKind = std::min<size_t>(pPointed->What, std::size(s_ones) - 1);
    const char* const cpWith = pPointed->What == Unit::kCommander ? " with their commander" : pPointed->What == Unit::kPatrol ? " on patrol" : "";
    static constexpr const char* s_told[] = {" at a checkpoint", " on guard", " on their patrol", " in ambush"};
    const bool cIsTold = pPointed->What >= Unit::kCheckpoint && pPointed->What <= Unit::kAmbush;
    const std::string cWhat = cIsTold ? fmt::format("{} {}{}{}", Count(cMen), cMen == 1 ? "soldier" : "soldiers", s_told[pPointed->What - Unit::kCheckpoint], s_bonds[pPointed->Is % 5]) : fmt::format("{} {}{}{}", Count(cMen), cMen == 1 ? s_ones[cKind] : s_many[cKind], pPointed->Is >= Unit::kPost ? cMen == 1 ? " holds this place" : " hold this place" : cpWith, s_bonds[pPointed->Is % 5]);
    const float cHalf = std::max(cPen.Wide(16.f, cWho), cPen.Wide(15.f, cWhat)) / 2.f + 14.f * cU, cTop = pPointed->Y + 13.f * cU;
    cPen.Plate(pPointed->X, cHalf, cTop, cTop + 40.f * cU, 0.85f);
    cPen.Write(16.f, pPointed->X, cTop + 16.f * cU, cWho, ToInk(kWhite, 1.f), 0.5f);
    cPen.Write(15.f, pPointed->X, cTop + 34.f * cU, cWhat, ToInk(kPale, 1.f), 0.5f);
}

// ---- Lookouts and enemies in the land --------------------------------------------------------------------------------------

// A small cave mouth where soldiers can hide (Hideouts.h), its name when it is pointed at
void TerritoryService::DrawHideouts(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const ImVec2 cMouse(m_isPad ? aWidth / 2.f : m_cursor[0] * aWidth, m_isPad ? aHeight / 2.f : m_cursor[1] * aHeight);
    const Hideout* pPointed = nullptr;
    ImVec2 pointed{};
    float closest = 11.f * cU;
    for (const Hideout& cave : Hideout::All())
    {
        const auto cAt = OnMap(cave.X, cave.Y, cave.Z, aWidth, aHeight);
        const float cAlpha = cAt ? 0.9f * m_strength * GetRoom(cAt->x / cU, aWidth / cU) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        const auto cMouth = [&](float aWide, float aHigh, uint32_t aColor) {
            const ImU32 cInk = ToInk(aColor, cAlpha);
            const float cFloor = cAt->y + 5.f * cU;
            aList.AddCircleFilled(ImVec2(cAt->x, cFloor - aHigh + aWide), aWide, cInk, 16);
            aList.AddRectFilled(ImVec2(cAt->x - aWide, cFloor - aHigh + aWide), ImVec2(cAt->x + aWide, cFloor), cInk);
        };
        cMouth(8.f * cU, 12.5f * cU, 0x14100C);
        cMouth(6.8f * cU, 11.2f * cU, 0x8D8576);
        cMouth(3.4f * cU, 6.5f * cU, 0x0B0A09);
        if (const float cFar = std::hypot(cAt->x - cMouse.x, cAt->y - cMouse.y); cFar < closest)
            closest = cFar, pPointed = &cave, pointed = *cAt;
    }
    if (!pPointed || m_isOnMark || m_pointing > 0.3f)
        return;
    const std::string cName = pPointed->cpName, cWhat = "a cave where soldiers can hide";
    const float cHalf = std::max(cPen.Wide(16.f, cName), cPen.Wide(15.f, cWhat)) / 2.f + 14.f * cU, cTop = pointed.y + 12.f * cU;
    cPen.Plate(pointed.x, cHalf, cTop, cTop + 40.f * cU, 0.85f);
    cPen.Write(16.f, pointed.x, cTop + 16.f * cU, cName, ToInk(0xFFFFFF, 1.f), 0.5f);
    cPen.Write(15.f, pointed.x, cTop + 34.f * cU, cWhat, ToInk(0xE4E1D8, 1.f), 0.5f);
}

// The places where an outpost can stand, at most two in each territory: a grey tower where nobody has built one or nobody is in it that they know
// of, else in the color of who holds it, with a line around everything one sees from up there
void TerritoryService::DrawPosts(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    constexpr uint32_t kWhite = 0xFFFFFF, kPale = 0xE4E1D8;
    const LookoutPlace* pPointed = nullptr;
    const NotifySight::Post* pHeld = nullptr;
    ImVec2 pointed{};
    float closest = 13.f * cU;
    const std::array<float, 2> cMouse{m_isPad ? aWidth / 2.f : m_cursor[0] * aWidth, m_isPad ? aHeight / 2.f : m_cursor[1] * aHeight};
    std::vector<std::pair<const LookoutPlace*, const NotifySight::Post*>> places;
    for (const LookoutPlace& place : LookoutPlace::All())
    {
        const auto it = std::find_if(m_posts.begin(), m_posts.end(), [&](const NotifySight::Post& acPost) { return acPost.GetPlace() == place.Id; });
        places.emplace_back(&place, it == m_posts.end() ? nullptr : &*it);
        const auto cAt = OnMap(static_cast<float>(place.X), static_cast<float>(place.Y), static_cast<float>(place.Z), aWidth, aHeight);
        if (const float cFar = cAt ? std::hypot(cAt->x - cMouse[0], cAt->y - cMouse[1]) : 1e9f; cFar < closest)
            closest = cFar, pPointed = &place, pHeld = places.back().second, pointed = *cAt;
    }
    const auto cEdge = [&](const LookoutPlace& acPlace, uint32_t aColor, float aAlpha) {
        const auto cPoints = LookoutPlace::EdgeOf(acPlace.Id);
        std::vector<ImVec2> line;
        const auto cDraw = [&]() {
            // The broad faint one shows whose sight it is where the land has the same color
            aList.AddPolyline(line.data(), static_cast<int>(line.size()), ToInk(aColor, 0.28f * aAlpha), 0, 10.f * cU);
            aList.AddPolyline(line.data(), static_cast<int>(line.size()), ToInk(aColor, aAlpha), 0, 3.2f * cU);
            line.clear();
        };
        for (size_t i = 0; i <= cPoints.size() && !cPoints.empty(); ++i)
        {
            const auto cX = static_cast<float>(cPoints[i % cPoints.size()][0]), cY = static_cast<float>(cPoints[i % cPoints.size()][1]);
            if (const auto cAt = OnMap(cX, cY, HeightAt(cX, cY), aWidth, aHeight))
                line.push_back(*cAt);
            else
                cDraw();
        }
        cDraw();
    };
    for (const auto& [cpPlace, cpHeld] : places)
    {
        if (cpHeld && !cpHeld->IsEmpty())
            cEdge(*cpPlace, LineOf(GetTerritorySide(cpHeld->Side)), 0.95f * m_strength);
    }
    const auto cHolderOf = [&](size_t aPlace) { // m_lock is taken
        const size_t cAt = aPlace < kTerritoryCities.size() ? aPlace : aPlace >= BattleRoad::kVillages ? kTerritoryCities.size() + aPlace - BattleRoad::kVillages : m_owners.size();
        return cAt < m_owners.size() ? m_owners[cAt] : kNoSide;
    };
    const bool cIsPointed = pPointed && !m_isOnMark && m_pointing <= 0.3f;
    if (cIsPointed && (!pHeld || pHeld->IsEmpty()))
        cEdge(*pPointed, LineOf(GetTerritorySide(pHeld ? pHeld->Side : cHolderOf(pPointed->Province))), 0.6f * m_strength); // whoever has that land could see so far
    for (const auto& [cpPlace, cpHeld] : places)
    {
        const auto cAt = OnMap(static_cast<float>(cpPlace->X), static_cast<float>(cpPlace->Y), static_cast<float>(cpPlace->Z), aWidth, aHeight);
        const float cAlpha = cAt ? m_strength * GetRoom(cAt->x / cU, aWidth / cU) * (cpHeld || (cIsPointed && cpPlace == pPointed) ? 1.f : 0.75f) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        const float cS = 1.7f * cU;
        const auto cTower = [&](float aGrow, uint32_t aColor, float aMuch) {
            const ImU32 cInk = ToInk(aColor, aMuch * cAlpha);
            aList.AddRectFilled(ImVec2(cAt->x - 2.2f * cS - aGrow, cAt->y - 4.f * cS - aGrow), ImVec2(cAt->x + 2.2f * cS + aGrow, cAt->y + 5.f * cS + aGrow), cInk);
            aList.AddRectFilled(ImVec2(cAt->x - 3.6f * cS - aGrow, cAt->y - 7.f * cS - aGrow), ImVec2(cAt->x + 3.6f * cS + aGrow, cAt->y - 3.6f * cS + aGrow), cInk);
        };
        const uint32_t cColor = cpHeld ? LineOf(GetTerritorySide(cpHeld->Side)) : 0x9A9890; // grey: nobody has built there
        cTower(1.4f * cU, Darker(cColor), 0.9f);
        cTower(0.f, cColor, 1.f);
    }
    if (!cIsPointed)
        return;
    const std::string cWho = pHeld ? "Outpost, " + NameOf(pHeld->Side) : "A place for an outpost";
    const std::string cWhat = fmt::format("in {}, {}", LookoutPlace::NameOf(pPointed->Territory), pHeld && pHeld->IsEmpty() ? "nobody keeps watch in it" : "sees two provinces far all around");
    const float cHalf = std::max(cPen.Wide(16.f, cWho), cPen.Wide(15.f, cWhat)) / 2.f + 14.f * cU, cTop = pointed.y + 15.f * cU;
    cPen.Plate(pointed.x, cHalf, cTop, cTop + 40.f * cU, 0.85f);
    cPen.Write(16.f, pointed.x, cTop + 16.f * cU, cWho, ToInk(kWhite, 1.f), 0.5f);
    cPen.Write(15.f, pointed.x, cTop + 34.f * cU, cWhat, ToInk(kPale, 1.f), 0.5f);
}

void TerritoryService::FindBreaches(const std::vector<uint8_t>& acOwners) noexcept
{
    constexpr uint32_t kOverlooked = 15; // Max: more than 15 soldiers
    m_breaches.clear();
    if (m_sworn >= kTerritorySides.size())
        return;
    std::map<uint8_t, std::map<uint8_t, uint32_t>> sides;
    for (const NotifySight::Unit& unit : m_sight)
    {
        if (unit.Bond() != NotifySight::Unit::kEnemy || unit.IsPost() || !unit.Men)
            continue;
        const float cX = unit.X * NotifySight::kStep, cY = unit.Y * NotifySight::kStep;
        const uint8_t cLand = m_pPainter->LandAt(cX, cY), cOwner = cLand < acOwners.size() ? acOwners[cLand] : kNoSide;
        if (cLand == TerritoryField::kNobody || cOwner >= kTerritorySides.size() || (cOwner != m_sworn && GetBond(m_sworn, cOwner) != Bond::kAlly))
            continue;
        Breach& breach = m_breaches[cLand];
        const float cAll = static_cast<float>(breach.Men + unit.Men);
        breach.X = (breach.X * breach.Men + cX * unit.Men) / cAll;
        breach.Y = (breach.Y * breach.Men + cY * unit.Men) / cAll;
        breach.Men += unit.Men;
        sides[cLand][unit.Side] += unit.Men;
    }
    std::erase_if(m_breaches, [&](const auto& acOne) { return acOne.second.Men <= kOverlooked; });
    for (auto& [land, breach] : m_breaches)
        breach.Side = std::max_element(sides[land].begin(), sides[land].end(), [](const auto& acOne, const auto& acOther) { return acOne.second < acOther.second; })->first;
}

void TerritoryService::DrawBreaches(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cBeat = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.5f);
    for (const auto& [land, breach] : m_breaches)
    {
        const auto cAt = OnMap(breach.X, breach.Y, HeightAt(breach.X, breach.Y), aWidth, aHeight);
        const float cAlpha = cAt ? GetRoom(cAt->x / cU, aWidth / cU) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        aList.AddCircle(*cAt, (15.f + 5.f * cBeat) * cU, ToInk(0x000000, 0.6f * cAlpha), 32, 4.f * cU);
        aList.AddCircle(*cAt, (15.f + 5.f * cBeat) * cU, ToInk(kEnemyColor, (1.f - 0.4f * cBeat) * cAlpha), 32, 2.2f * cU);
        const size_t cPlace = PlaceOf(land);
        const BattleMuster* const pPlace = land < TerritoryField::kHolds ? nullptr : BattleMuster::At(cPlace);
        const std::string cWhat = fmt::format("{} {} IN {}", breach.Men, Upper(NameOf(breach.Side)), Upper(pPlace ? NameOfPlace(*pPlace) : cPlace < kTerritoryCities.size() ? std::string(kTerritoryCities[cPlace].cpHold) : std::string("YOUR LAND")));
        const float cHalf = cPen.Wide(14.f, cWhat) / 2.f + 12.f * cU, cFoot = cAt->y - 24.f * cU;
        cPen.Plate(cAt->x, cHalf, cFoot - 20.f * cU, cFoot, 0.85f * cAlpha);
        cPen.Write(14.f, cAt->x, cFoot - 5.5f * cU, cWhat, ToInk(0xFFB3A8, cAlpha), 0.5f);
    }
}

// What those are up to whose leader has a spy beside him: a bow of dashes from where they get ready to where they want to go
void TerritoryService::DrawPlans(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cMove = static_cast<float>(std::fmod(ImGui::GetTime() * 0.35, 1.));
    for (const NotifySight::Plan& plan : m_plans)
    {
        const auto cAt = [&](const NotifySight::Point& acPoint) {
            const float cX = acPoint.X * NotifySight::kStep, cY = acPoint.Y * NotifySight::kStep;
            return OnMap(cX, cY, HeightAt(cX, cY), aWidth, aHeight);
        };
        const auto cFrom = cAt(plan.From), cTo = cAt(plan.To);
        const float cAlpha = cTo ? m_strength * GetRoom(cTo->x / cU, aWidth / cU) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        const TerritorySide& side = GetTerritorySide(plan.Side);
        const bool cIsAttack = plan.Is == NotifySight::Plan::kAttack;
        if (cFrom)
        {
            constexpr int kSteps = 40;
            const ImVec2 cBy(cTo->x - cFrom->x, cTo->y - cFrom->y);
            const auto cOn = [&](float aPart) { // it bends to one side, so that it isn't taken for a road
                const float cBend = 0.16f * 4.f * aPart * (1.f - aPart);
                return ImVec2(cFrom->x + cBy.x * aPart + cBy.y * cBend, cFrom->y + cBy.y * aPart - cBy.x * cBend);
            };
            for (int i = -2; i < kSteps; i += 2)
            {
                const float cOne = std::clamp((i + 2.f * cMove) / kSteps, 0.f, 1.f), cTwo = std::clamp((i + 1.1f + 2.f * cMove) / kSteps, 0.f, 1.f);
                if (cTwo <= cOne)
                    continue;
                aList.AddLine(cOn(cOne), cOn(cTwo), ToInk(0x000000, 0.6f * cAlpha), 5.f * cU);
                aList.AddLine(cOn(cOne), cOn(cTwo), ToInk(cIsAttack ? side.Edge : side.Fill, 0.95f * cAlpha), 2.6f * cU);
            }
        }
        aList.AddCircle(*cTo, 12.f * cU, ToInk(0x000000, 0.7f * cAlpha), 32, 4.6f * cU);
        aList.AddCircle(*cTo, 12.f * cU, ToInk(cIsAttack ? kEnemyColor : side.Edge, cAlpha), 32, 2.4f * cU);
        const std::string cWhen = plan.Minutes == NotifySight::Plan::kUnknown || !plan.Minutes ? std::string{} : fmt::format(" IN {} MIN", plan.Minutes);
        const std::string cWhat = fmt::format("{} {} {} {}{}", plan.Men, Upper(NameOf(plan.Side)), cIsAttack ? "PLAN TO ATTACK" : "GO TO HELP", Upper(plan.Goal.c_str()), cWhen);
        const float cHalf = cPen.Wide(14.f, cWhat) / 2.f + 12.f * cU, cTop = cTo->y + 34.f * cU;
        cPen.Plate(cTo->x, cHalf, cTop, cTop + 20.f * cU, 0.85f * cAlpha);
        cPen.Write(14.f, cTo->x, cTop + 14.5f * cU, cWhat, ToInk(cIsAttack ? 0xFFB3A8 : 0xE8E2D0, cAlpha), 0.5f);
    }
}

// Where the leaders who are seen go next, and where they have come from. Their crowns are drawn by DrawLeaders
void TerritoryService::DrawLeaderWays(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const float cU = Pen(aList, aHeight).Unit;
    const auto cMove = static_cast<float>(std::fmod(ImGui::GetTime() * 14., 14.)) * cU;
    for (const NotifySight::Leader& leader : m_ways)
    {
        const TerritorySide& side = GetTerritorySide(leader.Side);
        const auto cAt = [&](int16_t aX, int16_t aY) {
            const float cX = aX * NotifySight::kStep, cY = aY * NotifySight::kStep;
            return OnMap(cX, cY, HeightAt(cX, cY), aWidth, aHeight);
        };
        // Behind him it fades
        std::optional<ImVec2> last;
        for (size_t i = 0; i <= leader.Been.size(); ++i)
        {
            const auto cNext = i < leader.Been.size() ? cAt(leader.Been[i].X, leader.Been[i].Y) : cAt(leader.X, leader.Y);
            if (last && cNext)
                aList.AddLine(*last, *cNext, ToInk(side.Edge, m_strength * 0.55f * static_cast<float>(i) / static_cast<float>(leader.Been.size() + 1)), 2.f * cU);
            last = cNext;
        }
        // Ahead of him golden dashes run along the road
        last = cAt(leader.X, leader.Y);
        float way = -cMove;
        for (const NotifySight::Point& point : leader.Path)
        {
            const auto cNext = cAt(point.X, point.Y);
            if (last && cNext)
            {
                const ImVec2 cFrom = *last, cBy(cNext->x - cFrom.x, cNext->y - cFrom.y);
                const float cLong = std::hypot(cBy.x, cBy.y);
                for (; way < cLong && cLong > 0.1f; way += 14.f * cU)
                {
                    const float cOne = std::max(way, 0.f) / cLong, cTwo = std::min(way + 8.f * cU, cLong) / cLong;
                    if (cTwo <= cOne)
                        continue;
                    const ImVec2 cA(cFrom.x + cBy.x * cOne, cFrom.y + cBy.y * cOne), cB(cFrom.x + cBy.x * cTwo, cFrom.y + cBy.y * cTwo);
                    aList.AddLine(cA, cB, ToInk(0x000000, 0.6f * m_strength), 4.4f * cU);
                    aList.AddLine(cA, cB, ToInk(0xF2CE72, m_strength), 2.4f * cU);
                }
                way -= cLong;
            }
            last = cNext;
        }
        if (last && !leader.Path.empty()) // where it ends
        {
            aList.AddCircleFilled(*last, 5.f * cU, ToInk(0x000000, 0.7f * m_strength), 16);
            aList.AddCircleFilled(*last, 3.4f * cU, ToInk(0xF2CE72, m_strength), 16);
        }
    }
}
