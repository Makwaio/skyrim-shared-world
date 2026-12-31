#include <TiltedOnlinePCH.h>

#include <Services/SquadWheel.h>
#include <Services/Generic/SquadSigns.inl>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
// Everything is measured on Skyrim's own stage of 1280 by 720
constexpr float kStage = 720.f, kPi = 3.14159265f;
constexpr float kHub = 78.f, kRingIn = 84.f, kRingOut = 116.f, kIn = 122.f, kOut = 236.f, kReach = 330.f;
constexpr float kPlateTop = 250.f, kKeyX = 236.f, kKeyTop = 208.f, kKeyHigh = 18.f, kKeyHalf = 58.f; // from the middle
constexpr float kEm = 1.445f; // a line of the displays' font is that much higher than its letters' size
constexpr const char* kSignFont = "Command signs";
constexpr const char* kTitleFont = "Battle 27";
constexpr const char* kTextFont = "Battle 20";
constexpr ImWchar kFirstSign = 0xE100, kHelmet = 0xE100 + SquadWheel::kPower;
constexpr size_t kMostNames = 12; // more than these are shown by groups
constexpr auto kOpens = std::chrono::milliseconds(110);
constexpr auto kTells = std::chrono::seconds(4);

constexpr ImU32 kGold = IM_COL32(214, 188, 122, 255), kPale = IM_COL32(238, 230, 210, 255), kGrey = IM_COL32(150, 146, 138, 255), kDark = IM_COL32(9, 9, 11, 255), kRed = IM_COL32(196, 40, 36, 255), kLine = IM_COL32(120, 106, 76, 255);

const char* const s_names[SquadWheel::kCommands] = {"Attack", "Defend", "Take point", "Town hall", "Patrol", "Hold here", "Follow me", "Regroup", "Fall back", "Stop fighting", "Recruit", "Dismiss", "Power"};

ImFont* Find(const char* acpName) noexcept
{
    for (ImFont* pFont : ImGui::GetIO().Fonts->Fonts)
    {
        if (std::strcmp(pFont->GetDebugName(), acpName) == 0)
            return pFont;
    }
    return ImGui::GetFont();
}

ImU32 Seen(ImU32 aColor, float aSeen) noexcept
{
    const auto cAlpha = static_cast<ImU32>(static_cast<float>(aColor >> IM_COL32_A_SHIFT & 0xFF) * std::clamp(aSeen, 0.f, 1.f));
    return (aColor & ~IM_COL32_A_MASK) | cAlpha << IM_COL32_A_SHIFT;
}

std::string Upper(std::string aText) noexcept
{
    for (char& letter : aText)
    {
        if (letter >= 'a' && letter <= 'z')
            letter -= 'a' - 'A';
    }
    return aText;
}

// Angles go round like a clock, 0 is the top
ImVec2 At(ImVec2 aMiddle, float aAngle, float aFar) noexcept
{
    return ImVec2(aMiddle.x + std::sin(aAngle) * aFar, aMiddle.y - std::cos(aAngle) * aFar);
}

// A piece of a ring. Filled without soft edges, or every step of it would show: the line around it has them
void Fill(ImDrawList& aList, ImVec2 aMiddle, float aIn, float aOut, float aFrom, float aTo, ImU32 aInner, ImU32 aOuter) noexcept
{
    const int cSteps = std::max(2, static_cast<int>((aTo - aFrom) / 0.05f));
    const ImVec2 cWhite = ImGui::GetFontTexUvWhitePixel();
    aList.PrimReserve(cSteps * 6, (cSteps + 1) * 2);
    const auto cFirst = static_cast<ImDrawIdx>(aList._VtxCurrentIdx);
    for (int i = 0; i <= cSteps; ++i)
    {
        const float cAngle = aFrom + (aTo - aFrom) * static_cast<float>(i) / static_cast<float>(cSteps);
        aList.PrimWriteVtx(At(aMiddle, cAngle, aIn), cWhite, aInner);
        aList.PrimWriteVtx(At(aMiddle, cAngle, aOut), cWhite, aOuter);
    }
    for (int i = 0; i < cSteps; ++i)
    {
        for (const int cCorner : {0, 1, 2, 1, 3, 2})
            aList.PrimWriteIdx(static_cast<ImDrawIdx>(cFirst + i * 2 + cCorner));
    }
}

