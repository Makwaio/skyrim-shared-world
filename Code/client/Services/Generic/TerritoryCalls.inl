// A part of TerritoryService.cpp: what commanders ask of this player (31/12/2026). A card at the left of the screen with
// Page Up for yes and Page Down for no, a gold ring on the map at every place they are expected at, and End to call for backup
// where they stand. The server hears "!war call ..".
namespace
{
using CallClock = std::chrono::steady_clock;

struct Call
{
    uint32_t Id{};
    uint8_t Is{}, State{}, Side{}, Place{}; // Is as WarAsks::What, State as WarAsks::State
    CallClock::time_point Over{};
    std::string By;
};
std::vector<Call> s_calls; // under m_lock
std::vector<NotifyBattle::Goal> s_goals; // the same, see TerritoryGoals.inl
std::array<bool, 3> s_callKeys{true, true, true};

std::string PlaceNameOf(size_t aPlace) noexcept
{
    if (aPlace < kTerritoryCities.size())
        return kTerritoryCities[aPlace].cpName;
    const auto cSpot = FindSpot(aPlace);
    return cSpot ? std::string(cSpot->Name) : std::string("their place");
}

template <class T> void ReadCalls(const T& acMessage) noexcept
{
    if constexpr (requires { acMessage.Calls; })
    {
        s_calls.clear();
        for (const auto& call : acMessage.Calls)
            s_calls.push_back({call.Id, call.Is, call.State, call.Side, call.Place, CallClock::now() + std::chrono::seconds(call.Seconds), Clean(call.By.c_str())});
    }
}

void DrawCalls(ImDrawList& aList, float aWidth, float aHeight, bool aIsMap) noexcept
{
    if (s_calls.empty())
        return;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const float cBeat = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.f);
    float y = aHeight * 0.30f;
    for (const Call& call : s_calls)
    {
        const bool cIsOpen = call.State == 1;
        const std::string cPlace = PlaceNameOf(call.Place);
        const std::string cWhat = call.Is == 0   ? fmt::format("Join the attack on {}", cPlace)
                                  : call.Is == 1 ? fmt::format("Come to our aid at {}", cPlace)
                                  : call.Is == 2 ? fmt::format("Fall back and defend {}", cPlace)
                                                 : fmt::format("Their men for {}", cPlace);
        const std::string cTitle = Upper(cIsOpen ? fmt::format("{} asks you", call.By) : fmt::format("{} waits for you", call.By));
        const auto cLeft = std::max<long long>(0, std::chrono::ceil<std::chrono::seconds>(call.Over - CallClock::now()).count());
        const std::string cKeys = cIsOpen ? fmt::format("{}: yes    {}: no    {}:{:02}", ModKeys::NameOf(ModKeys::Code(ModKeys::kYes)), ModKeys::NameOf(ModKeys::Code(ModKeys::kNo)), cLeft / 60, cLeft % 60)
                                          : std::string("Marked on your map");
        const float cWide = std::max({cPen.Wide(14.f, cTitle), cPen.Wide(18.f, cWhat), cPen.Wide(13.f, cKeys)}) + 28.f * cU;
        const float cHigh = 66.f * cU, cLeftEdge = 22.f * cU;
        cPen.Plate(cLeftEdge + cWide / 2.f, cWide / 2.f, y, y + cHigh, cIsOpen ? 0.80f : 0.60f);
        cPen.Write(14.f, cLeftEdge + 14.f * cU, y + 19.f * cU, cTitle, IM_COL32(255, 205, 90, 190 + static_cast<int>(65.f * (cIsOpen ? cBeat : 1.f))));
        cPen.Write(18.f, cLeftEdge + 14.f * cU, y + 40.f * cU, cWhat, IM_COL32(245, 238, 222, 255));
        cPen.Write(13.f, cLeftEdge + 14.f * cU, y + 58.f * cU, cKeys, IM_COL32(190, 184, 170, 255));
        y += cHigh + 10.f * cU;

        // On the map: a ring of gold around the place
        if (!aIsMap)
            continue;
        std::optional<std::array<float, 3>> at;
        if (call.Place < kTerritoryCities.size())
            at = std::array<float, 3>{static_cast<float>(kTerritoryCities[call.Place].X), static_cast<float>(kTerritoryCities[call.Place].Y), static_cast<float>(kTerritoryCities[call.Place].Z)};
        else if (const auto cSpot = FindSpot(call.Place))
            at = std::array<float, 3>{static_cast<float>(cSpot->X), static_cast<float>(cSpot->Y), static_cast<float>(cSpot->Z)};
        if (!at)
            continue;
        NiPoint3 world{}, screen{};
        world.x = (*at)[0], world.y = (*at)[1], world.z = (*at)[2];
        if (!HUDMenuUtils::WorldPtToScreenPt3(world, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const ImVec2 cMiddle{aWidth * screen.x, aHeight * (1.f - screen.y)};
        aList.AddCircle(cMiddle, (30.f + 8.f * cBeat) * cU, IM_COL32(0, 0, 0, 160), 48, 6.f * cU);
        aList.AddCircle(cMiddle, (30.f + 8.f * cBeat) * cU, IM_COL32(255, 200, 70, 235), 48, 3.f * cU);
        cPen.Write(14.f, cMiddle.x, cMiddle.y + 58.f * cU, Upper(cIsOpen ? fmt::format("{} asks for you", call.By) : std::string("You are expected")), IM_COL32(255, 214, 120, 255), 0.5f);
    }
}

// Page Up, Page Down and End, whether the map is open or not
void CallKeys(TransportService& aTransport) noexcept
{
    const int s_keys[] = {ModKeys::Code(ModKeys::kYes), ModKeys::Code(ModKeys::kNo), ModKeys::Code(ModKeys::kBackup)};
    for (size_t i = 0; i < s_callKeys.size(); ++i)
    {
        const bool cIsDown = s_keys[i] && IsDown(s_keys[i]);
        if (cIsDown && !std::exchange(s_callKeys[i], true) && aTransport.IsOnline())
        {
            const auto cOpen = std::find_if(s_calls.begin(), s_calls.end(), [](const Call& acOne) { return acOne.State == 1; });
            std::string line;
            if (i == 2)
                line = "!war call backup";
            else if (cOpen != s_calls.end())
                line = fmt::format("!war call {} {}", i == 0 ? "yes" : "no", cOpen->Id);
            if (!line.empty())
            {
                SendChatMessageRequest request;
                request.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
                request.ChatMessage = line.c_str();
                aTransport.Send(request);
            }
        }
        s_callKeys[i] = cIsDown;
    }
}
} // namespace
