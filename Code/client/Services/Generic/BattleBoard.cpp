#include <TiltedOnlinePCH.h>

#include <Services/BattleBoard.h>
#include <Services/Generic/BattleBoardFont.inl>
#include "TerritorySides.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace
{
// Everything is measured on Skyrim's own stage of 1280 by 720
constexpr float kStage = 720.f, kRight = 22.f, kTop = 34.f; // the upper right corner
constexpr float kTitle = 27.f, kText = 20.f;                // the sizes the fonts are made in
constexpr float kHead = 17.f, kLine = 13.f, kDetail = 12.f, kDetailWide = 230.f;
constexpr float kShrink = 0.6f;                             // of the game's bars
constexpr size_t kMostComing = 6;
constexpr float kEm = 1.445f;                      // a line of this font is that much higher than its letters' size
constexpr auto kTellsFor = std::chrono::seconds(25);
constexpr const char* kTitleFont = "Battle 27";
constexpr const char* kTextFont = "Battle 20";

// The game's health bar: 369.7 wide and 17.4 high inside a frame whose tips stand out 28.3 on both sides
constexpr float kBarWide = 369.7f, kBarHigh = 17.4f, kTip = 28.3f, kBig = 0.62f, kSmall = 0.42f;

struct Shade
{
    float R, G, B;
};
constexpr Shade kRedDark{86.f, 24.f, 24.f}, kRed{223.f, 32.f, 32.f}, kGreyDark{70.f, 68.f, 64.f}, kGrey{196.f, 190.f, 178.f};

ImFont* Find(const char* acpName) noexcept
{
    for (ImFont* pFont : ImGui::GetIO().Fonts->Fonts)
    {
        if (std::strcmp(pFont->GetDebugName(), acpName) == 0)
            return pFont;
    }
    return ImGui::GetFont();
}

float Between(float aAt, std::initializer_list<std::pair<float, float>> aStops) noexcept
{
    auto last = *aStops.begin();
    for (const auto& stop : aStops)
    {
        if (aAt <= stop.first)
            return stop.first == last.first ? stop.second : last.second + (stop.second - last.second) * (aAt - last.first) / (stop.first - last.first);
        last = stop;
    }
    return last.second;
}

// The colour at that height of the bar: brightest in the middle, a sheen below it, dark at both edges. As the game mixes it
ImU32 ColorAt(float aAt, const Shade& acDark, const Shade& acLight) noexcept
{
    const float cLight = Between(aAt, {{0.f, 0.f}, {0.54f, 1.f}, {1.f, 0.f}});
    const float cWhite = aAt < 0.7f ? Between(aAt, {{0.f, 0.f}, {0.25f, 0.02f}, {0.45f, 0.1f}, {0.62f, 0.33f}, {0.68f, 0.4f}, {0.7f, 0.f}}) : 0.f;
    const float cShadow = aAt < 0.7f ? 0.f : Between(aAt, {{0.7f, 0.05f}, {1.f, 0.22f}});
    const float cEdge = Between(aAt, {{0.f, 0.31f}, {0.1f, 0.15f}, {0.25f, 0.f}, {0.75f, 0.f}, {1.f, 0.31f}});
    const auto cMix = [&](float aDark, float aLight) {
        const float cColor = aDark + (aLight - aDark) * cLight;
        return static_cast<int>((cColor + (255.f - cColor) * cWhite) * (1.f - cShadow) * (1.f - cEdge));
    };
    return IM_COL32(cMix(acDark.R, acLight.R), cMix(acDark.G, acLight.G), cMix(acDark.B, acLight.B), 255);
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

// A colour as 0xRRGGBB, lighter or darker, and so much of it that shows
ImU32 Shaded(uint32_t aColor, float aLight, float aSeen) noexcept
{
    const auto cOne = [&](int aShift) { return static_cast<int>(std::clamp(static_cast<float>(aColor >> aShift & 0xFF) * aLight, 0.f, 255.f)); };
    return IM_COL32(cOne(16), cOne(8), cOne(0), static_cast<int>(255.f * std::clamp(aSeen, 0.f, 1.f)));
}

ImU32 Faded(ImU32 aColor, float aSeen) noexcept
{
    const auto cAlpha = static_cast<ImU32>(static_cast<float>(aColor >> IM_COL32_A_SHIFT & 0xFF) * aSeen);
    return (aColor & ~IM_COL32_A_MASK) | cAlpha << IM_COL32_A_SHIFT;
}

void Diamond(ImDrawList& aList, float aX, float aY, float aHalf, ImU32 aColor) noexcept
{
    aList.AddQuadFilled(ImVec2(aX, aY - aHalf), ImVec2(aX + aHalf, aY), ImVec2(aX, aY + aHalf), ImVec2(aX - aHalf, aY), aColor);
}

void Frame(ImDrawList& aList, float aX, float aY, float aHalf, ImU32 aColor, float aThick) noexcept
{
    aList.AddQuad(ImVec2(aX, aY - aHalf), ImVec2(aX + aHalf, aY), ImVec2(aX, aY + aHalf), ImVec2(aX - aHalf, aY), aColor, aThick);
}

// One letter or sign with the middle of what is drawn of it at aX, aY
void Centred(ImDrawList& aList, ImFont* apFont, float aSize, float aX, float aY, unsigned aCode, ImU32 aColor) noexcept
{
    const ImFontGlyph* pGlyph = apFont->FindGlyphNoFallback(static_cast<ImWchar>(aCode));
    if (!pGlyph)
        return;
    const float cScale = aSize / apFont->FontSize;
    char text[4]{};
    if (aCode < 0x80)
        text[0] = static_cast<char>(aCode);
    else
    {
        text[0] = static_cast<char>(0xE0 | aCode >> 12);
        text[1] = static_cast<char>(0x80 | (aCode >> 6 & 0x3F));
        text[2] = static_cast<char>(0x80 | (aCode & 0x3F));
    }
    aList.AddText(apFont, aSize, ImVec2(std::floor(aX - (pGlyph->X0 + pGlyph->X1) * cScale / 2.f + 0.5f), std::floor(aY - (pGlyph->Y0 + pGlyph->Y1) * cScale / 2.f + 0.5f)), aColor, text);
}

struct Pen
{
    ImDrawList& List;
    float Unit, Right;
    ImFont* pTitle;
    ImFont* pText;
    float Seen{1.f}; // of the bar

    // On the line aY, ending at the right edge
    void Write(ImFont* apFont, float aSize, float aY, const std::string& acText, ImU32 aColor = IM_COL32(255, 255, 255, 255)) const noexcept
    {
        const float cHigh = aSize * kEm * Unit, cWide = apFont->CalcTextSizeA(cHigh, FLT_MAX, 0.f, acText.c_str()).x;
        const ImVec2 cAt(std::floor(Right - cWide), std::floor(aY * Unit - apFont->Ascent * cHigh / apFont->FontSize));
        // A soft shadow instead of a box, as the game does it
        static constexpr std::array<std::array<float, 3>, 13> s_shadow{{{-1.f, 0.f, 90.f}, {0.f, -1.f, 90.f}, {-1.f, 1.f, 80.f}, {1.f, -1.f, 80.f}, {0.f, 0.f, 60.f}, {2.f, 0.f, 40.f}, {0.f, 2.f, 40.f}, {2.f, 2.f, 70.f}, {1.f, 0.f, 70.f}, {0.f, 1.f, 70.f}, {2.f, 1.f, 80.f}, {1.f, 2.f, 80.f}, {1.f, 1.f, 150.f}}};
        for (const auto& [x, y, alpha] : s_shadow)
            List.AddText(apFont, cHigh, ImVec2(cAt.x + x * Unit * 0.7f, cAt.y + y * Unit * 0.7f), IM_COL32(0, 0, 0, static_cast<int>(alpha)), acText.c_str());
        List.AddText(apFont, cHigh, cAt, aColor, acText.c_str());
    }

    static ImU32 Ink(uint32_t aColor) noexcept { return IM_COL32(aColor >> 16 & 0xFF, aColor >> 8 & 0xFF, aColor & 0xFF, 255); }

    // A line about one side: in its color, with a chip of its banner's cloth in front
    void Line(float aY, uint8_t aSide, const std::string& acText) const noexcept
    {
        const TerritorySide& cSide = GetTerritorySide(aSide);
        Write(pText, kLine, aY, acText, Ink(cSide.Edge));
        const float cWide = pText->CalcTextSizeA(kLine * kEm * Unit, FLT_MAX, 0.f, acText.c_str()).x;
        const float cLeft = std::floor(Right - cWide - 13.f * Unit), cTop = std::floor((aY - 9.f) * Unit), cSize = 8.f * Unit;
        List.AddRectFilled(ImVec2(cLeft - Unit, cTop - Unit), ImVec2(cLeft + cSize + Unit, cTop + cSize + Unit), IM_COL32(0, 0, 0, 190));
        List.AddRectFilled(ImVec2(cLeft, cTop), ImVec2(cLeft + cSize, cTop + cSize), Ink(cSide.Fill));
        List.AddRect(ImVec2(cLeft, cTop), ImVec2(cLeft + cSize, cTop + cSize), Ink(cSide.Edge));
    }

    // aY is the middle of the bar, its right tip is at the edge. The big one empties towards the right, the small one fills from the left
    void Bar(float aY, float aPart, bool aIsBig, const Shade& acDark, const Shade& acLight) const noexcept
    {
        const float cScale = (aIsBig ? kBig : kSmall) * kShrink * Unit, cHigh = kTitle * kEm * kShrink * Unit, cPart = std::clamp(aPart, 0.f, 1.f);
        const ImVec2 cAt(std::floor(Right - (kBarWide + 2.f * kTip) * cScale), std::floor(aY * Unit - pTitle->Ascent * cHigh / pTitle->FontSize));
        const float cMiddle = cAt.y + pTitle->Ascent * cHigh / pTitle->FontSize;
        const bool cHasShapes = pTitle->FindGlyphNoFallback(0xE000) != nullptr;
        if (cHasShapes)
            List.AddText(pTitle, cHigh, cAt, Faded(IM_COL32(35, 31, 32, 153), Seen), aIsBig ? "\xEE\x80\x80" : "\xEE\x80\x82");
        const float cLeft = cAt.x + kTip * cScale, cWide = kBarWide * cScale;
        const float cFrom = aIsBig ? cLeft + cWide * (1.f - cPart) : cLeft, cTo = aIsBig ? cLeft + cWide : cLeft + cWide * cPart;
        const float cTop = cMiddle - kBarHigh * cScale / 2.f;
        if (cPart > 0.f)
        {
            static constexpr std::array<float, 13> s_steps{0.f, 0.1f, 0.18f, 0.25f, 0.35f, 0.45f, 0.54f, 0.62f, 0.68f, 0.7f, 0.75f, 0.87f, 1.f};
            for (size_t i = 0; i + 1 < s_steps.size(); ++i)
            {
                const ImU32 cUpper = Faded(ColorAt(s_steps[i], acDark, acLight), Seen), cLower = Faded(ColorAt(s_steps[i + 1] - 0.001f, acDark, acLight), Seen);
                List.AddRectFilledMultiColor(ImVec2(cFrom, cTop + s_steps[i] * kBarHigh * cScale), ImVec2(cTo, cTop + s_steps[i + 1] * kBarHigh * cScale), cUpper, cUpper, cLower, cLower);
            }
        }
        if (cHasShapes)
            List.AddText(pTitle, cHigh, cAt, Faded(IM_COL32(187, 189, 191, 153), Seen), aIsBig ? "\xEE\x80\x81" : "\xEE\x80\x83");
    }
};
} // namespace

void BattleBoard::AddFonts(ImFontAtlas& aFonts, float aHeight) noexcept
{
    static constexpr ImWchar s_all[] = {0x20, 0x7E, 0xE000, 0xE003, 0xE010, 0xE01F, 0}; // the last ones are the signs of the sides, see TerritorySides.h
    static constexpr ImWchar s_letters[] = {0x20, 0x7E, 0};
    const float cUnit = std::clamp(aHeight, 720.f, 2160.f) / kStage;
    aFonts.TexDesiredWidth = std::max(aFonts.TexDesiredWidth, 2048); // the bar is one letter, and wider than the texture would be
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    std::strncpy(config.Name, kTitleFont, sizeof(config.Name) - 1);
    aFonts.AddFontFromMemoryTTF(const_cast<unsigned char*>(s_battleFont), sizeof(s_battleFont), std::round(kTitle * kEm * cUnit), &config, s_all);
    std::strncpy(config.Name, kTextFont, sizeof(config.Name) - 1);
    aFonts.AddFontFromMemoryTTF(const_cast<unsigned char*>(s_battleFont), sizeof(s_battleFont), std::round(kText * kEm * cUnit), &config, s_letters);
}

void BattleBoard::DrawCapture(ImDrawList& aList, float aX, float aY, float aUnit, uint8_t aSide, uint8_t aRaises, uint8_t aUp, char aLetter, uint8_t aTakers, uint8_t aHolders) noexcept
{
    // Over everything, so it is seen through walls, and half see-through, so the wall is seen as well
    constexpr float kSeen = 0.5f;
    constexpr uint32_t kIron = 0x1E1B18, kBronze = 0xB59B66, kParchment = 0xEFE4C6;
    ImFont* const pFont = Find(kTitleFont);
    const float u = aUnit;
    const bool cIsTaken = aRaises < kTerritorySides.size();
    const ImDrawListFlags cFlags = aList.Flags;

    const auto cBanner = [&](float aMiddle, float aTop, float aWide, uint8_t aOf, float aScale) {
        const TerritorySide& cSide = GetTerritorySide(aOf);
        const float cHalf = aWide / 2.f, cLeft = aMiddle - cHalf, cRight = aMiddle + cHalf;
        const float cLow = aTop + aWide * 1.18f, cTip = aTop + aWide * 1.52f; // straight sides, then to a point
        const auto cBottomAt = [&](float x) { return cTip - (cTip - cLow) * std::abs(x - aMiddle) / cHalf; };
        // The cloth in folds, darker towards the bottom. Strips that touch, without soft edges, or each seam would show
        aList.Flags &= ~ImDrawListFlags_AntiAliasedFill;
        constexpr int kStrips = 12;
        for (int i = 0; i < kStrips; ++i)
        {
            const float x0 = cLeft + aWide * i / kStrips, x1 = cLeft + aWide * (i + 1) / kStrips;
            const float cFold = 1.f + 0.2f * std::sin((i + 0.5f) / kStrips * 9.4248f + 0.6f); // one and a half folds
            const ImU32 cHigh = Shaded(cSide.Fill, cFold * 1.12f, kSeen), cDown = Shaded(cSide.Fill, cFold * 0.72f, kSeen);
            aList.AddRectFilledMultiColor(ImVec2(x0, aTop), ImVec2(x1, cLow), cHigh, cHigh, cDown, cDown);
            const ImVec2 cPoints[] = {ImVec2(x0, cLow), ImVec2(x1, cLow), ImVec2(x1, cBottomAt(x1)), ImVec2(x0, cBottomAt(x0))};
            aList.AddConvexPolyFilled(cPoints, 4, cDown);
        }
        aList.Flags = cFlags;
        // Its hem, and the gold thread inside it
        const ImVec2 cOutline[] = {ImVec2(cLeft, aTop), ImVec2(cRight, aTop), ImVec2(cRight, cLow), ImVec2(aMiddle, cTip), ImVec2(cLeft, cLow)};
        aList.AddPolyline(cOutline, 5, Shaded(kIron, 1.f, kSeen), ImDrawFlags_Closed, std::max(1.f, 1.6f * aScale));
        const float cIn = 2.6f * aScale;
        const ImVec2 cThread[] = {ImVec2(cLeft + cIn, aTop + cIn), ImVec2(cRight - cIn, aTop + cIn), ImVec2(cRight - cIn, cLow - cIn * 0.4f), ImVec2(aMiddle, cTip - cIn * 1.5f),
                                  ImVec2(cLeft + cIn, cLow - cIn * 0.4f)};
        aList.AddPolyline(cThread, 5, Shaded(kBronze, 1.f, kSeen), ImDrawFlags_Closed, std::max(1.f, 0.9f * aScale));
        // The iron bar it hangs from, with a point at each end
        const float cBar = aTop - 1.5f * aScale, cEnd = cHalf + 4.5f * aScale;
        aList.AddLine(ImVec2(aMiddle - cEnd, cBar), ImVec2(aMiddle + cEnd, cBar), Shaded(kIron, 1.f, kSeen + 0.2f), std::max(2.f, 3.f * aScale));
        aList.AddLine(ImVec2(aMiddle - cEnd, cBar - aScale), ImVec2(aMiddle + cEnd, cBar - aScale), Shaded(kBronze, 0.9f, kSeen), std::max(1.f, 0.8f * aScale));
        for (const float cSideways : {-cEnd, cEnd})
            Diamond(aList, aMiddle + cSideways, cBar, 3.2f * aScale, Shaded(kBronze, 1.f, kSeen + 0.1f));
        if (aOf >= kTerritorySides.size())
            return; // nobody's flag is a plain grey one
        // The sign of the side, letters 0xE010 and up, in the middle of the cloth by its own shape
        const float cSize = aWide * 0.82f / 0.74f;
        Centred(aList, pFont, cSize, aMiddle + aScale, aTop + aWide * 0.62f + aScale, 0xE010 + aOf, Shaded(kIron, 1.f, kSeen * 0.8f));
        Centred(aList, pFont, cSize, aMiddle, aTop + aWide * 0.62f, 0xE010 + aOf, Shaded(cSide.Sign, 1.f, kSeen + 0.25f));
    };

    const float cWide = 32.f * u;
    const float cTop = aY - cWide * 1.52f - (cIsTaken ? 17.f * u : 0.f);
    cBanner(aX, cTop, cWide, aSide, u);

    // The point's letter above it, in an iron lozenge with a bronze frame
    const float cHalf = 17.f * u, cMiddle = cTop - 8.f * u - cHalf;
    Diamond(aList, aX, cMiddle, cHalf, Shaded(kIron, 1.f, kSeen));
    Frame(aList, aX, cMiddle, cHalf, Shaded(kBronze, 1.f, kSeen + 0.2f), std::max(1.f, 1.5f * u));
    Frame(aList, aX, cMiddle, cHalf - 3.5f * u, Shaded(kBronze, 0.8f, kSeen), std::max(1.f, 0.8f * u));
    for (const float cWay : {-1.f, 1.f}) // a thin line out to each side, as around the game's own headings
    {
        aList.AddLine(ImVec2(aX + cWay * (cHalf + 2.f * u), cMiddle), ImVec2(aX + cWay * (cHalf + 15.f * u), cMiddle), Shaded(kBronze, 1.f, kSeen), std::max(1.f, u));
        Diamond(aList, aX + cWay * (cHalf + 17.f * u), cMiddle, 2.2f * u, Shaded(kBronze, 1.f, kSeen));
    }
    if (aLetter)
    {
        Centred(aList, pFont, 30.f * u, aX + 1.5f * u, cMiddle + 1.5f * u, static_cast<unsigned char>(aLetter), IM_COL32(0, 0, 0, 150));
        Centred(aList, pFont, 30.f * u, aX, cMiddle, static_cast<unsigned char>(aLetter), Shaded(kParchment, 1.f, kSeen + 0.3f));
    }

    // How many of each stand in the ring: "4 : 3", those who come first. Below four of them it doesn't move
    if (aTakers || aHolders)
    {
        const std::string cHeads = std::to_string(aTakers) + " : " + std::to_string(aHolders);
        const float cSize = 21.f * u;
        const ImVec2 cWideAs = pFont ? pFont->CalcTextSizeA(cSize, 1e6f, 0.f, cHeads.c_str()) : ImVec2(cHeads.size() * cSize * 0.5f, cSize);
        const float cLeft = aX - cWideAs.x / 2.f, cHigh = cMiddle - cHalf - cWideAs.y - 3.f * u;
        aList.AddRectFilled(ImVec2(cLeft - 7.f * u, cHigh - 1.f * u), ImVec2(cLeft + cWideAs.x + 7.f * u, cHigh + cWideAs.y + 1.f * u), Shaded(kIron, 1.f, kSeen), 3.f * u);
        aList.AddText(pFont, cSize, ImVec2(cLeft, cHigh), Shaded(aTakers >= 4 && aTakers > aHolders ? kBronze : kParchment, aTakers >= 4 && aTakers > aHolders ? 1.35f : 1.f, kSeen + 0.4f), cHeads.c_str());
    }
    if (!cIsTaken)
        return;
    // Who is taking it: the game's own bar filling in their colour, their small banner at its left
    const TerritorySide& cTaker = GetTerritorySide(aRaises);
    const Shade cLight{static_cast<float>(cTaker.Fill >> 16 & 0xFF), static_cast<float>(cTaker.Fill >> 8 & 0xFF), static_cast<float>(cTaker.Fill & 0xFF)};
    const Shade cDark{cLight.R * 0.45f, cLight.G * 0.45f, cLight.B * 0.45f};
    const float cUnit = 0.75f * u, cLong = (kBarWide + 2.f * kTip) * kSmall * kShrink * cUnit;
    const Pen cPen{aList, cUnit, aX + cLong / 2.f, pFont, pFont, kSeen + 0.2f};
    cPen.Bar((aY - 7.f * u) / cUnit, std::min<float>(aUp, 100.f) / 100.f, false, cDark, cLight);
    cBanner(aX - cLong / 2.f - 9.f * u, aY - 15.f * u, 11.f * u, aRaises, 0.45f * u);
}

float BattleBoard::DrawGate(ImDrawList& aList, float aMiddle, float aHeight, float aTop, const std::string& acName, const std::string& acDetail, float aPart, bool aIsBig, bool aIsMending) noexcept
{
    const float cUnit = aHeight / kStage, cBarUnit = cUnit * (aIsBig ? 1.7f : 1.2f);
    const auto cWrite = [&](ImFont* apFont, float aSize, float aY, const std::string& acText, ImU32 aColor) {
        const float cWide = apFont->CalcTextSizeA(aSize * kEm * cUnit, FLT_MAX, 0.f, acText.c_str()).x;
        Pen{aList, cUnit, aMiddle + cWide / 2.f, Find(kTitleFont), Find(kTextFont)}.Write(apFont, aSize, aY, acText, aColor);
    };
    cWrite(Find(kTitleFont), aIsBig ? 20.f : 14.f, aTop + (aIsBig ? 12.f : 9.f), Upper(acName), IM_COL32(255, 255, 255, 255));
    const float cBar = aTop + (aIsBig ? 27.f : 21.f), cWide = (kBarWide + 2.f * kTip) * (aIsBig ? kBig : kSmall) * kShrink * cBarUnit;
    const Pen cPen{aList, cBarUnit, aMiddle + cWide / 2.f, Find(kTitleFont), Find(kTextFont)};
    cPen.Bar(cBar * cUnit / cBarUnit, aPart, aIsBig, aIsMending ? kGreyDark : kRedDark, aIsMending ? kGrey : kRed);
    cWrite(Find(kTextFont), aIsBig ? 13.f : 11.f, cBar + (aIsBig ? 19.f : 14.f), acDetail, IM_COL32(225, 221, 211, 255));
    return cBar + (aIsBig ? 26.f : 20.f);
}

void BattleBoard::Draw(ImDrawList& aList, float aWidth, float aHeight, const BoardExtra& acExtra) noexcept
{
    const float cUnit = aHeight / kStage;
    const Pen cPen{aList, cUnit, aWidth - kRight * cUnit, Find(kTitleFont), Find(kTextFont)};
    const auto cNow = std::chrono::steady_clock::now();
    float y = kTop;

    // Every army that is still on its way, and how long it has left
    const auto cComing = [&](const char* acpAbove) {
        if (acExtra.Coming.empty())
            return;
        if (acpAbove)
            cPen.Write(cPen.pText, kDetail, y += 19.f, acpAbove, IM_COL32(201, 197, 187, 255));
        size_t shown = 0;
        for (const BoardExtra::Army& army : acExtra.Coming)
        {
            if (shown == kMostComing)
                break;
            const auto cLeft = std::chrono::ceil<std::chrono::seconds>(army.Arrives - cNow).count();
            std::string line = Upper(army.Name);
            if (army.Soldiers)
                line += "  " + std::to_string(army.Soldiers) + " MEN";
            line += cLeft > 0 ? "  IN " + std::to_string(cLeft / 60) + (cLeft % 60 < 10 ? ":0" : ":") + std::to_string(cLeft % 60) : std::string("  HERE");
            cPen.Line(y += 15.f, army.Side, line);
            ++shown;
        }
        if (acExtra.Coming.size() > shown)
            cPen.Write(cPen.pText, kDetail, y += 15.f, "AND " + std::to_string(acExtra.Coming.size() - shown) + " MORE", IM_COL32(201, 197, 187, 255));
    };

    if (!IsShown || IsFar)
    {
        if (acExtra.Coming.empty())
            return;
        cPen.Write(cPen.pTitle, kHead, y, Upper("Armies march on " + acExtra.Place));
        y += 3.f;
        if (!acExtra.Holder.empty())
            cPen.Line(y += 15.f, acExtra.HolderSide, "HELD BY " + Upper(acExtra.Holder));
        cComing(nullptr);
        return;
    }

    if (Detail != m_told)
    {
        m_told = Detail;
        m_toldAt = cNow;
    }
    cPen.Write(cPen.pTitle, kHead, y, Upper(Title));
    if (!IsOver)
    {
        const uint32_t cAll = AreWeAttacking ? Defenders : Attackers, cLeft = AreWeAttacking ? DefendersLeft : AttackersLeft;
        const uint32_t cOurs = AreWeAttacking ? Attackers : Defenders, cOursLeft = AreWeAttacking ? AttackersLeft : DefendersLeft;
        // The enemy's bar in the color of the enemy
        const uint32_t cCloth = GetTerritorySide(acExtra.Enemy).Fill;
        const Shade cLight{static_cast<float>(cCloth >> 16 & 0xFF), static_cast<float>(cCloth >> 8 & 0xFF), static_cast<float>(cCloth & 0xFF)};
        const Shade cDark{cLight.R * 0.4f, cLight.G * 0.4f, cLight.B * 0.4f};
        const bool cHasColor = acExtra.Enemy < kTerritorySides.size();
        cPen.Bar(y + 11.f, cAll ? static_cast<float>(cLeft) / static_cast<float>(cAll) : 0.f, true, cHasColor ? cDark : kRedDark, cHasColor ? cLight : kRed);
        cPen.Line(y += 29.f, acExtra.Enemy, Upper(Enemies) + "  " + std::to_string(cLeft) + " / " + std::to_string(cAll));
        cPen.Line(y += 16.f, acExtra.Ally, Upper(Allies) + "  " + std::to_string(cOursLeft) + " / " + std::to_string(cOurs));
    }
    else
        y += 4.f;
    if (HasPeople)
        cPen.Write(cPen.pText, kLine, y += 16.f, "PEOPLE  " + std::to_string(Saved) + (IsOver ? " SAVED,  " : " SAFE,  ") + (Running && !IsOver ? std::to_string(Running) + " RUNNING,  " : std::string()) + (Taken ? std::to_string(Taken) + " CAUGHT,  " : std::string()) + std::to_string(Dead) + " DEAD");
    if (!IsOver && Hold)
    {
        cPen.Write(cPen.pText, kDetail, y += 19.f, Upper(Taking));
        cPen.Bar(y += 9.f, static_cast<float>(Hold) / 100.f, false, kGreyDark, kGrey);
    }
    if (!IsOver)
        cComing("MORE ON THE WAY");
    if (Detail.empty() || (!IsOver && cNow - m_toldAt > kTellsFor))
        return;

    y += 19.f;
    std::string line;
    for (size_t from = 0; from < Detail.size();)
    {
        const size_t cEnd = std::min(Detail.find(' ', from), Detail.size());
        const std::string cWord = Detail.substr(from, cEnd - from);
        if (!line.empty() && (line.back() == '.' || cPen.pText->CalcTextSizeA(kDetail * kEm * cUnit, FLT_MAX, 0.f, (line + " " + cWord).c_str()).x > kDetailWide * cUnit))
        {
            cPen.Write(cPen.pText, kDetail, y, line, IM_COL32(255, 255, 255, 225));
            y += 14.f;
            line.clear();
        }
        line += (line.empty() ? "" : " ") + cWord;
        from = cEnd + 1;
    }
    cPen.Write(cPen.pText, kDetail, y, line, IM_COL32(255, 255, 255, 225));
}