void Outline(ImDrawList& aList, ImVec2 aMiddle, float aIn, float aOut, float aFrom, float aTo, ImU32 aColor, float aThick) noexcept
{
    const int cSteps = std::max(2, static_cast<int>((aTo - aFrom) / 0.05f));
    for (int i = 0; i <= cSteps; ++i)
        aList.PathLineTo(At(aMiddle, aFrom + (aTo - aFrom) * static_cast<float>(i) / static_cast<float>(cSteps), aOut));
    for (int i = cSteps; i >= 0; --i)
        aList.PathLineTo(At(aMiddle, aFrom + (aTo - aFrom) * static_cast<float>(i) / static_cast<float>(cSteps), aIn));
    aList.PathStroke(aColor, ImDrawFlags_Closed, aThick);
}

struct Pen
{
    ImDrawList& List;
    float Unit, Shows;
    ImFont* pTitle = Find(kTitleFont);
    ImFont* pText = Find(kTextFont);
    ImFont* pSigns = Find(kSignFont);

    [[nodiscard]] float Wide(ImFont* apFont, float aSize, const std::string& acText) const noexcept { return apFont->CalcTextSizeA(aSize * kEm * Unit, FLT_MAX, 0.f, acText.c_str()).x; }
    // aX is the left edge, the middle (aWhere 0.5) or the right one, aY the middle of the letters
    void Write(ImFont* apFont, float aSize, float aX, float aY, const std::string& acText, ImU32 aColor, float aWhere = 0.5f) const noexcept
    {
        const float cHigh = aSize * kEm * Unit;
        const ImVec2 cAt(std::floor(aX - Wide(apFont, aSize, acText) * aWhere), std::floor(aY + aSize * 0.36f * Unit - apFont->Ascent * cHigh / apFont->FontSize));
        for (const auto& [x, y] : {std::pair{-1.f, 1.f}, std::pair{1.f, 1.f}, std::pair{0.f, -1.f}})
            List.AddText(apFont, cHigh, ImVec2(cAt.x + x * Unit * 0.7f, cAt.y + y * Unit * 0.7f), Seen(IM_COL32(0, 0, 0, 150), Shows), acText.c_str());
        List.AddText(apFont, cHigh, cAt, Seen(aColor, Shows), acText.c_str());
    }
    // Smaller until it fits
    void Fit(ImFont* apFont, float aSize, float aX, float aY, const std::string& acText, ImU32 aColor, float aMost, float aWhere = 0.5f) const noexcept
    {
        const float cWide = Wide(apFont, aSize, acText);
        Write(apFont, cWide > aMost * Unit ? aSize * aMost * Unit / cWide : aSize, aX, aY, acText, aColor, aWhere);
    }
    void Sign(ImWchar aSign, float aSize, float aX, float aY, ImU32 aColor) const noexcept
    {
        const ImFontGlyph* pGlyph = pSigns->FindGlyphNoFallback(aSign);
        if (!pGlyph)
            return;
        const float cSize = aSize * Unit, cScale = cSize / pSigns->FontSize;
        const ImVec2 cAt(aX - (pGlyph->X0 + pGlyph->X1) * cScale / 2.f, aY - (pGlyph->Y0 + pGlyph->Y1) * cScale / 2.f);
        pSigns->RenderChar(&List, cSize, ImVec2(cAt.x + Unit, cAt.y + Unit * 1.5f), Seen(IM_COL32(0, 0, 0, 170), Shows), aSign);
        pSigns->RenderChar(&List, cSize, cAt, Seen(aColor, Shows), aSign);
    }
    // The dark ground of the displays with a thin line above and below that runs out to both sides
    void Plate(float aX, float aY, float aHalf, float aHigh, ImU32 aLine) const noexcept
    {
        const float cHalf = aHalf * Unit, cHigh = aHigh * Unit;
        const ImU32 cDark = Seen(kDark, 0.78f * Shows), cNone = Seen(kDark, 0.f), cGold = Seen(aLine, 0.9f * Shows), cGone = Seen(aLine, 0.f);
        for (const float cSide : {-1.f, 1.f})
        {
            const float cEnd = aX + cSide * cHalf;
            const ImU32 cLeft = cSide < 0.f ? cNone : cDark, cRight = cSide < 0.f ? cDark : cNone, cLineLeft = cSide < 0.f ? cGone : cGold, cLineRight = cSide < 0.f ? cGold : cGone;
            const float cFrom = std::min(aX, cEnd), cTo = std::max(aX, cEnd);
            List.AddRectFilledMultiColor(ImVec2(cFrom, aY), ImVec2(cTo, aY + cHigh), cLeft, cRight, cRight, cLeft);
            for (const float cEdge : {aY, aY + cHigh})
                List.AddRectFilledMultiColor(ImVec2(cFrom, cEdge - Unit * 0.5f), ImVec2(cTo, cEdge + Unit * 0.5f), cLineLeft, cLineRight, cLineRight, cLineLeft);
        }
    }
    void Bar(float aX, float aY, float aWide, float aHigh, float aFull, ImU32 aColor) const noexcept
    {
        const ImVec2 cFrom(aX, aY), cTo(aX + aWide * Unit, aY + aHigh * Unit);
        List.AddRectFilled(cFrom, cTo, Seen(IM_COL32(20, 8, 8, 215), Shows));
        List.AddRectFilled(cFrom, ImVec2(aX + aWide * Unit * std::clamp(aFull, 0.f, 1.f), cTo.y), Seen(aColor, Shows));
    }
};
} // namespace

