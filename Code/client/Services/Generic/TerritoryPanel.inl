// A part of TerritoryService.cpp: the panel of a piece of land. With the colors on, a click on any land opens it, on a controller the right
// one of the four arrows for the land in the middle of the screen. The orders are those of the War Table ("!war map ..."), the server answers
// with a line in the chat, from "War map", and that is written into the panel too.
namespace
{
constexpr float kPanelWide = 344.f, kPanelEdge = 16.f, kPanelLowest = 640.f; // on the stage, below that is the map's own line of keys
constexpr auto kAskedFor = std::chrono::seconds(45);                          // so long nobody can be asked again

enum Device : uint32_t
{
    kKeyboard,
    kMouse,
    kGamepad,
};
// What the game calls them: buttons of the mouse, bits of the gamepad
constexpr uint32_t kMouseLeft = 0;
constexpr uint32_t kPadUp = 0x1, kPadDown = 0x2, kPadLeft = 0x4, kPadRight = 0x8, kPadA = 0x1000, kPadB = 0x2000;

// What the game's menus are told, from powerof3's CommonLibSSE (RE/I/InputEvent.h, RE/B/ButtonEvent.h)
struct PressEvent
{
    void* pSteps;
    uint32_t Device;
    uint32_t Type; // 0 for a button
    PressEvent* pNext;
    void* pName;
    uint32_t Key, pad24;
    float Value;   // 0 when it's let go
    float HeldFor; // 0 when it was just pressed
};
static_assert(offsetof(PressEvent, Key) == 0x20 && offsetof(PressEvent, Value) == 0x28 && sizeof(PressEvent) == 0x30);

// All menus get what the player presses from here. Like the map's own step it's exchanged for ours once
using TProcess = uint32_t(__fastcall*)(MenuControls*, PressEvent* const*, void*);
TProcess RealProcess = nullptr;

uint32_t __fastcall HookProcess(MenuControls* apControls, PressEvent* const* apEvents, void* apSource)
{
    auto& service = World::Get().ctx().at<TerritoryService>();
    std::vector<PressEvent*> all, others;
    for (PressEvent* pEvent = apEvents ? *apEvents : nullptr; pEvent; pEvent = pEvent->pNext)
    {
        all.push_back(pEvent);
        if (pEvent->Type != 0 || pEvent->Device > kGamepad || !service.OnButton(pEvent->Device, pEvent->Key, pEvent->Value > 0.f, pEvent->Value > 0.f && pEvent->HeldFor <= 0.f))
            others.push_back(pEvent);
    }
    if (others.size() == all.size())
        return RealProcess(apControls, apEvents, apSource);
    // The menus get the list without ours, everybody behind them has all of it again
    const auto cLink = [](const std::vector<PressEvent*>& acList) {
        for (size_t i = 0; i < acList.size(); ++i)
            acList[i]->pNext = i + 1 < acList.size() ? acList[i + 1] : nullptr;
    };
    cLink(others);
    PressEvent* const pFirst = others.empty() ? nullptr : others[0];
    const uint32_t cResult = RealProcess(apControls, &pFirst, apSource);
    cLink(all);
    return cResult;
}

bool IsIn(const std::array<float, 4>& acBox, float aX, float aY) noexcept
{
    return acBox[2] > acBox[0] && aX >= acBox[0] && aX <= acBox[2] && aY >= acBox[1] && aY <= acBox[3];
}
} // namespace

void TerritoryService::HookInput() noexcept
{
    constexpr size_t kProcess = 1;
    MenuControls* const pControls = RealProcess ? nullptr : MenuControls::GetInstance();
    if (!pControls)
        return;
    void** const pSteps = *reinterpret_cast<void***>(pControls);
    DWORD before = 0;
    if (!VirtualProtect(pSteps + kProcess, sizeof(void*), PAGE_READWRITE, &before))
        return;
    RealProcess = reinterpret_cast<TProcess>(pSteps[kProcess]);
    pSteps[kProcess] = reinterpret_cast<void*>(&HookProcess);
    VirtualProtect(pSteps + kProcess, sizeof(void*), before, &before);
    spdlog::info("Territories: the land can be clicked now");
}

void TerritoryService::OnChat(const NotifyChatMessageBroadcast& acMessage) noexcept
{
    if (acMessage.MessageType != ChatMessageType::kSystemMessage || std::string_view(acMessage.PlayerName.c_str()) != "War map")
        return;
    std::scoped_lock _(m_lock);
    m_answer.clear();
    std::istringstream lines(acMessage.ChatMessage.c_str());
    for (std::string line; std::getline(lines, line) && m_answer.size() < 8;)
    {
        std::erase_if(line, [](char aLetter) { return aLetter < 0x20 || aLetter > 0x7E; }); // what the font has
        if (!line.empty())
            m_answer.push_back(line);
    }
}

