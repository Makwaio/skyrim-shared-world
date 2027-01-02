// Part of BattleService.cpp. Enemy commanders who know this player (2/1/2027 08:52). Here it's only seen who of them fights whom, the
// server picks what he says to it and keeps what was between them (server: BattleRivals.inl). Nothing of this changes how anybody fights

namespace
{
constexpr auto kRivalsEvery = 2s, kRivalBlow = 10s;
constexpr auto kRivalShows = 5500ms;
constexpr float kRivalNear = 4000.f;
} // namespace

void BattleService::UpdateRivals(std::chrono::steady_clock::time_point aNow) noexcept
{
    PlayerCharacter* pMe = PlayerCharacter::Get();
    if (aNow < m_nextRivals || !pMe || !m_transport.IsOnline() || SharedCharacter::IsLoadingScreenUp())
        return;
    m_nextRivals = aNow + kRivalsEvery;
    std::erase_if(m_rivalBlows, [&](const auto& acOne) { return aNow - acOne.second > kRivalBlow; });
    const auto cTell = [&](uint32_t aBody, uint32_t aWhom) {
        SendChatMessageRequest request{};
        request.MessageType = ChatMessageType::kGlobalChat; // "!war" is for the server, nobody reads it in the chat
        request.ChatMessage = fmt::format("!war rival {} {}", aBody, aWhom).c_str();
        m_transport.Send(request);
    };
    for (const NotifyBattle::Titled& titled : m_battle.Titles) // only commanders with a name have a title
    {
        Actor* pHim = BodyOf(titled.Id);
        if (!pHim || pHim->IsDead() || !pHim->GetNiNode() || ShackleService::IsBound(pHim->formID))
            continue;
        Actor* pFoe = pHim->IsInCombat() ? pHim->GetCombatTarget() : nullptr;
        const bool cIsMine = pHim->GetExtension() && !pHim->GetExtension()->IsRemote();
        if (Flat(pHim->position, pMe->position) < kRivalNear && !pMe->IsDead() && (pFoe == pMe || m_rivalBlows.count(pHim->formID)))
            cTell(titled.Id, 0);
        else if (cIsMine && pFoe && pFoe != pMe && IsAPlayer(pFoe) && Flat(pHim->position, pFoe->position) < kRivalNear) // the other player's game doesn't always know it
        {
            if (const auto cWhom = ServerIdOf(pFoe->formID))
                cTell(titled.Id, *cWhom);
        }
    }
}

void BattleService::ShowRival(const std::string& acName, const std::string& acLine) noexcept
{
    const auto cNow = Clock::now();
    std::scoped_lock _(m_drawLock);
    m_rivalBanner = {acName, acLine, cNow, cNow + kRivalShows};
}

void BattleService::DrawRival(float aWidth, float aHeight) const noexcept
{
    const auto cNow = Clock::now();
    if (cNow >= m_rivalBanner.Until || m_rivalBanner.Name.empty())
        return;
    const float cIn = std::chrono::duration<float>(cNow - m_rivalBanner.From).count() / 0.4f, cOut = std::chrono::duration<float>(m_rivalBanner.Until - cNow).count() / 0.8f;
    const int cAlpha = static_cast<int>(std::clamp(std::min(cIn, cOut), 0.f, 1.f) * 255.f);
    const auto& io = ImGui::GetIO();
    ImFont* pFont = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : ImGui::GetFont();
    auto* pDrawList = ImGui::GetBackgroundDrawList();
    float y = aHeight * 0.2f; // under the compass and the bar of a battle
    const auto cWrite = [&](const std::string& acText, float aSize, ImU32 aColor) {
        const float cWide = aWidth * 0.6f;
        const ImVec2 cSize = pFont->CalcTextSizeA(aSize, FLT_MAX, cWide, acText.c_str());
        const ImVec2 cAt((aWidth - cSize.x) / 2.f, y);
        pDrawList->AddText(pFont, aSize, ImVec2(cAt.x + 2.f, cAt.y + 2.f), IM_COL32(0, 0, 0, cAlpha * 9 / 10), acText.c_str(), nullptr, cWide);
        pDrawList->AddText(pFont, aSize, cAt, aColor, acText.c_str(), nullptr, cWide);
        y += cSize.y + aSize * 0.25f;
        return cSize.x;
    };
    const float cLong = cWrite(m_rivalBanner.Name, std::max(26.f, aHeight / 22.f), IM_COL32(236, 216, 170, cAlpha));
    pDrawList->AddLine(ImVec2((aWidth - cLong) / 2.f, y), ImVec2((aWidth + cLong) / 2.f, y), IM_COL32(190, 60, 45, cAlpha), 2.f);
    y += aHeight * 0.012f;
    if (!m_rivalBanner.Line.empty())
        cWrite(m_rivalBanner.Line, std::max(18.f, aHeight / 36.f), IM_COL32(255, 255, 255, cAlpha));
}