void SquadWheel::AddFonts(ImFontAtlas& aFonts, float aHeight) noexcept
{
    static constexpr ImWchar s_signs[] = {kFirstSign, kHelmet, 0};
    const float cUnit = std::clamp(aHeight, 720.f, 2160.f) / kStage;
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    std::strncpy(config.Name, kSignFont, sizeof(config.Name) - 1);
    aFonts.AddFontFromMemoryTTF(const_cast<unsigned char*>(s_signFont), sizeof(s_signFont), std::round(40.f * cUnit), &config, s_signs);
}

const char* SquadWheel::NameOf(Command aCommand) noexcept
{
    return aCommand < kCommands ? s_names[aCommand] : "";
}

void SquadWheel::Set(Info aInfo) noexcept
{
    // A target that was picked stays picked, wherever it is in the list now
    for (size_t i = 0; i < kCommands; ++i)
    {
        const auto &before = m_info.Options[i], &after = aInfo.Options[i];
        if (m_option[i] >= before.size())
        {
            m_option[i] = 0;
            continue;
        }
        const auto it = std::find_if(after.begin(), after.end(), [&](const Option& acOption) { return m_option[i] && acOption.Name == before[m_option[i]].Name; });
        m_option[i] = it == after.end() ? 0 : static_cast<size_t>(it - after.begin());
    }
    m_info = std::move(aInfo);
    if (!SizeOf(m_from, m_group))
        Settle();
}

void SquadWheel::Settle() noexcept
{
    m_from = SizeOf(kFree, 0) ? kFree : kAll;
    m_group = 0;
    m_count = 0;
}

void SquadWheel::Open() noexcept
{
    m_isOpen = true;
    m_x = m_y = 0.f;
    m_recruits = 0;
    m_option.fill(0);
    m_openedAt = Clock::now();
    m_asksForKey = false;
    Settle();
}

void SquadWheel::Close() noexcept
{
    m_isOpen = m_asksForKey = false;
}

void SquadWheel::SetKey(std::string aName, std::string aTold) noexcept
{
    m_asksForKey = false;
    m_key = std::move(aName);
    m_told = std::move(aTold);
    m_toldAt = Clock::now();
}

uint32_t SquadWheel::SizeOf(Pool aFrom, uint8_t aGroup) const noexcept
{
    if (aFrom == kAll)
        return static_cast<uint32_t>(m_info.Men.size());
    return static_cast<uint32_t>(std::count_if(m_info.Men.begin(), m_info.Men.end(), [&](const Soldier& acSoldier) { return acSoldier.Group == (aFrom == kFree ? 0 : aGroup); }));
}

uint32_t SquadWheel::Count() const noexcept
{
    const uint32_t cSize = SizeOf(m_from, m_group);
    return m_count ? std::min(m_count, cSize) : cSize;
}

uint32_t SquadWheel::RecruitCount() const noexcept
{
    const auto cHave = static_cast<uint32_t>(m_info.Men.size());
    const uint32_t cMost = std::min(m_info.Near, m_info.Most > cHave ? m_info.Most - cHave : 0);
    return m_recruits ? std::min(m_recruits, cMost) : cMost;
}

std::vector<SquadWheel::Slice> SquadWheel::Slices() const noexcept
{
    std::vector<Slice> slices;
    if (m_info.Men.empty())
        return slices;
    slices.push_back({"All", kAll, 0, 1});
    slices.push_back({"Half", m_from, m_group, 2});
    slices.push_back({"Third", m_from, m_group, 3});
    if (!m_info.Jobs.empty() && SizeOf(kFree, 0))
        slices.push_back({"With me", kFree, 0, 1});
    for (const Job& job : m_info.Jobs)
        slices.push_back({std::to_string(job.Id), kGroup, job.Id, 1});
    return slices;
}