void TerritoryService::MarkFallen(uint8_t aSide, const NiPoint3& acAt) noexcept
{
    constexpr size_t kMostFallen = 80;
    std::scoped_lock _(m_lock);
    m_fallen.push_back({{acAt.x, acAt.y, acAt.z}, aSide});
    if (m_fallen.size() > kMostFallen)
        m_fallen.erase(m_fallen.begin());
}

size_t TerritoryService::PlaceOf(uint8_t aLand) const noexcept
{
    if (aLand < TerritoryField::kHolds)
        return aLand;
    const size_t cIndex = static_cast<size_t>(aLand) - TerritoryField::kFirstPlace;
    return aLand >= TerritoryField::kFirstPlace && cIndex < m_places.size() ? m_places[cIndex]->Hold : static_cast<size_t>(BattleRoad::kPlaces);
}

void TerritoryService::Select(uint8_t aLand) noexcept
{
    m_answer.clear();
    m_row = 0;
    m_pinned = PlaceOf(aLand) >= BattleRoad::kPlaces || m_pinned == aLand ? -1 : aLand;
    if (m_pinned >= 0)
        m_panelOf = aLand;
    m_nextSight = {}; // what do they know of it
}

void TerritoryService::Press(const Button& acButton) noexcept
{
    if (acButton.IsOff)
        return;
    if (acButton.Order.empty())
    {
        m_pinned = -1;
        return;
    }
    const std::string cOrder = acButton.Order; // the button itself is drawn anew at any time
    m_ordered.emplace_back(cOrder, Clock::now() + kAskedFor);
    m_answer.clear();
    SendChatMessageRequest request;
    request.MessageType = ChatMessageType::kGlobalChat;
    request.ChatMessage = cOrder.c_str();
    m_transport.Send(request);
}

bool TerritoryService::IsOnPanel() const noexcept
{
    return !m_isPad && m_pinning > 0.3f && IsIn(m_panel, m_cursor[0] * m_size[0], m_cursor[1] * m_size[1]);
}

bool TerritoryService::OnButton(uint32_t aDevice, uint32_t aKey, bool aIsDown, bool aIsFirst) noexcept
{
    constexpr float kMoves = 0.008f; // of the screen, further than that it's no click any more
    std::scoped_lock _(m_lock);
    const std::pair<uint32_t, uint32_t> cButton{aDevice, aKey};
    if (!aIsFirst)
    {
        const bool cIsHeld = std::find(m_held.begin(), m_held.end(), cButton) != m_held.end();
        if (cIsHeld && aDevice == kMouse && m_isPressed)
        {
            // Whoever pulls the map along gets it back
            const bool cHasMoved = std::abs(m_cursor[0] - m_pressedAt[0]) + std::abs(m_cursor[1] - m_pressedAt[1]) > kMoves;
            if (cHasMoved || !aIsDown)
                m_isPressed = false;
            if (cHasMoved)
            {
                std::erase(m_held, cButton);
                return false;
            }
            if (!aIsDown)
                Select(m_pressedLand);
        }
        if (!aIsDown)
            std::erase(m_held, cButton);
        return cIsHeld;
    }
    std::erase(m_held, cButton);
    m_isPressed = false;
    if (!m_isOpen || m_isCovered || !CanShow() || World::Get().GetOverlayService().GetActive())
        return false;

    bool isOurs = false;
    if (aDevice == kMouse && aKey == kMouseLeft)
    {
        const float cX = m_cursor[0] * m_size[0], cY = m_cursor[1] * m_size[1];
        if (m_pinned >= 0 && IsOnPanel())
        {
            const auto it = std::find_if(m_buttons.begin(), m_buttons.end(), [&](const Button& acButton) { return IsIn(acButton.Box, cX, cY); });
            if (it != m_buttons.end())
                Press(*it);
            isOurs = true; // the map below isn't meant
        }
        else if (m_isOn && !m_isOnMark && (m_aimed != TerritoryField::kNobody || m_pinned >= 0))
        {
            m_isPressed = isOurs = true;
            m_pressedAt = m_cursor;
            m_pressedLand = m_aimed;
        }
    }
    else if (aDevice == kGamepad)
    {
        const int cCount = static_cast<int>(m_buttons.size());
        isOurs = true;
        if (aKey == kPadLeft)
            m_isOn = !m_isOn, m_pinned = -1;
        else if (aKey == kPadRight && m_isOn)
            Select(m_aimed);
        else if (aKey == kPadB && m_pinned >= 0)
            m_pinned = -1;
        else if (aKey == kPadA && m_pinned >= 0 && cCount)
            Press(m_buttons[std::clamp(m_row, 0, cCount - 1)]);
        else if ((aKey == kPadUp || aKey == kPadDown) && m_pinned >= 0 && cCount)
            m_row = (std::clamp(m_row, 0, cCount - 1) + (aKey == kPadUp ? cCount - 1 : 1)) % cCount;
        else if ((aKey == kPadUp || aKey == kPadDown) && m_isOn)
            Choose(aKey == kPadUp ? -1 : 1);
        else
            isOurs = false;
    }
    if (isOurs)
        m_held.push_back(cButton);
    return isOurs;
}

