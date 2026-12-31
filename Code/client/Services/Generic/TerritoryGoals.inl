// Part of TerritoryService.cpp. Where a commander has sent this player, on the world map (31/12/2026): a gold ring with what is to be done
// there, golden dashes from the player over their waiting men to it, and an arrow at the rim when it lies outside of what the map shows

void TerritoryService::DrawGoals(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    using Goal = NotifyBattle::Goal;
    if (s_goals.empty())
        return;
    constexpr uint32_t kGold = 0xFFC846, kPaleGold = 0xFFE3A0, kPale = 0xF5EEDE;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cBeat = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.f), cMove = static_cast<float>(std::fmod(ImGui::GetTime() * 14., 14.)) * cU;
    // In pixels too when it's outside of the screen
    const auto cAt = [&](float aX, float aY) -> std::optional<ImVec2> {
        NiPoint3 at{}, screen{};
        at.x = aX, at.y = aY, at.z = HeightAt(aX, aY);
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f)
            return std::nullopt;
        return ImVec2(aWidth * screen.x, aHeight * (1.f - screen.y));
    };
    const auto cWay = [&](const ImVec2& acFrom, const ImVec2& acTo, float aAlpha) {
        const ImVec2 cBy(acTo.x - acFrom.x, acTo.y - acFrom.y);
        const float cLong = std::hypot(cBy.x, cBy.y), cEnd = cLong - 26.f * cU, cStep = 14.f * cU;
        for (float way = 6.f * cU - cStep + cMove; way < cEnd; way += cStep)
        {
            const float cOne = std::max(way, 6.f * cU), cTwo = std::min(way + 8.f * cU, cEnd);
            const ImVec2 cA(acFrom.x + cBy.x * cOne / cLong, acFrom.y + cBy.y * cOne / cLong), cB(acFrom.x + cBy.x * cTwo / cLong, acFrom.y + cBy.y * cTwo / cLong);
            if (cTwo <= cOne || std::max(cA.x, cB.x) < 0.f || std::max(cA.y, cB.y) < 0.f || std::min(cA.x, cB.x) > aWidth || std::min(cA.y, cB.y) > aHeight)
                continue;
            aList.AddLine(cA, cB, ToInk(0x000000, 0.65f * aAlpha), 5.4f * cU);
            aList.AddLine(cA, cB, ToInk(kGold, aAlpha), 2.8f * cU);
        }
    };
    const auto cMe = m_world.ctx().at<SharedMapService>().GetOwnSpot();
    const auto cHere = cMe ? cAt(cMe->x, cMe->y) : std::nullopt;
    std::optional<ImVec2> last;
    for (const Goal& goal : s_goals)
    {
        const auto cThere = cAt(static_cast<float>(goal.X), static_cast<float>(goal.Y));
        const auto cFrom = goal.IsLater ? last : cHere;
        last = cThere;
        if (!cThere)
            continue;
        if (cFrom && std::hypot(cThere->x - cFrom->x, cThere->y - cFrom->y) > 40.f * cU)
            cWay(*cFrom, *cThere, goal.IsLater ? 0.55f : 0.95f);
        const float cRim = 46.f * cU, cFloor = 632.f * cU; // the bar with the keys lies below that
        if (cThere->x < 0.f || cThere->y < 0.f || cThere->x > aWidth || cThere->y > cFloor)
        {
            if (goal.IsLater)
                continue;
            const ImVec2 cMid(aWidth / 2.f, aHeight / 2.f), cBy(cThere->x - cMid.x, cThere->y - cMid.y);
            const float cPart = std::min((cMid.x - cRim) / std::max(std::abs(cBy.x), 1.f), ((cBy.y > 0.f ? cFloor - cMid.y : cMid.y) - cRim * 0.6f) / std::max(std::abs(cBy.y), 1.f)), cLong = std::hypot(cBy.x, cBy.y);
            const ImVec2 cTip(cMid.x + cBy.x * cPart, cMid.y + cBy.y * cPart), cGo(cBy.x / cLong, cBy.y / cLong);
            const auto cArrow = [&](float aGrow, uint32_t aColor, float aMuch) {
                const float cAhead = 15.f * cU + aGrow * 1.6f, cBack = 9.f * cU + aGrow, cSide = 11.f * cU + aGrow * 1.3f;
                aList.AddTriangleFilled(ImVec2(cTip.x + cGo.x * cAhead, cTip.y + cGo.y * cAhead), ImVec2(cTip.x - cGo.x * cBack - cGo.y * cSide, cTip.y - cGo.y * cBack + cGo.x * cSide), ImVec2(cTip.x - cGo.x * cBack + cGo.y * cSide, cTip.y - cGo.y * cBack - cGo.x * cSide), ToInk(aColor, aMuch));
            };
            cArrow(2.4f * cU, 0x000000, 0.75f);
            cArrow(0.f, kGold, 0.75f + 0.25f * cBeat);
            cPen.Write(14.f, std::clamp(cTip.x - cGo.x * 70.f * cU, 90.f * cU, aWidth - 90.f * cU), cTip.y - cGo.y * 30.f * cU + 5.f * cU, Upper(goal.Place.c_str()), ToInk(kPaleGold, 1.f), 0.5f);
            continue;
        }
        if (goal.Is == Goal::kHelp)
            continue; // DrawCalls has it
        const float cAlpha = goal.IsLater ? 0.8f : 1.f, cR = (goal.IsLater ? 22.f : 26.f + 6.f * cBeat) * cU;
        aList.AddCircle(*cThere, cR, ToInk(0x000000, 0.65f * cAlpha), 48, 6.f * cU);
        aList.AddCircle(*cThere, cR, ToInk(kGold, 0.95f * cAlpha), 48, 3.f * cU);
        aList.AddCircle(*cThere, cR - 4.4f * cU, ToInk(LineOf(GetTerritorySide(goal.Side)), 0.9f * cAlpha), 48, 2.2f * cU);
        const std::string cWhat = GoalWords(goal), cWho = GoalSource(goal);
        const float cHalf = std::max(cPen.Wide(17.f, cWhat), cPen.Wide(13.f, cWho)) / 2.f + 14.f * cU, cFoot = cThere->y - 40.f * cU;
        cPen.Plate(cThere->x, cHalf, cFoot - 40.f * cU, cFoot, 0.88f * cAlpha);
        cPen.Write(17.f, cThere->x, cFoot - 21.f * cU, cWhat, ToInk(kPaleGold, cAlpha), 0.5f);
        cPen.Write(13.f, cThere->x, cFoot - 6.f * cU, cWho, ToInk(kPale, 0.85f * cAlpha), 0.5f);
    }
}