SquadWheel::Pointed SquadWheel::Under(bool aWithKey) const noexcept
{
    if (aWithKey && m_y >= kKeyTop && m_y <= kKeyTop + kKeyHigh && std::abs(m_x - kKeyX) <= kKeyHalf)
        return {Over::kKey, 0};
    const float cFar = std::hypot(m_x, m_y);
    float angle = std::atan2(m_x, -m_y);
    if (angle < 0.f)
        angle += 2.f * kPi;
    const auto cPick = [&](size_t aCount) { return static_cast<uint8_t>(static_cast<size_t>(std::floor(angle / (2.f * kPi) * static_cast<float>(aCount) + 0.5f)) % aCount); };
    if (cFar >= kIn - 3.f)
        return {Over::kCommand, cPick(kCommands)};
    if (const size_t cSlices = Slices().size(); cSlices && cFar >= kRingIn - 3.f && cFar < kIn - 3.f)
        return {Over::kRing, cPick(cSlices)};
    return {};
}

void SquadWheel::Move(float aX, float aY) noexcept
{
    m_x += aX;
    m_y += aY;
    if (const float cFar = std::hypot(m_x, m_y); cFar > kReach)
        m_x *= kReach / cFar, m_y *= kReach / cFar;
}

void SquadWheel::Scroll(int aSteps) noexcept
{
    if (!m_isOpen || !aSteps)
        return;
    const Pointed cOver = Under();
    if (cOver.Is == Over::kCommand && cOver.At == kRecruit)
    {
        const auto cHave = static_cast<uint32_t>(m_info.Men.size());
        const auto cMost = static_cast<int>(std::min(m_info.Near, m_info.Most > cHave ? m_info.Most - cHave : 0));
        if (cMost)
            m_recruits = static_cast<uint32_t>(std::clamp(static_cast<int>(RecruitCount()) + aSteps, 1, cMost));
        return;
    }
    const auto cMost = static_cast<int>(SizeOf(m_from, m_group));
    if (cMost)
        m_count = static_cast<uint32_t>(std::clamp(static_cast<int>(Count()) + aSteps, 1, cMost));
}

const SquadWheel::Option* SquadWheel::OptionOf(Command aCommand) const noexcept
{
    const auto& options = m_info.Options[aCommand];
    return options.empty() ? nullptr : &options[std::min(m_option[aCommand], options.size() - 1)];
}

bool SquadWheel::CanDo(Command aCommand) const noexcept
{
    if (!m_info.Why[aCommand].empty())
        return false;
    if (aCommand == kPower) // needs nobody with them
        return true;
    return aCommand == kRecruit ? RecruitCount() > 0 : !m_info.Men.empty();
}

void SquadWheel::NextTarget() noexcept
{
    const Pointed cOver = Under();
    if (!m_isOpen || cOver.Is != Over::kCommand || m_info.Options[cOver.At].size() < 2)
        return;
    m_option[cOver.At] = (m_option[cOver.At] + 1) % m_info.Options[cOver.At].size();
}

std::optional<SquadWheel::Order> SquadWheel::Give(Command aCommand) noexcept
{
    if (!CanDo(aCommand))
        return std::nullopt;
    Order order;
    order.What = aCommand;
    order.From = m_from;
    order.Group = m_group;
    order.Count = Count();
    order.IsAll = order.Count == SizeOf(m_from, m_group);
    if (aCommand == kRecruit)
        order.Count = RecruitCount(), order.IsAll = false;
    if (aCommand == kRegroup) // everybody, whoever was picked
        order.From = kAll, order.Group = 0, order.Count = static_cast<uint32_t>(m_info.Men.size()), order.IsAll = true;
    if (const Option* pOption = OptionOf(aCommand))
        order.Where = *pOption;
    // The next part of them most likely goes somewhere else
    if (aCommand == kTake && m_info.Options[kTake].size() > 1)
        m_option[kTake] = (m_option[kTake] + 1) % m_info.Options[kTake].size();
    m_recruits = 0;
    m_count = 0;
    if (m_from != kFree)
        Settle();
    return order;
}

std::optional<SquadWheel::Order> SquadWheel::Click() noexcept
{
    if (!m_isOpen)
        return std::nullopt;
    const Pointed cOver = Under();
    if (cOver.Is == Over::kKey)
    {
        m_asksForKey = !m_asksForKey;
        return std::nullopt;
    }
    m_asksForKey = false;
    if (cOver.Is == Over::kCommand)
        return Give(static_cast<Command>(cOver.At));
    if (cOver.Is == Over::kRing)
    {
        const Slice cSlice = Slices()[cOver.At];
        m_from = cSlice.From;
        m_group = cSlice.Group;
        const uint32_t cSize = SizeOf(m_from, m_group);
        m_count = cSlice.Part == 1 ? 0 : std::max(1u, (cSize + cSlice.Part / 2) / cSlice.Part);
    }
    return std::nullopt;
}