// ---- How it looks ----------------------------------------------------------------------------------------------------------

float TerritoryService::FillPanel(ImDrawList& aList, float aHeight, float aLeft, float aRight, float aTop, float aAlpha) noexcept
{
    constexpr uint32_t kWhite = 0xFFFFFF, kPale = 0xE4E1D8, kGrey = 0xC9C5BB, kGold = 0xF2CE72, kGreen = 0x7FE08C, kRed = 0xFF6A5C;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cMiddle = (aLeft + aRight) / 2.f;
    const size_t cPlace = PlaceOf(m_panelOf);
    if (cPlace >= BattleRoad::kPlaces)
        return aTop;
    const bool cIsCity = cPlace < kTerritoryCities.size();
    const BattleMuster* const pPlace = BattleMuster::At(cPlace);
    const size_t cAt = cIsCity ? cPlace : cPlace >= BattleRoad::kVillages ? kTerritoryCities.size() + cPlace - BattleRoad::kVillages : m_owners.size();
    const uint8_t cOwner = cIsCity ? (cPlace < m_owners.size() ? m_owners[cPlace] : kNoSide) : OwnerOfPlace(m_panelOf - TerritoryField::kFirstPlace);
    const Worth cWorth = cAt < m_cities.size() ? m_cities[cAt] : Worth{};
    const bool cIsCounted = cAt < m_cities.size();

    // What it is and whose
    float y = aTop + 26.f;
    const std::string cName = cIsCity ? kTerritoryCities[cPlace].cpName : pPlace ? NameOfPlace(*pPlace) : std::string();
    const size_t cHold = cIsCity ? cPlace : pPlace ? std::min<size_t>(pPlace->City, kTerritoryCities.size() - 1) : 0;
    const std::string cTitle = Upper(cName), cBelow = fmt::format("{}, {}", kTerritoryCities[cHold].cpHold, cOwner == kNoSide ? std::string("held by nobody") : "held by " + NameOf(cOwner));
    const float cBegin = aLeft + 34.f * cU;
    cPen.Banner(aLeft + 12.f * cU, (aTop + 10.f) * cU, 21.f, cOwner, aAlpha);
    cPen.Write(cPen.Fit(26.f, cTitle, aRight - 24.f * cU - cBegin), cBegin, y * cU, cTitle, ToInk(kWhite, aAlpha));
    y += 17.f;
    cPen.Write(cPen.Fit(15.f, cBelow, aRight - cBegin), cBegin, y * cU, cBelow, ToInk(kGrey, aAlpha));
    // A cross in the corner closes it
    const float cCross = 6.f * cU, cCrossX = aRight - 5.f * cU, cCrossY = (aTop + 17.f) * cU;
    const std::array<float, 4> cClose{cCrossX - 13.f * cU, cCrossY - 13.f * cU, cCrossX + 13.f * cU, cCrossY + 13.f * cU};
    const float cMouseX = m_isPad ? -1.f : m_cursor[0] * m_size[0], cMouseY = m_isPad ? -1.f : m_cursor[1] * m_size[1];
    for (const float cWay : {-1.f, 1.f})
        aList.AddLine(ImVec2(cCrossX - cCross, cCrossY - cWay * cCross), ImVec2(cCrossX + cCross, cCrossY + cWay * cCross), ToInk(kWhite, (IsIn(cClose, cMouseX, cMouseY) ? 1.f : 0.6f) * aAlpha), 1.8f * cU);
    y += 12.f;
    cPen.Rule(aLeft, aRight, y * cU, aAlpha);

    // Of a place that is neither theirs nor a friend's they only know what somebody has seen there
    const bool cIsFriends = m_sworn < kTerritorySides.size() && cOwner != kNoSide && (cOwner == m_sworn || GetBond(m_sworn, cOwner) == Bond::kAlly);
    const bool cIsAnswered = m_knownPlace == cPlace;

    // The three that matter
    if (cIsCounted)
    {
        y += 32.f;
        const std::array<std::tuple<const char*, std::string, uint32_t>, 3> cLarge{{
            {"VILLAGERS", cWorth.PeopleMost ? fmt::format("{}/{}", Count(cWorth.People), Count(cWorth.PeopleMost)) : Count(cWorth.People), kWhite},
            {"GOLD A DAY", !cIsFriends && cOwner != kNoSide && !cWorth.Gold ? std::string("?") : Count(cWorth.Gold), kGold},
            {"SOLDIERS", !cIsFriends && cOwner != kNoSide ? cIsAnswered ? m_knownSoldiers : std::string("...") : cWorth.MostSoldiers >= cWorth.Soldiers && cWorth.MostSoldiers ? fmt::format("{}/{}", Count(cWorth.Soldiers), Count(cWorth.MostSoldiers)) : Count(cWorth.Soldiers), kWhite},
        }};
        const float cPart = (aRight - aLeft) / 3.f;
        for (size_t i = 0; i < cLarge.size(); ++i)
        {
            const auto& [cpWhat, text, color] = cLarge[i];
            const float cX = aLeft + cPart * (static_cast<float>(i) + 0.5f);
            cPen.Write(cPen.Fit(25.f, text, cPart - 6.f * cU), cX, y * cU, text, ToInk(color, aAlpha), 0.5f);
            cPen.Write(12.f, cX, (y + 15.f) * cU, cpWhat, ToInk(kGrey, aAlpha), 0.5f);
            // Somebody died there just now, or has come back
            const Change cChange = i != 1 && (i == 0 || cIsFriends) && cAt < m_changes.size() ? m_changes[cAt][i / 2] : Change{};
            if (const float cAge = std::chrono::duration<float>(Clock::now() - cChange.At).count(); cChange.By && cAge < 6.f)
                cPen.Write(17.f, cX + cPen.Wide(25.f, text) / 2.f + 4.f * cU, (y - 14.f) * cU, Signed(cChange.By), ToInk(cChange.By < 0 ? kRed : 0x7FE08C, std::min(1.f, 6.f - cAge) * aAlpha), 0.5f);
        }
        y += 20.f;
    }
    const auto cLine = [&](const std::string& acWhat, const std::string& acText, uint32_t aColor) {
        y += 21.f;
        cPen.Write(16.f, aLeft, y * cU, acWhat, ToInk(kPale, aAlpha));
        cPen.Write(cPen.Fit(16.f, acText, aRight - aLeft - cPen.Wide(16.f, acWhat) - 12.f * cU), aRight, y * cU, acText, ToInk(aColor, aAlpha), 1.f);
    };
    if (cWorth.NewSoldiers && cIsFriends)
        cLine("New soldiers", Count(cWorth.NewSoldiers) + " a day", kWhite);
    // What their soldiers, couriers, spies and thieves know (31/12/2026)
    for (const NotifySight::Line& line : cIsAnswered ? m_known : std::vector<NotifySight::Line>{})
    {
        using Line = NotifySight::Line;
        const std::string cWhat = Clean(line.What.c_str()), cSays = Clean(line.Says.c_str());
        const bool cIsHead = line.Tone >= Line::kHead;
        const uint32_t cInk = line.Tone == Line::kGold ? kGold : line.Tone == Line::kGreen ? kGreen : line.Tone == Line::kRed ? kRed : line.Tone == Line::kGrey || line.Tone == Line::kHeadGrey ? kGrey : kWhite;
        if (cIsHead)
        {
            y += 9.f;
            cPen.Rule(aLeft, aRight, y * cU, 0.6f * aAlpha);
        }
        y += cIsHead ? 18.f : 18.5f;
        const std::string cLabel = cIsHead ? Upper(cWhat) : cWhat;
        const float cLabelSize = cPen.Fit(cIsHead ? 13.f : 15.f, cLabel, cSays.empty() ? aRight - aLeft : 0.6f * (aRight - aLeft));
        cPen.Write(cLabelSize, aLeft, y * cU, cLabel, ToInk(cIsHead ? kGold : cSays.empty() ? kGrey : kPale, aAlpha));
        if (!cSays.empty())
            cPen.Write(cPen.Fit(cIsHead ? 13.f : 15.f, cSays, aRight - aLeft - cPen.Wide(cLabelSize, cLabel) - 12.f * cU), aRight, y * cU, cSays, ToInk(cInk, aAlpha), 1.f);
    }
    if (cIsAnswered && !m_known.empty())
    {
        y += 9.f;
        cPen.Rule(aLeft, aRight, y * cU, 0.6f * aAlpha);
    }

    // Its flags. The ones nobody says anything about fly for whoever has the place
    std::vector<Pole> poles;
    for (const Pole& pole : m_poles)
    {
        if (pole.Place == cPlace)
            poles.push_back(pole);
    }
    const uint32_t cFlags = std::min<uint32_t>(poles.empty() ? cWorth.Flags : poles[0].Count, 8);
    if (cFlags)
    {
        y += 27.f;
        const auto cTaken = static_cast<uint32_t>(std::count_if(poles.begin(), poles.end(), [&](const Pole& acPole) { return acPole.Side != cOwner; }));
        const bool cIsRaised = std::any_of(poles.begin(), poles.end(), [](const Pole& acPole) { return acPole.Raises != kNoSide; });
        cPen.Write(16.f, aLeft, y * cU, cTaken ? fmt::format("Flags, {} of {} lost", cTaken, cFlags) : cIsRaised ? "Flags, one is falling" : "Flags to take", ToInk(cTaken || cIsRaised ? kRed : kPale, aAlpha));
        for (uint32_t i = 0; i < cFlags; ++i)
        {
            const auto it = std::find_if(poles.begin(), poles.end(), [&](const Pole& acPole) { return acPole.Index == i; });
            const float cX = aRight - (9.f + 27.f * static_cast<float>(cFlags - 1 - i)) * cU;
            cPen.Banner(cX, (y - 15.f) * cU, 13.f, it == poles.end() ? cOwner : it->Side, aAlpha);
            cPen.Write(11.f, cX - 9.f * cU, (y - 5.f) * cU, std::string(1, static_cast<char>('A' + i)), ToInk(kGrey, aAlpha), 1.f);
            if (it == poles.end() || it->Raises == kNoSide)
                continue;
            // How far the other one is
            const TerritorySide& side = GetTerritorySide(it->Raises);
            const float cHalf = 9.f * cU, cY = (y + 7.f) * cU;
            aList.AddRectFilled(ImVec2(cX - cHalf, cY), ImVec2(cX + cHalf, cY + 4.f * cU), ToInk(0x000000, 0.8f * aAlpha));
            aList.AddRectFilled(ImVec2(cX - cHalf, cY), ImVec2(cX - cHalf + 2.f * cHalf * static_cast<float>(std::min<int>(it->Up, 100)) / 100.f, cY + 4.f * cU), ToInk(side.Fill, aAlpha));
            aList.AddRect(ImVec2(cX - cHalf, cY), ImVec2(cX + cHalf, cY + 4.f * cU), ToInk(side.Edge, 0.8f * aAlpha));
        }
        y += 6.f;
    }

    // Whoever has it, and this player
    const bool cServes = m_sworn < kTerritorySides.size();
    const bool cIsOwn = cServes && cOwner == m_sworn;
    const Bond cBond = cServes && cOwner != kNoSide ? GetBond(m_sworn, cOwner) : Bond::kNeutral;
    if (cOwner < m_standings.size() && m_standings[cOwner])
        cLine("Your standing with them", Signed(*m_standings[cOwner]), *m_standings[cOwner] > 0 ? kGreen : *m_standings[cOwner] < 0 ? kRed : kWhite);
    cLine("You serve", !cServes ? "nobody yet" : cIsOwn || cOwner == kNoSide ? NameOf(m_sworn) : fmt::format("{}, {}", NameOf(m_sworn), cBond == Bond::kAlly ? "their ally" : cBond == Bond::kEnemy ? "their enemy" : "neutral to them"),
          !cServes ? kGrey : cIsOwn || cBond == Bond::kAlly ? kGreen : cBond == Bond::kEnemy ? kRed : kWhite);
    // Their leader, and what he is after
    if (cOwner < BattleLeader::kCount)
        cLine("Their leader", BattleLeader::All()[cOwner].cpName, kWhite);
    std::array<std::string, 3> wants;
    std::array<size_t, 3> many{};
    for (const Wish& wish : m_wishes)
    {
        if (wish.Side != cOwner || wish.What >= wants.size())
            continue;
        const auto cSpot = wish.Place < kTerritoryCities.size() ? std::nullopt : FindSpot(wish.Place);
        const std::string cWhere = wish.What == NotifyBattle::Wish::kGold ? "gold" : wish.Place < kTerritoryCities.size() ? kTerritoryCities[wish.Place].cpName : cSpot ? cSpot->Name : std::string();
        if (!cWhere.empty() && ++many[wish.What] <= 3) // there's no room for more
            wants[wish.What] += (wants[wish.What].empty() ? "" : ", ") + cWhere;
    }
    for (size_t what = 0; what < wants.size(); ++what)
    {
        if (many[what] > 3)
            wants[what] += fmt::format(" +{}", many[what] - 3);
    }
    if (!wants[NotifyBattle::Wish::kTake].empty())
        cLine("They want to take", wants[NotifyBattle::Wish::kTake], kWhite);
    if (!wants[NotifyBattle::Wish::kHold].empty())
        cLine("They want to keep", wants[NotifyBattle::Wish::kHold], kWhite);
    if (!wants[NotifyBattle::Wish::kGold].empty())
        cLine("They need", "gold", kGold);

    // Who fights for it
    y += 11.f;
    cPen.Rule(aLeft, aRight, y * cU, aAlpha);
    const auto cFight = std::find_if(m_fights.begin(), m_fights.end(), [&](const Fight& acFight) { return acFight.City == cPlace; });
    Fight fight = cFight == m_fights.end() ? Fight{} : *cFight;
    if (cFight == m_fights.end()) // only who and when is known
    {
        for (const Threat& threat : m_threats)
        {
            if (threat.City == cPlace)
                fight.Troops.push_back({threat.Side, true, 0, 0, threat.Arrives});
        }
    }
    const bool cIsAttacked = std::any_of(fight.Troops.begin(), fight.Troops.end(), [](const Troop& acTroop) { return acTroop.IsAttacking; });
    if (cIsAttacked)
        y = DrawParties(aList, aHeight, fight, aLeft, aRight, y + 5.f, aAlpha) - 2.f;
    else
    {
        y += 20.f;
        cPen.Write(15.f, aLeft, y * cU, "No attack that you know of", ToInk(kGrey, aAlpha));
    }

    // The orders
    const auto cNow = Clock::now();
    std::erase_if(m_ordered, [&](const auto& acOrder) { return acOrder.second < cNow; });
    const auto cAdd = [&](float aFrom, float aTo, float aHigh, const std::string& acText, const std::string& acOrder, uint8_t aSide) {
        const std::array<float, 4> cBox{aFrom, y * cU, aTo, (y + aHigh) * cU};
        const bool cIsAsked = std::any_of(m_ordered.begin(), m_ordered.end(), [&](const auto& acOne) { return acOne.first == acOrder; });
        const bool cIsUnder = !cIsAsked && (m_isPad ? static_cast<int>(m_buttons.size()) == m_row : IsIn(cBox, cMouseX, cMouseY));
        if (aAlpha > 0.f)
            m_buttons.push_back({cBox, acOrder, cIsAsked});
        aList.AddRectFilled(ImVec2(cBox[0], cBox[1]), ImVec2(cBox[2], cBox[3]), ToInk(0xE8E4DA, (cIsUnder ? 0.24f : 0.07f) * aAlpha));
        aList.AddRect(ImVec2(cBox[0], cBox[1]), ImVec2(cBox[2], cBox[3]), ToInk(0xBBBDBF, (cIsUnder ? 0.95f : cIsAsked ? 0.2f : 0.5f) * aAlpha), 0.f, 0, std::max(1.f, cU));
        const bool cHasBanner = aSide < kTerritorySides.size();
        const std::string cSays = cIsAsked ? "asked" : acText;
        const float cStart = cBox[0] + (cHasBanner ? 25.f : 6.f) * cU, cRoom = cBox[2] - cStart - 6.f * cU, cText = (y + aHigh / 2.f + 5.5f) * cU, cStrong = cIsAsked ? 0.5f : 1.f;
        if (cHasBanner)
        {
            cPen.Banner(cBox[0] + 13.f * cU, (y + aHigh / 2.f - 9.f) * cU, 12.f, aSide, cStrong * aAlpha);
            cPen.Write(cPen.Fit(16.f, cSays, cRoom), cStart, cText, cSays, ToInk(kWhite, cStrong * aAlpha));
        }
        else
            cPen.Write(cPen.Fit(16.f, cSays, cRoom), (cBox[0] + cBox[2]) / 2.f, cText, cSays, ToInk(kWhite, cStrong * aAlpha), 0.5f);
    };
    if (!cServes)
    {
        y += 21.f;
        cPen.Write(14.f, aLeft, y * cU, ("Close the map and press " + ModKeys::NameOf(ModKeys::Code(ModKeys::kWarTable)) + " to serve a side.").c_str(), ToInk(kGold, aAlpha));
    }
    else if (pPlace && pPlace->cpName && cOwner != kNoSide && (cIsOwn || cBond != Bond::kNeutral))
    {
        const bool cIsOurs = cIsOwn || cBond == Bond::kAlly;
        std::vector<uint8_t> allies;
        for (uint8_t side = 0; side < kTerritorySides.size(); ++side)
        {
            if (side != m_sworn && side != cOwner && FindPair(m_sworn, side, m_relations.size()) && GetBond(m_sworn, side) == Bond::kAlly)
                allies.push_back(side);
        }
        constexpr float kHigh = 26.f;
        const float cGap = 6.f * cU;
        if (!allies.empty())
        {
            y += 22.f;
            cPen.Write(15.f, aLeft, y * cU, cIsOurs ? "ASK AN ALLY TO DEFEND IT" : "ASK AN ALLY TO ATTACK IT", ToInk(kGold, aAlpha));
            y += 8.f;
            const size_t cButtons = allies.size() + (allies.size() > 1 ? 1 : 0);
            for (size_t i = 0; i < cButtons; ++i)
            {
                const bool cIsLeft = i % 2 == 0, cIsAlone = cIsLeft && i + 1 == cButtons;
                const std::string cWho = i < allies.size() ? std::string(GetTerritorySide(allies[i]).cpKey) : std::string("all");
                cAdd(cIsLeft ? aLeft : cMiddle + cGap / 2.f, cIsLeft && !cIsAlone ? cMiddle - cGap / 2.f : aRight, kHigh, i < allies.size() ? NameOf(allies[i]) : std::string("All of them"), fmt::format("!war map help {} {}", cWho, pPlace->cpName), i < allies.size() ? allies[i] : kNoSide);
                if (!cIsLeft || cIsAlone)
                    y += kHigh + 6.f;
            }
            y -= 6.f;
        }
        y += 8.f;
        cAdd(aLeft, aRight, kHigh, cIsOurs ? "Send men of my side here" : "Attack with men of my side", fmt::format("!war map send all {}", pPlace->cpName), m_sworn);
        y += kHigh;
        if (!cIsOurs)
        {
            y += 6.f;
            // First what would come of it, then how many go
            if (!m_answer.empty() && m_answer.front().rfind("Capture slaves at ", 0) == 0)
            {
                const float cThird = (aRight - aLeft - 2.f * cGap) / 3.f;
                for (int i = 0; i < 3; ++i)
                {
                    const int cMen = i == 0 ? 10 : i == 1 ? 20 : 40;
                    const float cBegins = aLeft + static_cast<float>(i) * (cThird + cGap);
                    cAdd(cBegins, cBegins + cThird, kHigh, fmt::format("Send {}", cMen), fmt::format("!war map slaves {} {}", cMen, pPlace->cpName), kNoSide);
                }
            }
            else
                cAdd(aLeft, aRight, kHigh, "Capture slaves...", fmt::format("!war map slaves ask {}", pPlace->cpName), m_sworn);
            y += kHigh;
        }
    }
    // What came of it
    if (!m_answer.empty())
        y += 4.f;
    for (const std::string& answer : m_answer)
    {
        for (const std::string& line : cPen.Wrap(14.f, answer, aRight - aLeft, 3))
        {
            y += 16.f;
            cPen.Write(14.f, aLeft, y * cU, line, ToInk(answer.find(" say no") != std::string::npos || answer.find(": ") == std::string::npos ? kPale : kGold, aAlpha));
        }
    }
    if (aAlpha > 0.f)
        m_buttons.push_back({cClose, {}, false});
    return y + 14.f;
}