std::optional<SquadWheel::Order> SquadWheel::LetGo() noexcept
{
    const Pointed cOver = Under(false); // whoever only flicks the mouse that way means the command
    if (!m_isOpen || m_asksForKey)
        return std::nullopt;
    const auto cOrder = cOver.Is == Over::kCommand ? Give(static_cast<Command>(cOver.At)) : std::nullopt;
    Close();
    return cOrder;
}

void SquadWheel::Draw(ImDrawList& aList, float aWidth, float aHeight) noexcept
{
    if (!m_isOpen)
        return;
    const auto cNow = Clock::now();
    const float cShows = std::clamp(std::chrono::duration<float>(cNow - m_openedAt) / std::chrono::duration<float>(kOpens), 0.f, 1.f);
    const float u = aHeight / kStage * (0.92f + 0.08f * cShows);
    const ImVec2 cMiddle(aWidth / 2.f, aHeight / 2.f - 12.f * u);
    const Pen cPen{aList, u, cShows};
    const Pointed cOver = Under();
    const auto cDark = [&](float aSeen) { return Seen(kDark, aSeen * cShows); };

    // The commands
    constexpr float cHalf = kPi / static_cast<float>(kCommands), cGap = 0.008f;
    for (uint8_t i = 0; i < kCommands; ++i)
    {
        const float cAngle = 2.f * cHalf * static_cast<float>(i);
        const bool cIsOver = cOver.Is == Over::kCommand && cOver.At == i, cCan = CanDo(static_cast<Command>(i));
        const float cGrown = cIsOver && cCan ? 6.f * u : 0.f;
        Fill(aList, cMiddle, kIn * u, kOut * u + cGrown, cAngle - cHalf + cGap, cAngle + cHalf - cGap, cIsOver && cCan ? Seen(IM_COL32(58, 47, 24, 255), 0.93f * cShows) : cDark(0.8f), cIsOver && cCan ? Seen(IM_COL32(122, 98, 48, 255), 0.9f * cShows) : cDark(0.62f));
        const ImVec2 cAt = At(cMiddle, cAngle, 181.f * u);
        const ImU32 cColor = !cCan ? Seen(kGrey, 0.45f) : cIsOver ? IM_COL32(255, 246, 220, 255) : kGold;
        cPen.Sign(static_cast<ImWchar>(kFirstSign + i), cIsOver && cCan ? 38.f : 34.f, cAt.x, cAt.y - 11.f * u, cColor);
        cPen.Fit(cPen.pText, 12.f, cAt.x, cAt.y + 19.f * u, Upper(s_names[i]), !cCan ? Seen(kGrey, 0.6f) : cIsOver ? IM_COL32(255, 255, 255, 255) : kPale, 84.f);
    }
    for (uint8_t i = 0; i < kCommands; ++i) // the lines above all the grounds, the one that is meant last
    {
        const float cAngle = 2.f * cHalf * static_cast<float>(i);
        Outline(aList, cMiddle, kIn * u, kOut * u, cAngle - cHalf + cGap, cAngle + cHalf - cGap, Seen(kLine, 0.55f * cShows), u);
    }
    if (cOver.Is == Over::kCommand && CanDo(static_cast<Command>(cOver.At)))
        Outline(aList, cMiddle, kIn * u, (kOut + 6.f) * u, 2.f * cHalf * static_cast<float>(cOver.At) - cHalf + cGap, 2.f * cHalf * static_cast<float>(cOver.At) + cHalf - cGap, Seen(kGold, cShows), 2.f * u);

    // Who
    const auto cSlices = Slices();
    const float cSliceHalf = cSlices.empty() ? kPi : kPi / static_cast<float>(cSlices.size());
    if (cSlices.empty())
        Fill(aList, cMiddle, kRingIn * u, kRingOut * u, 0.f, 2.f * kPi, cDark(0.7f), cDark(0.7f));
    for (size_t i = 0; i < cSlices.size(); ++i)
    {
        const Slice& slice = cSlices[i];
        const float cAngle = 2.f * cSliceHalf * static_cast<float>(i);
        const bool cIsOver = cOver.Is == Over::kRing && cOver.At == i;
        const uint32_t cSize = SizeOf(m_from, m_group);
        const bool cIsIt = slice.Part == 1 ? slice.From == m_from && slice.Group == m_group && !m_count : m_count && m_count == std::max(1u, (cSize + slice.Part / 2) / slice.Part);
        const bool cIsFrom = slice.Part == 1 && slice.From == m_from && slice.Group == m_group; // some of these
        const ImU32 cGround = cIsOver ? Seen(IM_COL32(122, 98, 48, 255), 0.9f * cShows) : cIsIt ? Seen(kGold, 0.85f * cShows) : cIsFrom ? Seen(IM_COL32(58, 47, 24, 255), 0.93f * cShows) : cDark(0.78f);
        const float cSpace = cSlices.size() > 1 ? 0.012f : 0.f;
        Fill(aList, cMiddle, kRingIn * u, kRingOut * u, cAngle - cSliceHalf + cSpace, cAngle + cSliceHalf - cSpace, cGround, cGround);
        Outline(aList, cMiddle, kRingIn * u, kRingOut * u, cAngle - cSliceHalf + cSpace, cAngle + cSliceHalf - cSpace, Seen(cIsOver || cIsIt ? kGold : kLine, 0.7f * cShows), u);
        const ImVec2 cAt = At(cMiddle, cAngle, (kRingIn + kRingOut) / 2.f * u);
        const float cRoom = std::min(80.f, 2.f * std::sin(std::min(cSliceHalf, kPi / 2.f)) * (kRingIn + kRingOut) / 2.f - 6.f);
        if (cIsIt && !cIsOver) // dark letters on gold, without their shadow
        {
            const float cSize = std::min(12.f, 12.f * cRoom * u / std::max(1.f, cPen.Wide(cPen.pText, 12.f, Upper(slice.Text)))), cHigh = cSize * kEm * u;
            aList.AddText(cPen.pText, cHigh, ImVec2(std::floor(cAt.x - cPen.Wide(cPen.pText, cSize, Upper(slice.Text)) / 2.f), std::floor(cAt.y + cSize * 0.36f * u - cPen.pText->Ascent * cHigh / cPen.pText->FontSize)), Seen(IM_COL32(24, 18, 6, 255), cShows), Upper(slice.Text).c_str());
        }
        else
            cPen.Fit(cPen.pText, 12.f, cAt.x, cAt.y, Upper(slice.Text), kPale, cRoom);
    }

    // How many
    Fill(aList, cMiddle, 0.f, kHub * u, 0.f, 2.f * kPi, cDark(0.88f), cDark(0.8f));
    aList.AddCircle(cMiddle, kHub * u, Seen(kLine, 0.9f * cShows), 96, 1.3f * u);
    const bool cIsRecruit = cOver.Is == Over::kCommand && cOver.At == kRecruit;
    const bool cIsRegroup = cOver.Is == Over::kCommand && cOver.At == kRegroup;
    const uint32_t cCount = cIsRecruit ? RecruitCount() : cIsRegroup ? static_cast<uint32_t>(m_info.Men.size()) : Count(), cOf = cIsRecruit ? m_info.Near : cIsRegroup ? cCount : SizeOf(m_from, m_group);
    cPen.Write(cPen.pTitle, 46.f, cMiddle.x, cMiddle.y - 12.f * u, std::to_string(cCount), cCount ? IM_COL32(255, 250, 236, 255) : kGrey);
    std::string who = cIsRecruit ? "of " + std::to_string(cOf) + " near you"
                      : m_info.Men.empty() ? "nobody with you"
                      : cIsRegroup || m_from == kAll ? (cCount == cOf ? "all your men" : "of all " + std::to_string(cOf))
                      : m_from == kGroup ? (cCount == cOf ? "group " + std::to_string(m_group) : "of " + std::to_string(cOf) + " in group " + std::to_string(m_group))
                      : cCount == cOf ? (m_info.Jobs.empty() ? "all your men" : "men with you")
                                      : "of " + std::to_string(cOf) + (m_info.Jobs.empty() ? " men" : " with you");
    cPen.Fit(cPen.pText, 14.f, cMiddle.x, cMiddle.y + 22.f * u, Upper(who), kGold, 126.f);
    if (cOf > 1 && !cIsRegroup)
        cPen.Write(cPen.pText, 11.f, cMiddle.x, cMiddle.y + 41.f * u, "Scroll: how many", kGrey);

    // What happens when the key is let go now
    std::string line, more;
    ImU32 color = kPale;
    if (m_asksForKey)
        line = "Press the new key or mouse button", more = "Esc keeps " + m_key;
    else if (!m_told.empty() && cNow - m_toldAt < kTells)
        line = m_told;
    else if (cOver.Is == Over::kCommand)
    {
        const auto cWhat = static_cast<Command>(cOver.At);
        const Option* pOption = OptionOf(cWhat);
        if (!CanDo(cWhat))
        {
            line = !m_info.Why[cWhat].empty() ? m_info.Why[cWhat] : cWhat != kRecruit ? "Nobody is with you yet. Recruit soldiers near you first." : m_info.Near ? "You already lead as many as anybody can" : "No soldiers near you who would come along";
            color = kGrey;
        }
        else
        {
            line = std::string(s_names[cWhat]) + (pOption && !pOption->Name.empty() ? ": " + pOption->Name : "");
            if (m_info.Options[cWhat].size() > 1)
                more = "Right click: next target (" + std::to_string(std::min(m_option[cWhat], m_info.Options[cWhat].size() - 1) + 1) + " of " + std::to_string(m_info.Options[cWhat].size()) + ")";
            else
                more = "Let go of the key, or click and go on with the others";
        }
    }
    else if (cOver.Is == Over::kRing)
    {
        const Slice& slice = cSlices[cOver.At];
        const auto cJob = std::find_if(m_info.Jobs.begin(), m_info.Jobs.end(), [&](const Job& acJob) { return slice.From == kGroup && slice.Part == 1 && acJob.Id == slice.Group; });
        line = cJob != m_info.Jobs.end() ? "Group " + std::to_string(cJob->Id) + ", " + std::to_string(SizeOf(kGroup, cJob->Id)) + " men: " + cJob->Text : slice.Part == 2 ? "Half of them" : slice.Part == 3 ? "A third of them" : slice.From == kAll ? "Everybody you lead" : "Those who have no job";
        more = "Click to pick them";
    }
    if (!line.empty())
    {
        const float cTop = cMiddle.y + kPlateTop * u;
        cPen.Plate(cMiddle.x, cTop, 270.f, more.empty() ? 26.f : 40.f, kGold);
        cPen.Fit(cPen.pTitle, 18.f, cMiddle.x, cTop + 13.f * u, line, color, 420.f);
        if (!more.empty())
            cPen.Write(cPen.pText, 12.f, cMiddle.x, cTop + 30.f * u, more, kGrey);
    }
    {
        const bool cIsOver = cOver.Is == Over::kKey;
        const float cTop = cMiddle.y + kKeyTop * u;
        cPen.Plate(cMiddle.x + kKeyX * u, cTop, kKeyHalf + 14.f, kKeyHigh, cIsOver ? kGold : kLine);
        cPen.Write(cPen.pText, 12.f, cMiddle.x + kKeyX * u, cTop + kKeyHigh / 2.f * u, "Change key (" + m_key + ")", cIsOver ? IM_COL32(255, 255, 255, 255) : kGrey);
    }

    // The mouse
    const ImVec2 cMouse(cMiddle.x + m_x * u, cMiddle.y + m_y * u);
    const auto cDiamond = [&](float aHalf, ImU32 aColor) { aList.AddQuadFilled(ImVec2(cMouse.x, cMouse.y - aHalf), ImVec2(cMouse.x + aHalf, cMouse.y), ImVec2(cMouse.x, cMouse.y + aHalf), ImVec2(cMouse.x - aHalf, cMouse.y), aColor); };
    cDiamond(7.5f * u, Seen(IM_COL32(0, 0, 0, 230), cShows));
    cDiamond(5.5f * u, Seen(IM_COL32(255, 246, 220, 255), cShows));
}