void TerritoryService::DrawLand(ImDrawList& aList, float aWidth, float aHeight) noexcept
{
    const float cBy = std::min(0.1f, ImGui::GetIO().DeltaTime) * 9.f;
    m_pinning = std::clamp(m_pinning + (m_pinned >= 0 && m_isOn ? cBy : -cBy), 0.f, 1.f);
    if (m_pinning < 0.02f || PlaceOf(m_panelOf) >= BattleRoad::kPlaces)
    {
        m_buttons.clear();
        m_panel = {};
        return;
    }
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cRightEdge = aWidth - 24.f * cU, cLeftEdge = cRightEdge - kPanelWide * cU;
    const float cLeft = cLeftEdge + kPanelEdge * cU, cRight = cRightEdge - kPanelEdge * cU;
    const float cHigh = FillPanel(aList, aHeight, cLeft, cRight, 0.f, 0.f);
    const float cTop = std::max(8.f, std::min(70.f, kPanelLowest - cHigh));
    m_panel = {cLeftEdge, cTop * cU, cRightEdge, (cTop + cHigh) * cU};
    cPen.Frame(m_panel[0], m_panel[1], m_panel[2], m_panel[3], m_pinning);
    m_buttons.clear();
    static_cast<void>(FillPanel(aList, aHeight, cLeft, cRight, cTop, m_pinning));
    DrawArrow(aList);
}

// Our displays lie on top of the game's arrow
void TerritoryService::DrawArrow(ImDrawList& aList) const noexcept
{
    const float cX = m_cursor[0] * m_size[0], cY = m_cursor[1] * m_size[1], cU = m_size[1] / kStage, cSize = 26.f * cU;
    if (m_isPad || cX < m_panel[0] - cSize || cX > m_panel[2] || cY < m_panel[1] - cSize || cY > m_panel[3])
        return;
    const ImVec2 cTip(cX, cY), cLow(cX + 0.38f * cSize, cY + cSize), cInner(cX + 0.45f * cSize, cY + 0.50f * cSize), cFar(cX + cSize, cY + 0.44f * cSize);
    aList.AddTriangleFilled(cTip, cInner, cLow, ToInk(0x14120F, 0.95f));
    aList.AddTriangleFilled(cTip, cFar, cInner, ToInk(0x14120F, 0.95f));
    const ImVec2 cOutline[]{cTip, cFar, cInner, cLow};
    aList.AddPolyline(cOutline, 4, ToInk(0xE8E4DA, 1.f), ImDrawFlags_Closed, std::max(1.f, 1.6f * cU));
}

// A little cross for each man of a platoon, in the color of his side
void TerritoryService::DrawFallen(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const float cU = aHeight / kStage, cR = 5.f * cU;
    for (const Fallen& fallen : m_fallen)
    {
        NiPoint3 at{}, screen{};
        at.x = fallen.At[0], at.y = fallen.At[1], at.z = fallen.At[2];
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const float cX = aWidth * screen.x, cY = aHeight * (1.f - screen.y), cAlpha = GetRoom(cX / cU, aWidth / cU);
        const TerritorySide& side = GetTerritorySide(fallen.Side);
        for (const auto& [color, thick] : {std::pair(0x000000u, 6.4f), std::pair(side.Edge, 4.2f), std::pair(side.Fill, 2.4f)})
        {
            aList.AddLine(ImVec2(cX - cR, cY - cR), ImVec2(cX + cR, cY + cR), ToInk(color, cAlpha), thick * cU);
            aList.AddLine(ImVec2(cX - cR, cY + cR), ImVec2(cX + cR, cY - cR), ToInk(color, cAlpha), thick * cU);
        }
    }
}