void SquadWheel::DrawParty(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    if (m_info.Men.empty())
        return;
    const float u = aHeight / kStage;
    const Pen cPen{aList, u, 1.f};
    const float cLeft = aWidth * 0.012f, cTop = aHeight * 0.25f;
    constexpr float cWide = 176.f;
    const bool cAreNamed = m_info.Men.size() <= kMostNames;

    // Each group with its people, those who follow first
    struct Part
    {
        const Job* pJob{};
        std::vector<const Soldier*> Men;
    };
    std::vector<Part> parts(1);
    for (const Job& job : m_info.Jobs)
        parts.push_back({&job, {}});
    for (const Soldier& soldier : m_info.Men)
    {
        const auto it = std::find_if(parts.begin(), parts.end(), [&](const Part& acPart) { return acPart.pJob && acPart.pJob->Id == soldier.Group; });
        (it == parts.end() ? parts.front() : *it).Men.push_back(&soldier);
    }
    parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Part& acPart) { return acPart.Men.empty(); }), parts.end());

    constexpr float cHead = 25.f, cPart = 19.f, cNamed = 19.f, cPips = 11.f, cSpace = 5.f;
    constexpr size_t cPerRow = 25;
    const bool cHasParts = !m_info.Jobs.empty();
    float high = cHead + 4.f;
    for (const Part& part : parts)
        high += (cHasParts || !cAreNamed ? cPart : 0.f) + (cAreNamed ? cNamed * static_cast<float>(part.Men.size()) : cPips * static_cast<float>((part.Men.size() + cPerRow - 1) / cPerRow)) + cSpace;
    const ImU32 cGround = Seen(kDark, 0.62f), cNone = Seen(kDark, 0.f);
    aList.AddRectFilledMultiColor(ImVec2(cLeft - 8.f * u, cTop), ImVec2(cLeft + (cWide + 34.f) * u, cTop + high * u), cGround, cNone, cNone, cGround);
    aList.AddRectFilled(ImVec2(cLeft - 8.f * u, cTop), ImVec2(cLeft - 6.5f * u, cTop + high * u), Seen(kGold, 0.8f));

    uint32_t kills = 0;
    for (const Soldier& soldier : m_info.Men)
        kills += soldier.Kills;
    cPen.Sign(kHelmet, 17.f, cLeft + 7.f * u, cTop + 13.f * u, kGold);
    cPen.Write(cPen.pText, 16.f, cLeft + 19.f * u, cTop + 13.f * u, "YOUR MEN  " + std::to_string(m_info.Men.size()), kPale, 0.f);
    cPen.Write(cPen.pText, 12.f, cLeft + cWide * u, cTop + 13.f * u, std::to_string(kills) + (kills == 1 ? " kill" : " kills"), kGold, 1.f);
    float y = cTop + cHead * u;
    for (const Part& part : parts)
    {
        if (cHasParts || !cAreNamed)
        {
            const float cLineY = y + cPart / 2.f * u;
            if (part.pJob)
            {
                cPen.Sign(static_cast<ImWchar>(kFirstSign + std::min<uint8_t>(part.pJob->Sign, kPower)), 13.f, cLeft + 6.f * u, cLineY, kGold);
                cPen.Fit(cPen.pText, 13.f, cLeft + 17.f * u, cLineY, std::to_string(part.pJob->Id) + "  " + part.pJob->Text, kPale, cWide - 40.f, 0.f);
            }
            else
            {
                cPen.Sign(kFirstSign + kFollow, 13.f, cLeft + 6.f * u, cLineY, kGold);
                cPen.Write(cPen.pText, 13.f, cLeft + 17.f * u, cLineY, "With you", kPale, 0.f);
            }
            cPen.Write(cPen.pText, 13.f, cLeft + cWide * u, cLineY, std::to_string(part.Men.size()), kGold, 1.f);
            y += cPart * u;
        }
        if (cAreNamed)
        {
            for (const Soldier* pSoldier : part.Men)
            {
                const bool cIsFar = pSoldier->Health < 0.f;
                cPen.Fit(cPen.pText, 12.f, cLeft, y + 6.f * u, pSoldier->Name, cIsFar ? kGrey : kPale, cWide - 42.f, 0.f);
                cPen.Write(cPen.pText, 11.f, cLeft + cWide * u, y + 6.f * u, cIsFar ? "far away" : pSoldier->IsCalm ? "weapon away" : std::to_string(pSoldier->Kills) + (pSoldier->Kills == 1 ? " kill" : " kills"), kGrey, 1.f);
                cPen.Bar(cLeft, y + 13.f * u, cWide, 2.6f, cIsFar ? 0.f : pSoldier->Health, kRed);
                y += cNamed * u;
            }
        }
        else
        {
            // One small bar for each, as full as he is well
            constexpr float cEach = cWide / static_cast<float>(cPerRow);
            for (size_t i = 0; i < part.Men.size(); ++i)
            {
                const float cHealth = part.Men[i]->Health, cX = cLeft + static_cast<float>(i % cPerRow) * cEach * u, cY = y + static_cast<float>(i / cPerRow) * cPips * u;
                const ImVec2 cFrom(cX, cY), cTo(cX + (cEach - 1.8f) * u, cY + (cPips - 2.5f) * u);
                aList.AddRectFilled(cFrom, cTo, cHealth < 0.f ? Seen(kGrey, 0.5f) : IM_COL32(48, 12, 12, 230));
                if (cHealth > 0.f)
                    aList.AddRectFilled(ImVec2(cFrom.x, cTo.y - (cTo.y - cFrom.y) * std::min(cHealth, 1.f)), cTo, kRed);
            }
            y += cPips * static_cast<float>((part.Men.size() + cPerRow - 1) / cPerRow) * u;
        }
        y += cSpace * u;
    }
}