bool TerritoryService::TestPanel(const std::string& acWhat, std::istream& aWords) noexcept
{
    int one = 0, two = 0;
    if (acWhat == "select") // the number of a place as BattleRoad counts them. Alone: closes the panel
    {
        std::scoped_lock _(m_lock);
        m_pinned = -1;
        if (!(aWords >> one))
            return true;
        for (size_t id = 0; id < TerritoryField::kIds; ++id)
        {
            if (m_pinned < 0 && id != TerritoryField::kNobody && PlaceOf(static_cast<uint8_t>(id)) == static_cast<size_t>(one))
                Select(static_cast<uint8_t>(id));
        }
        spdlog::info("Territories test: the panel of place {} is land {}", one, m_pinned);
    }
    else if (acWhat == "sworn")
    {
        std::scoped_lock _(m_lock);
        m_sworn = aWords >> one ? static_cast<uint8_t>(one) : kNoSide;
    }
    else if (acWhat == "pole") // place, which, how many, whose, who raises, how far. Alone: none
    {
        std::scoped_lock _(m_lock);
        int numbers[6]{};
        for (int& number : numbers)
        {
            if (!(aWords >> number))
            {
                m_poles.clear();
                return true;
            }
        }
        m_poles.push_back({static_cast<uint8_t>(numbers[0]), static_cast<uint8_t>(numbers[1]), static_cast<uint8_t>(numbers[2]), static_cast<uint8_t>(numbers[3]), static_cast<uint8_t>(numbers[4]), static_cast<uint8_t>(numbers[5])});
    }
    else if (acWhat == "wish") // side, what, place. Alone: none
    {
        std::scoped_lock _(m_lock);
        int place = 0;
        if (aWords >> one >> two >> place)
            m_wishes.push_back({static_cast<uint8_t>(one), static_cast<uint8_t>(two), static_cast<uint8_t>(place)});
        else
            m_wishes.clear();
    }
    else if (acWhat == "leader") // side, how, x, y, minutes. Alone: what is known of all of them
    {
        std::scoped_lock _(m_lock);
        int numbers[5]{};
        for (int& number : numbers)
            aWords >> number;
        if (aWords)
            m_leaders.push_back({static_cast<uint8_t>(std::clamp<int>(numbers[0], 0, BattleLeader::kCount - 1)), static_cast<uint8_t>(numbers[1]), static_cast<float>(numbers[2]), static_cast<float>(numbers[3]), static_cast<uint32_t>(numbers[4])});
        for (const LeaderAt& leader : m_leaders)
            spdlog::info("Territories test: leader {} state {} at {:.0f} {:.0f}, {} min", BattleLeader::All()[leader.Side].cpName, leader.Is, leader.X, leader.Y, leader.Minutes);
    }
    else if (acWhat == "fallen") // side, x, y, z
    {
        NiPoint3 at{};
        aWords >> one >> at.x >> at.y >> at.z;
        MarkFallen(static_cast<uint8_t>(one), at);
    }
    else if (acWhat == "press") // as if that button was clicked, counted from 0
    {
        std::scoped_lock _(m_lock);
        if (aWords >> one && one >= 0 && static_cast<size_t>(one) < m_buttons.size())
        {
            spdlog::info("Territories test: pressing \"{}\"", m_buttons[one].Order);
            Press(Button(m_buttons[one]));
        }
    }
    else if (acWhat == "panel") // what it is and what it can do
    {
        std::scoped_lock _(m_lock);
        spdlog::info("Territories test: panel of land {}, serving {}, {} flags, {} wishes, {} numbers, pointing at {}, on a mark {}, cursor {:.3f} {:.3f}", m_pinned, m_sworn, m_poles.size(), m_wishes.size(), m_cities.size(), m_aimed, m_isOnMark, m_cursor[0], m_cursor[1]);
        for (size_t i = 0; i < m_cities.size(); ++i)
        {
            if (m_cities[i].PeopleMost > m_cities[i].People || i == 9)
                spdlog::info("Territories test: numbers {}: {} of {} villagers, {} of {} soldiers", i, m_cities[i].People, m_cities[i].PeopleMost, m_cities[i].Soldiers, m_cities[i].MostSoldiers);
        }
        for (const Button& button : m_buttons)
            spdlog::info("Territories test: button {:.0f} {:.0f} {:.0f} {:.0f} \"{}\"{}", button.Box[0], button.Box[1], button.Box[2], button.Box[3], button.Order, button.IsOff ? " off" : "");
        for (const std::string& answer : m_answer)
            spdlog::info("Territories test: answer \"{}\"", answer);
    }
    else
        return false;
    return true;
}
