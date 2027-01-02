#include <TiltedOnlinePCH.h>
#include <Services/ModKeys.h>

#include <Services/TerritoryService.h>
#include <Services/ImguiService.h>
#include <Services/OverlayService.h>
#include <Services/PapyrusService.h>
#include <Services/PartyService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedMapService.h>
#include <Services/TransportService.h>
#include <Systems/RenderSystemD3D11.h>

#include <Forms/TESForm.h>
#include <Games/References.h>
#include <Games/TES.h>
#include <PlayerCharacter.h>
#include <Events/DisconnectedEvent.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Events/UpdateEvent.h>
#include <Messages/NotifyBattle.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifySight.h>
#include <Messages/RequestSight.h>
#include <Messages/SendChatMessageRequest.h>
#include <Structs/BattleLeader.h>
#include <Structs/BattleMuster.h>
#include <Structs/BattleRoad.h>
#include <Structs/Hideouts.h>
#include <Structs/LookoutPlaces.h>
#include <Structs/PlaceSize.h>

#include <BSGraphics/BSGraphicsRenderer.h>
#include <Games/Skyrim/Interface/IMenu.h>
#include <Games/Skyrim/Interface/Menus/HUDMenuUtils.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Interface/MenuControls.h>
#include <Misc/BSFixedString.h>
#include <World.h>

#include <imgui.h>

#include "CourierBirds.h"
#include "GoalWords.h"
#include "TerritoryPainter.h"
#include "TerritorySides.h"
#include "TerritoryMap.inl"
#include "TerritoryHeights.inl"
#include "TerritoryTown.inl"

#include <Xinput.h>

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

namespace
{
constexpr float kFadeIn = 5.f, kRecolor = 3.f; // per second
constexpr float kStage = 720.f;                // Skyrim's own stage is that high, everything is measured on it
constexpr float kEm = 1.445f;                  // see BattleBoard
constexpr uint8_t kNoSide = 0xFF;

constexpr uint32_t kAllyColor = 0x3F9E4D, kEnemyColor = 0xB02A22, kNeutralColor = 0x8C877C;

constexpr uint8_t kOutside = 0xFE;                          // the side of what isn't Skyrim: a border against every other one
constexpr float kVillageReach = 30.f, kSeatReach = 34.f, kTentsReach = 13.f;    // how far a place's land goes, in points of the map
constexpr size_t kFarm = 29;                                // the Dragonborn's, it has more land than a village
constexpr float kFaint = 0.42f;                             // of a flag nobody points at
// The world says how high the map's camera goes (MNAM in the game's files), and the game draws nothing farther than a fixed distance
constexpr float kMostHeight = 350000.f, kMapSight = 900000.f;
// 31/12/2026: closer in with the wheel (the game stops at 50000), and straight from above from the start (the game: 50 degrees)
constexpr float kLeastHeight = 14000.f, kTilt = 90.f;
constexpr size_t kCameraData = 0x198;                       // in TESWorldSpace: the lowest camera, the highest, its tilt

struct Rgb
{
    float R, G, B;
};
constexpr Rgb ToRgb(uint32_t aColor) noexcept
{
    return {static_cast<float>(aColor >> 16 & 0xFF) / 255.f, static_cast<float>(aColor >> 8 & 0xFF) / 255.f, static_cast<float>(aColor & 0xFF) / 255.f};
}
ImU32 ToInk(uint32_t aColor, float aAlpha) noexcept
{
    return IM_COL32(aColor >> 16 & 0xFF, aColor >> 8 & 0xFF, aColor & 0xFF, static_cast<int>(std::clamp(aAlpha, 0.f, 1.f) * 255.f));
}

ImFont* FindFont(const char* acpName) noexcept
{
    for (ImFont* pFont : ImGui::GetIO().Fonts->Fonts)
    {
        if (std::strcmp(pFont->GetDebugName(), acpName) == 0)
            return pFont;
    }
    return ImGui::GetFont();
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

// As it can be written here: the letters of the font only, and no "the" in front
std::string Clean(std::string aText) noexcept
{
    std::erase_if(aText, [](char aLetter) { return aLetter < 0x20 || aLetter > 0x7E; });
    if (aText.starts_with("the ") || aText.starts_with("The "))
        aText.erase(0, 4);
    if (!aText.empty() && aText[0] >= 'a' && aText[0] <= 'z')
        aText[0] -= 'a' - 'A';
    return aText.substr(0, 40);
}

// +35, 0 or -60
std::string Signed(int aNumber) noexcept
{
    return aNumber ? fmt::format("{:+}", aNumber) : "0";
}

// 12,300
std::string Count(uint32_t aNumber) noexcept
{
    std::string text = std::to_string(aNumber);
    for (int at = static_cast<int>(text.size()) - 3; at > 0; at -= 3)
        text.insert(at, 1, ',');
    return text;
}

// 4:05
std::string ToClock(int aSeconds) noexcept
{
    return aSeconds < 3600 ? fmt::format("{}:{:02}", aSeconds / 60, aSeconds % 60) : fmt::format("{}:{:02}:{:02}", aSeconds / 3600, aSeconds / 60 % 60, aSeconds % 60);
}

std::string SignOf(uint8_t aSide) noexcept
{
    const uint32_t cCode = 0xE010 + aSide; // three bytes in UTF-8
    return {static_cast<char>(0xE0 | cCode >> 12), static_cast<char>(0x80 | (cCode >> 6 & 0x3F)), static_cast<char>(0x80 | (cCode & 0x3F))};
}

// Thin letters with a soft shadow, as the game writes on its map
struct Pen
{
    ImDrawList& List;
    float Unit;
    ImFont* pTitle;
    ImFont* pText;

    Pen(ImDrawList& aList, float aHeight) noexcept
        : List(aList)
        , Unit(aHeight / kStage)
        , pTitle(FindFont("Battle 27"))
        , pText(FindFont("Battle 20"))
    {
    }

    [[nodiscard]] ImFont* FontFor(float aSize) const noexcept { return aSize > 21.f ? pTitle : pText; }
    [[nodiscard]] float Wide(float aSize, const std::string& acText) const noexcept { return FontFor(aSize)->CalcTextSizeA(aSize * kEm * Unit, FLT_MAX, 0.f, acText.c_str()).x; }

    // The size, or a smaller one when the text is wider than aMost pixels
    [[nodiscard]] float Fit(float aSize, const std::string& acText, float aMost) const noexcept
    {
        const float cWide = Wide(aSize, acText);
        return cWide > aMost && aMost > 0.f ? std::max(aSize * 0.5f, aSize * aMost / cWide) : aSize;
    }

    // aX and aY in pixels, aY is the line the letters stand on. aAlign: 0 begins there, 0.5 is centered, 1 ends there
    void Write(float aSize, float aX, float aY, const std::string& acText, ImU32 aColor, float aAlign = 0.f, float aShadow = 1.f) const noexcept
    {
        ImFont* const pFont = FontFor(aSize);
        const float cHigh = aSize * kEm * Unit, cAlpha = static_cast<float>(aColor >> IM_COL32_A_SHIFT & 0xFF) / 255.f * aShadow;
        const ImVec2 cAt(std::floor(aX - aAlign * pFont->CalcTextSizeA(cHigh, FLT_MAX, 0.f, acText.c_str()).x), std::floor(aY - pFont->Ascent * cHigh / pFont->FontSize));
        static constexpr float s_shadow[][3] = {{-1.f, 0.f, 70.f}, {1.f, 0.f, 90.f}, {0.f, -1.f, 70.f}, {0.f, 1.f, 90.f}, {1.f, 1.f, 150.f}, {2.f, 1.f, 70.f}, {1.f, 2.f, 70.f}, {2.f, 2.f, 60.f}};
        const float cStep = std::max(1.f, Unit * 0.8f);
        for (const auto& [x, y, alpha] : s_shadow)
            List.AddText(pFont, cHigh, ImVec2(cAt.x + x * cStep, cAt.y + y * cStep), IM_COL32(0, 0, 0, static_cast<int>(alpha * cAlpha)), acText.c_str());
        List.AddText(pFont, cHigh, cAt, aColor, acText.c_str());
    }

    // A small banner that hangs from its upper edge, with the sign on it. aX, aY: the middle of that edge, in pixels
    void Banner(float aX, float aY, float aWide, uint8_t aSide, float aAlpha) const noexcept
    {
        const TerritorySide& cSide = GetTerritorySide(aSide);
        const float cHalf = aWide * Unit / 2.f, cHigh = aWide * 1.42f * Unit, cNotch = aWide * 0.26f * Unit;
        const auto cShape = [&](float aGrow, ImU32 aColor) {
            const float cL = aX - cHalf - aGrow, cR = aX + cHalf + aGrow, cT = aY - aGrow, cB = aY + cHigh + aGrow, cM = aY + cHigh - cNotch + aGrow;
            List.AddQuadFilled(ImVec2(cL, cT), ImVec2(aX, cT), ImVec2(aX, cM), ImVec2(cL, cB), aColor);
            List.AddQuadFilled(ImVec2(aX, cT), ImVec2(cR, cT), ImVec2(cR, cB), ImVec2(aX, cM), aColor);
        };
        cShape(std::max(2.f, 1.9f * Unit), ToInk(0x000000, 0.65f * aAlpha));
        cShape(std::max(1.f, 1.0f * Unit), ToInk(cSide.Edge, aAlpha));
        cShape(0.f, ToInk(cSide.Fill, aAlpha));
        if (aSide >= kTerritorySides.size())
            return;
        // The signs are 0.74 of a line's height wide, and stand 0.03 below the line
        const float cSize = aWide * 0.86f / 0.74f * Unit;
        const std::string cSign = SignOf(aSide);
        const ImVec2 cAt(std::floor(aX - cSize * 0.37f), std::floor(aY + aWide * 0.60f * Unit - (pTitle->Ascent / pTitle->FontSize - 0.34f) * cSize));
        List.AddText(pTitle, cSize, cAt, ToInk(cSide.Sign, aAlpha), cSign.c_str());
    }

    // Dark behind letters, softly fading out above, below and towards the middle of the screen
    void Dim(float aEdge, float aFull, float aGone, float aTop, float aBottom, float aAlpha) const noexcept
    {
        const float cFade = 40.f * Unit;
        const auto cPiece = [&](float aFrom, float aTo, float aY0, float aY1, float aLeft0, float aRight0, float aLeft1, float aRight1) {
            if (aFrom > aTo)
                std::swap(aFrom, aTo), std::swap(aLeft0, aRight0), std::swap(aLeft1, aRight1);
            const auto cInk = [&](float aMuch) { return ToInk(0x000000, aMuch * aAlpha); };
            List.AddRectFilledMultiColor(ImVec2(aFrom, aY0), ImVec2(aTo, aY1), cInk(aLeft0), cInk(aRight0), cInk(aRight1), cInk(aLeft1));
        };
        constexpr float kDark = 0.66f, kLess = 0.46f;
        cPiece(aEdge, aFull, aTop - cFade, aTop, 0.f, 0.f, kDark, kLess);
        cPiece(aEdge, aFull, aTop, aBottom, kDark, kLess, kDark, kLess);
        cPiece(aEdge, aFull, aBottom, aBottom + cFade, kDark, kLess, 0.f, 0.f);
        cPiece(aFull, aGone, aTop - cFade, aTop, 0.f, 0.f, kLess, 0.f);
        cPiece(aFull, aGone, aTop, aBottom, kLess, 0.f, kLess, 0.f);
        cPiece(aFull, aGone, aBottom, aBottom + cFade, kLess, 0.f, 0.f, 0.f);
    }

    // Dark behind a few words, softly gone on all sides
    void Plate(float aX, float aHalf, float aTop, float aBottom, float aAlpha) const noexcept
    {
        const ImU32 cDark = ToInk(0x0A0606, aAlpha), cGone = ToInk(0x0A0606, 0.f);
        const float cSoft = 9.f * Unit, cInner = aHalf * 0.55f;
        const float cAcross[]{aX - aHalf, aX - cInner, aX + cInner, aX + aHalf}, cDown[]{aTop - cSoft, aTop, aBottom, aBottom + cSoft};
        const auto cInk = [&](int aColumn, int aRow) { return (aColumn == 1 || aColumn == 2) && (aRow == 1 || aRow == 2) ? cDark : cGone; };
        for (int x = 0; x < 3; ++x)
        {
            for (int y = 0; y < 3; ++y)
                List.AddRectFilledMultiColor(ImVec2(cAcross[x], cDown[y]), ImVec2(cAcross[x + 1], cDown[y + 1]), cInk(x, y), cInk(x + 1, y), cInk(x + 1, y + 1), cInk(x, y + 1));
        }
    }

    // The game's line between two diamonds
    void Rule(float aLeft, float aRight, float aY, float aAlpha) const noexcept
    {
        const float cTip = 4.f * Unit, cThick = std::max(1.f, Unit);
        List.AddLine(ImVec2(aLeft + cTip * 2.f, aY), ImVec2(aRight - cTip * 2.f, aY), ToInk(0xBBBDBF, 0.8f * aAlpha), cThick);
        for (const float cX : {aLeft + cTip, aRight - cTip})
            List.AddQuad(ImVec2(cX - cTip, aY), ImVec2(cX, aY - cTip), ImVec2(cX + cTip, aY), ImVec2(cX, aY + cTip), ToInk(0xBBBDBF, 0.9f * aAlpha), cThick);
    }

    // Dark, with a thin line around it and the game's diamonds in the corners. In pixels
    void Frame(float aLeft, float aTop, float aRight, float aBottom, float aAlpha) const noexcept
    {
        const ImVec2 cCorner(std::floor(aLeft), std::floor(aTop)), cEnd(std::floor(aRight), std::floor(aBottom));
        List.AddRectFilled(cCorner, cEnd, ToInk(0x0B0A09, 0.94f * aAlpha));
        List.AddRect(cCorner, cEnd, ToInk(0xBBBDBF, 0.55f * aAlpha), 0.f, 0, std::max(1.f, Unit));
        for (const float cX : {cCorner.x, cEnd.x})
        {
            for (const float cY : {cCorner.y, cEnd.y})
            {
                const float cTip = 5.f * Unit;
                List.AddQuadFilled(ImVec2(cX - cTip, cY), ImVec2(cX, cY - cTip), ImVec2(cX + cTip, cY), ImVec2(cX, cY + cTip), ToInk(0x0B0A09, aAlpha));
                List.AddQuad(ImVec2(cX - cTip, cY), ImVec2(cX, cY - cTip), ImVec2(cX + cTip, cY), ImVec2(cX, cY + cTip), ToInk(0xBBBDBF, 0.9f * aAlpha), std::max(1.f, Unit));
            }
        }
    }

    // In lines that aren't wider than aMost pixels
    [[nodiscard]] std::vector<std::string> Wrap(float aSize, const std::string& acText, float aMost, size_t aLines) const noexcept
    {
        std::vector<std::string> lines{""};
        std::istringstream words(acText);
        for (std::string word; words >> word;)
        {
            const std::string cLonger = lines.back().empty() ? word : lines.back() + " " + word;
            if (lines.back().empty() || Wide(aSize, cLonger) <= aMost)
                lines.back() = cLonger;
            else if (lines.size() < aLines)
                lines.push_back(word);
            else
            {
                lines.back() += "...";
                break;
            }
        }
        return lines;
    }

    // The game's drawing of a key
    float Key(float aX, float aY, const std::string& acLetter, float aAlpha) const noexcept
    {
        const float cHigh = 15.f * Unit, cWide = std::max(cHigh, Wide(13.f, acLetter) + 8.f * Unit);
        List.AddRectFilled(ImVec2(aX, aY - cHigh + 3.f * Unit), ImVec2(aX + cWide, aY + 3.f * Unit), ToInk(0xE8E4DA, 0.92f * aAlpha), 2.5f * Unit);
        Write(13.f, aX + cWide / 2.f, aY - 0.4f * Unit, acLetter, ToInk(0x14120F, aAlpha), 0.5f, 0.f);
        return cWide;
    }
};

// One of the map's own steps, exchanged for ours. The map is the only menu with this list of steps, no other one gets touched
using TPostDisplay = void(__fastcall*)(IMenu*);
TPostDisplay RealPostDisplay = nullptr;

// As far as we need it, from powerof3's CommonLibSSE (RE/M/MapMenu.h and RE/L/LocalMapMenu.h)
struct OpenMap
{
    uint8_t pad0[0x3045C];
    bool IsLocalMapShown;
    uint8_t pad3045D[0x13];
    struct Mark
    {
        void* pName;
        uint32_t Reference; // its handle
        uint8_t padC[0x2C];
    };
    static_assert(sizeof(Mark) == 0x38);
    const Mark* pMarks;
    uint32_t MarksRoom, pad3047C;
    uint32_t MarksCount;
    uint8_t pad30484[0xB4];
    TESForm* pWorld; // whose map it is
    uint8_t pad30540[0x18];
    int32_t Chosen; // the mark the player points at, -1 for none
};
static_assert(offsetof(OpenMap, IsLocalMapShown) == 0x3045C && offsetof(OpenMap, pMarks) == 0x30470 && offsetof(OpenMap, MarksCount) == 0x30480 && offsetof(OpenMap, pWorld) == 0x30538 && offsetof(OpenMap, Chosen) == 0x30558);

// The arrow in the game's menus (RE/M/MenuCursor.h)
struct Cursor
{
    uint32_t pad0;
    float X, Y;           // in the picture of the game
    float Left, Top;      // it can't leave this frame
    float Right, Bottom;
};

const Cursor* FindCursor() noexcept
{
    POINTER_SKYRIMSE(Cursor*, s_cursor, 403551);
    return *s_cursor.Get();
}

// The city whose mark is chosen on the map, -1 for none
int FindMarked(const OpenMap& acMap) noexcept
{
    if (acMap.Chosen < 0 || static_cast<uint32_t>(acMap.Chosen) >= acMap.MarksCount || !acMap.pMarks)
        return -1;
    const TESObjectREFR* const pMark = TESObjectREFR::GetByHandle(acMap.pMarks[acMap.Chosen].Reference);
    for (size_t i = 0; pMark && i < kTerritoryCities.size(); ++i)
    {
        if (std::hypot(pMark->position.x - kTerritoryCities[i].X, pMark->position.y - kTerritoryCities[i].Y) < 200.f)
            return static_cast<int>(i);
    }
    return -1;
}

void __fastcall HookPostDisplay(IMenu* apMenu)
{
    // The local map has a depth of its own, that isn't the land
    if (!reinterpret_cast<const OpenMap*>(apMenu)->IsLocalMapShown)
    {
        World::Get().ctx().at<TerritoryService>().PaintLand();
        World::Get().ctx().at<TerritoryService>().HideMarks(apMenu);
    }
    RealPostDisplay(apMenu);
}

const OpenMap* FindMap() noexcept
{
    static const BSFixedString s_name("MapMenu");
    return UI::Get() ? reinterpret_cast<const OpenMap*>(UI::Get()->FindMenuByName(s_name)) : nullptr;
}

void HookMap(const OpenMap* apMap) noexcept
{
    constexpr size_t kPostDisplay = 6;
    if (RealPostDisplay)
        return;
    void** const pSteps = *reinterpret_cast<void** const*>(apMap);
    DWORD before = 0;
    if (!VirtualProtect(pSteps + kPostDisplay, sizeof(void*), PAGE_READWRITE, &before))
        return;
    RealPostDisplay = reinterpret_cast<TPostDisplay>(pSteps[kPostDisplay]);
    pSteps[kPostDisplay] = reinterpret_cast<void*>(&HookPostDisplay);
    VirtualProtect(pSteps + kPostDisplay, sizeof(void*), before, &before);
    spdlog::info("Territories: drawing on the map now");
}

bool IsDown(int aKey) noexcept
{
    if (!(GetAsyncKeyState(aKey) & 0x8000) || World::Get().GetOverlayService().GetActive())
        return false;
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId() && !SharedCharacter::IsMenuOpen("Console");
}

// Every village of BattleMuster gets land of its own, in their order: so they keep their numbers on the map
const std::vector<const BattleMuster*>& Villages() noexcept
{
    static const auto s_villages = [] {
        std::vector<const BattleMuster*> villages;
        for (const BattleMuster& post : BattleMuster::All())
        {
            const bool cIsSettled = post.Is == BattleMuster::Kind::kVillage || post.Is == BattleMuster::Kind::kTown || post.Is == BattleMuster::Kind::kCity;
            if (cIsSettled && post.Hold >= BattleRoad::kVillages)
                villages.push_back(&post);
        }
        return villages;
    }();
    return s_villages;
}

TerritoryField::Spot InPoints(float aX, float aY) noexcept
{
    return {(aX - kMapLeft) / kMapPoint, (aY - kMapBottom) / kMapPoint};
}

// acWeights as in TerritoryService::WeighPlaces
std::vector<TerritoryField::Spot> CityPoints(const std::vector<float>& acWeights) noexcept
{
    std::vector<TerritoryField::Spot> points;
    for (const TerritoryCity& city : kTerritoryCities)
    {
        points.push_back(InPoints(city.X, city.Y));
        if (points.size() <= acWeights.size())
            points.back().Weight = acWeights[points.size() - 1];
    }
    return points;
}

// The wall of the packed city of Lampstair (settlements/designs/lampstair), a little wider than it stands
constexpr float kLampstairWall[][2]{
    {-63079, 16709}, {-60889, 16940}, {-56092, 16940}, {-53604, 16940}, {-53191, 15495}, {-52804, 14593}, {-52426, 13930},
    {-50914, 13656}, {-50072, 12392}, {-50072, 7630}, {-50072, 2448}, {-50817, 1330}, {-55161, 1330}, {-56001, 1820}, {-57168, 1820},
    {-59592, 1517}, {-59592, 4620}, {-63986, 4620}, {-64686, 5040}, {-72458, 5040}, {-73312, 6534}, {-73312, 7700}, {-73662, 8540},
    {-73662, 10793}, {-73591, 12631}, {-73444, 15570}, {-72386, 17864}, {-69327, 18266}, {-66761, 18480}, {-65638, 18480},
    {-63558, 17786}};

std::vector<TerritoryField::Place> LandOf(const std::vector<const BattleMuster*>& acPlaces, const std::vector<float>& acWeights) noexcept
{
    std::vector<TerritoryField::Place> land;
    for (const BattleMuster* pPlace : acPlaces)
    {
        const size_t cWeight = kTerritoryCities.size() + land.size();
        land.push_back({InPoints(static_cast<float>(pPlace->Middle.X), static_cast<float>(pPlace->Middle.Y)), pPlace->Hold == kFarm ? kSeatReach : pPlace->Hold >= BattleRoad::kTents && pPlace->Hold < BattleRoad::kTents + 9 ? kTentsReach : kVillageReach, {}});
        if (cWeight < acWeights.size())
            land.back().Weight = acWeights[cWeight];
        // The new places of 57 have their land round the place itself, by its flags, not round the spot where their men gather
        if (pPlace->Hold >= BattleRoad::kSettlements + 20 && !pPlace->Poles.empty())
        {
            float x = 0.f, y = 0.f;
            for (const BattleGround::Point& cPole : pPlace->Poles)
                x += static_cast<float>(cPole.X), y += static_cast<float>(cPole.Y);
            land.back().At = InPoints(x / static_cast<float>(pPlace->Poles.size()), y / static_cast<float>(pPlace->Poles.size()));
        }
        for (const BattleMuster::Door& cDoor : pPlace->Doors)
            land.back().Core.push_back(InPoints(static_cast<float>(cDoor.At.X), static_cast<float>(cDoor.At.Y)));
        for (const BattleGround::Point& cPole : pPlace->Poles)
            land.back().Core.push_back(InPoints(static_cast<float>(cPole.X), static_cast<float>(cPole.Y)));
        if (pPlace->Hold == BattleRoad::kSettlements + 2) // Lampstair
        {
            for (const auto& at : kLampstairWall)
                land.back().Walls.push_back(InPoints(at[0], at[1]));
        }
        // The Dragonborn's land as it has been drawn for them
        if (pPlace->Hold == kFarm)
        {
            for (const auto& at : kDrawnTerritory)
                land.back().Own.push_back(InPoints(at[0], at[1]));
        }
    }
    return land;
}

// The height of the land there, for where writing on the map stands
float HeightAt(float aX, float aY) noexcept
{
    const float cX = std::clamp((aX - kMapLeft) / kHeightStep - 0.5f, 0.f, static_cast<float>(kHeightWide - 1));
    const float cY = std::clamp((aY - kMapBottom) / kHeightStep - 0.5f, 0.f, static_cast<float>(kHeightHigh - 1));
    const size_t cLeft = static_cast<size_t>(cX), cBottom = static_cast<size_t>(cY);
    const size_t cRight = std::min<size_t>(cLeft + 1, kHeightWide - 1), cTop = std::min<size_t>(cBottom + 1, kHeightHigh - 1);
    const float cAcross = cX - static_cast<float>(cLeft), cUp = cY - static_cast<float>(cBottom);
    const auto cAt = [](size_t aColumn, size_t aRow) { return static_cast<float>(kHeights[aRow * kHeightWide + aColumn]); };
    const float cLow = cAt(cLeft, cBottom) + (cAt(cRight, cBottom) - cAt(cLeft, cBottom)) * cAcross;
    const float cHigh = cAt(cLeft, cTop) + (cAt(cRight, cTop) - cAt(cLeft, cTop)) * cAcross;
    return cLow + (cHigh - cLow) * cUp;
}

// How high the map's camera goes is part of the world. Raised so far that the wheel goes out until all of Skyrim shows, and lowered for a closer look
void RaiseCamera(TESForm* apWorld) noexcept
{
    float* const pCamera = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(apWorld) + kCameraData);
    if (!(pCamera[0] > 1000.f && pCamera[1] >= pCamera[0] && pCamera[1] < kMostHeight && pCamera[2] > 0.f && pCamera[2] <= 90.f))
        return;
    spdlog::info("Territories: the map's camera was at {:.0f} to {:.0f}, tilted by {:.0f}", pCamera[0], pCamera[1], pCamera[2]);
    pCamera[0] = std::min(pCamera[0], kLeastHeight);
    pCamera[1] = kMostHeight;
    pCamera[2] = kTilt;
    // Somebody's settings may not let it look straight down
    if (Setting* const pSetting = INISettingCollection::Get()->GetSetting("fMapWorldMaxPitch:MapMenu"))
    {
        float most = 0.f;
        std::memcpy(&most, &pSetting->data, sizeof(most));
        spdlog::info("Territories: it could be tilted up to {:.0f}", most);
        if (most < kTilt)
            std::memcpy(&pSetting->data, &kTilt, sizeof(kTilt));
    }
}

// Seen from that high up, the far end of the land lies beyond what the game draws. While the world map is open it draws farther
void LookFar(bool aIsFar) noexcept
{
    static float s_was = 0.f;
    if ((s_was != 0.f) == aIsFar)
        return;
    POINTER_SKYRIMSE(float, s_sight, 238490);
    float* const pSight = s_sight.Get();
    DWORD before = 0;
    if (!pSight || (aIsFar && !(*pSight > 100000.f && *pSight < kMapSight)) || !VirtualProtect(pSight, sizeof(float), PAGE_READWRITE, &before))
        return;
    const float cWanted = aIsFar ? kMapSight : s_was;
    s_was = aIsFar ? *pSight : 0.f;
    *pSight = cWanted;
    VirtualProtect(pSight, sizeof(float), before, &before);
}

// By how much the game has shifted the camera for this picture, to smooth edges (BSGraphics::State), in parts of the clip space
void ReadShift(float& aX, float& aY) noexcept
{
    POINTER_SKYRIMSE(uint8_t, s_state, 411479);
    const uint8_t* const cpState = s_state.Get();
    aX = aY = 0.f;
    if (!cpState)
        return;
    const float cX = *reinterpret_cast<const float*>(cpState + 0x44), cY = *reinterpret_cast<const float*>(cpState + 0x48);
    if (std::abs(cX) < 0.01f && std::abs(cY) < 0.01f)
        aX = cX, aY = cY;
}

// Has the player just touched a controller? It points with the middle of the screen, the mouse with its arrow
bool HasPadMoved(uint32_t& aPacket) noexcept
{
    using TGetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
    static const TGetState s_get = [] {
        for (const char* cpName : {"xinput1_3.dll", "xinput1_4.dll", "xinput9_1_0.dll"})
        {
            if (const HMODULE cModule = GetModuleHandleA(cpName))
            {
                if (const auto cpCall = GetProcAddress(cModule, "XInputGetState"))
                    return reinterpret_cast<TGetState>(cpCall);
            }
        }
        return TGetState{};
    }();
    XINPUT_STATE state{};
    if (!s_get || s_get(0, &state) != ERROR_SUCCESS || state.dwPacketNumber == aPacket)
        return false;
    aPacket = state.dwPacketNumber;
    const XINPUT_GAMEPAD& pad = state.Gamepad;
    const auto cIsPushed = [](SHORT aStick) { return aStick > 9000 || aStick < -9000; };
    return pad.wButtons || pad.bLeftTrigger > 30 || pad.bRightTrigger > 30 || cIsPushed(pad.sThumbLX) || cIsPushed(pad.sThumbLY) || cIsPushed(pad.sThumbRX) || cIsPushed(pad.sThumbRY);
}

// Behind the cities the list of owners goes on with the villages: which place on the map of BattleRoad that is
constexpr size_t PlaceAt(size_t aIndex) noexcept
{
    return aIndex < std::size(kTerritoryCities) ? aIndex : BattleRoad::kVillages + aIndex - std::size(kTerritoryCities);
}

// The game's own, and whatever was built as large (31/12/2026)
size_t CountCities(const std::vector<uint8_t>& acOwners, uint8_t aSide) noexcept
{
    size_t count = 0;
    for (size_t i = 0; i < acOwners.size(); ++i)
        count += acOwners[i] == aSide && SizeOfPlace(PlaceAt(i)) == PlaceSize::kCity;
    return count;
}

bool HasVillage(const std::vector<uint8_t>& acOwners, uint8_t aSide) noexcept
{
    return std::find(acOwners.begin() + std::min(acOwners.size(), kTerritoryCities.size()), acOwners.end(), aSide) != acOwners.end();
}

// Without the war for all cities the message has no such fields
template <class T> constexpr bool kHasOwners = requires(const T& acMessage) {
    acMessage.Owners;
    acMessage.Threats;
    acMessage.Relations;
};
template <class T> constexpr bool kHasWorth = requires(const T& acMessage) {
    acMessage.CityWorth;
    acMessage.SideWorth;
    acMessage.Treasury;
};
template <class T> constexpr bool kHasNames = requires(const T& acMessage) {
    acMessage.Names;
    acMessage.Feelings;
};
// Where two sides stand in a list of all pairs: 0-1, 0-2 and so on, then 1-2. As many sides as make that many pairs
std::optional<size_t> FindPair(size_t aSide, size_t aOther, size_t aCount) noexcept
{
    const size_t cFirst = std::min(aSide, aOther), cSecond = std::max(aSide, aOther);
    size_t sides = 2;
    while (sides * (sides - 1) / 2 < aCount)
        ++sides;
    const size_t cAt = cFirst * sides - cFirst * (cFirst + 1) / 2 + (cSecond - cFirst - 1);
    return cFirst == cSecond || cSecond >= sides || cAt >= aCount ? std::nullopt : std::optional(cAt);
}

// The flags of the holds keep off the game's own marks, so that everything a player can travel to stays to be seen
std::vector<NiPoint3> s_marks; // where the marks of the open map stand in the world. Under m_lock
struct Box
{
    float Left, Top, Right, Bottom;
};
float s_detailsFrom = FLT_MAX; // where the details of the chosen side begin, so that nothing else lies on them
std::vector<Box> s_written; // the banners of the villages, so that no warning lies on one

float Covered(const Box& acA, const Box& acB) noexcept
{
    return std::max(0.f, std::min(acA.Right, acB.Right) - std::max(acA.Left, acB.Left)) * std::max(0.f, std::min(acA.Bottom, acB.Bottom) - std::max(acA.Top, acB.Top));
}

// A village or a camp under threat. Numbers from 9 up are places of BattleRoad, whatever gets built later included
struct Spot
{
    float X, Y, Z;
    std::string Name;
};

std::optional<Spot> FindSpot(size_t aPlace) noexcept
{
    const BattleMuster* const pPlace = aPlace >= kTerritoryCities.size() ? BattleMuster::At(aPlace) : nullptr;
    if (!pPlace)
        return std::nullopt;
    static constexpr std::pair<const char*, const char*> s_names[] = {{"shore", "the shore"}, {"reach", "the Reach"}, {"embassy", "the Thalmor Embassy"}, {"dunmethpass", "Dunmeth Pass"}, {"hammerfell", "Hammerfell"}, {"largashbur", "Largashbur"},
        {"icewater", "Icewater Jetty"}, {"dayspring", "Dayspring Canyon"}, {"vigilhall", "the Hall of the Vigilant"}, {"town", "the Dragonborn's town"}, {"valtheim", "Valtheim Towers"}};
    std::string name = pPlace->cpTitle ? pPlace->cpTitle : "";
    for (const auto& [word, called] : s_names)
    {
        if (name.empty() && std::string_view(word) == pPlace->cpName)
            name = called;
    }
    return Spot{static_cast<float>(pPlace->Middle.X), static_cast<float>(pPlace->Middle.Y), static_cast<float>(pPlace->Middle.Z), name.empty() ? std::string(pPlace->cpName) : name};
}

// Everything else is a city or a village
constexpr bool IsRoad(uint8_t aPlace) noexcept
{
    return aPlace == NotifyBattle::Fight::kOnTheRoad;
}

std::string NameOfPlace(const BattleMuster& acPlace) noexcept
{
    if (acPlace.cpTitle)
        return acPlace.cpTitle;
    const auto cSpot = FindSpot(acPlace.Hold);
    return cSpot ? cSpot->Name : std::string(acPlace.cpName);
}
} // namespace

#include "TerritoryCalls.inl"

TerritoryService::TerritoryService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_pPainter(std::make_unique<TerritoryPainter>())
    , m_pBirds(std::make_unique<CourierBirds>(aTransport))
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&TerritoryService::OnUpdate>(this);
    m_disconnectConnection = aDispatcher.sink<DisconnectedEvent>().connect<&TerritoryService::OnDisconnected>(this);
    m_battleConnection = aDispatcher.sink<NotifyBattle>().connect<&TerritoryService::OnBattle>(this);
    m_drawConnection = aImgui.OnDraw.connect<&TerritoryService::OnDraw>(this);
    m_chatConnection = aDispatcher.sink<NotifyChatMessageBroadcast>().connect<&TerritoryService::OnChat>(this);
    m_sightConnection = aDispatcher.sink<NotifySight>().connect<&TerritoryService::OnSight>(this);
    m_shotConnection = aDispatcher.sink<ProjectileLaunchedEvent>().connect<&TerritoryService::OnShot>(this);
}

TerritoryService::~TerritoryService() noexcept = default;

void TerritoryService::OnShot(const ProjectileLaunchedEvent& acEvent) noexcept
{
    m_pBirds->Shot(acEvent);
}

// Every town and village that's finished has its marker on the map and can be travelled to at once (30/12/2026). Some of the city mods hide
// theirs until somebody walks past, so the game is told to show them
void TerritoryService::MarkPlaces() noexcept
{
    static constexpr struct
    {
        const char* cpPlugin;
        uint32_t Id;
    } kMarks[]{{"TES Arena Amol.esp", 0x003484},       {"TES Blackmoor.esp", 0x1090FD},        {"TES DunstadGrove.esp", 0x00D7F7},
               {"Tes Arena Nimalten.esp", 0x014E4E},   {"Tes Arena NorthKeep.esp", 0x004A6F},  {"Tes Granite Hall.esp", 0x01015C},
               {"Tes Pagran Village.esp", 0x00A229},   {"Tes Vernim Wood.esp", 0x0057AE},      {"TogetherSettlements.esp", 0x001009},
               {"TogetherSettlements.esp", 0x00900B}, {"TogetherSettlements.esp", 0x02502B},
               {"TogetherSettlements.esp", 0x04500B}, {"TogetherSettlements.esp", 0x065021}, {"TogetherSettlements.esp", 0x08501A},
               {"TogetherSettlements.esp", 0x0C5019}, {"TogetherSettlements.esp", 0x0E5008}, {"TogetherSettlements.esp", 0x10501B},
               {"TogetherSettlements.esp", 0x125009}, {"TogetherSettlements.esp", 0x145009}, {"TogetherSettlements.esp", 0x16501F},
               {"TogetherSettlements.esp", 0x185009}, {"TogetherSettlements.esp", 0x1A501A}, {"TogetherSettlements.esp", 0x1C5018},
               {"TogetherSettlements.esp", 0x1E5018}, {"TogetherSettlements.esp", 0x20501A}, {"TogetherSettlements.esp", 0x225021},
               {"TogetherSettlements.esp", 0x245006}, {"TogetherSettlements.esp", 0x265005}, {"TogetherSettlements.esp", 0x2A5008},
               {"TogetherSettlements.esp", 0x2C500A}, {"TogetherSettlements.esp", 0x2E500B}, {"TogetherSettlements.esp", 0x305009},
               {"TogetherSettlements.esp", 0x32500C}, {"TogetherSettlements.esp", 0x34500A}, {"TogetherSettlements.esp", 0x365007},
               {"TogetherSettlements.esp", 0x38500B}, {"TogetherSettlements.esp", 0x3A5009}, {"TogetherSettlements.esp", 0x3C500A},
               {"TogetherSettlements.esp", 0x3E500A}, {"TogetherSettlements.esp", 0x405009}, {"TogetherSettlements.esp", 0x425008},
               {"AnotherOakwood.esp", 0x0014DB}, {"AuroraVillage.esp", 0x003A40}, {"Reich Corigate.esp", 0x00586A},
               {"Dunpar Wall.esp", 0x006611}, {"Laintar Dale.esp", 0x005A34}, {"WindstadVillage.esp", 0x0DAF2D},
               {"Labyrinthian - City of Bromjunaar.esp", 0x0043CE}, {"ThanedomValdnhold.esp", 0x09E591}, {"Stonecrest.esp", 0x003409},
               {"aaaGraniteHill.esp", 0x00465F}, {"Skyrim.esm", 0x05254D}};

    PlayerCharacter* pPlayer = PlayerCharacter::Get(); // GetNiNode isn't const
    if (m_hasMarked || !m_transport.IsOnline() || !pPlayer || !pPlayer->GetNiNode() || SharedCharacter::IsLoadingScreenUp())
        return;
    const void* pFunction = m_world.ctx().at<PapyrusService>().Get("ObjectReference", "AddToMap");
    if (!pFunction)
        return; // the game hasn't named it yet
    m_hasMarked = true;
    const PapyrusFunction<void, TESObjectREFR, bool> cAddToMap(pFunction);
    uint32_t marked = 0;
    for (const auto& mark : kMarks)
    {
        const Mod* pMod = ModManager::Get()->GetByName(mark.cpPlugin);
        const auto* pRef = pMod && pMod->IsLoaded() ? Cast<TESObjectREFR>(TESForm::GetById(pMod->GetFormId(mark.Id))) : nullptr;
        if (!pRef)
            continue;
        cAddToMap(pRef, true);
        m_ownMarks.insert(pRef->formID);
        ++marked;
    }
    spdlog::info("Territories: {} finished places marked on the map", marked);
}

void TerritoryService::OnDisconnected(const DisconnectedEvent&) noexcept
{
    std::scoped_lock _(m_lock);
    m_owners.clear();
    m_relations.clear();
    m_feelings.clear();
    m_names = {};
    m_standings = {};
    m_threats.clear();
    m_contested = 0;
    m_cities.clear();
    m_trails.clear();
    m_sides.clear();
    m_treasuries.clear();
    m_fights.clear();
    m_pointed = {};
    m_pointing = 0.f;
    m_seats.clear();
    m_aimed = TerritoryField::kNobody;
    m_lit = {};
    m_sworn = kNoSide;
    m_poles.clear();
    m_wishes.clear();
    m_fallen.clear();
    m_answer.clear();
    m_ordered.clear();
    m_pinned = -1;
    m_pinning = 0.f;
    m_carriers.clear();
    m_captains.clear();
    m_leaders.clear();
    m_sight.clear();
    m_changes.clear();
    m_pBirds->Clear();
    m_hasMarked = false;
    LookFar(false);
}

namespace
{
template <class T> void ReadWorth(const T& acMessage, auto& aCities, auto& aSides, auto& aTreasuries) noexcept
{
    if constexpr (kHasWorth<T>)
    {
        const auto cCopy = [](const auto& acFrom, auto& aTo) {
            if (acFrom.empty())
                return; // nothing new
            aTo.clear();
            // Named one by one, so that a field that isn't there stops the build instead of staying 0
            for (const auto& worth : acFrom)
                aTo.push_back({worth.People, worth.Captives, worth.GoldPerDay, worth.SoldiersPerDay, worth.Soldiers, worth.MostSoldiers, worth.Gear, worth.Flags, worth.PeopleMost});
        };
        cCopy(acMessage.CityWorth, aCities);
        cCopy(acMessage.SideWorth, aSides);
        if (!acMessage.Treasury.empty())
            aTreasuries.assign(acMessage.Treasury.begin(), acMessage.Treasury.end());
    }
}

template <class T> void ReadNames(const T& acMessage, auto& aNames, auto& aFeelings, auto& aStandings) noexcept
{
    if constexpr (kHasNames<T>)
    {
        if (!acMessage.Feelings.empty())
            aFeelings.assign(acMessage.Feelings.begin(), acMessage.Feelings.end());
        for (const auto& name : acMessage.Names)
        {
            if (name.Side < aNames.size())
                aNames[name.Side] = {Clean(name.Name.c_str()), Clean(name.People.c_str())};
        }
        if constexpr (requires { acMessage.Standings; })
        {
            if (!acMessage.Names.empty() || !acMessage.Standings.empty()) // they come together
                aStandings = {};
            for (const auto& standing : acMessage.Standings)
            {
                if (standing.Side < aStandings.size())
                    aStandings[standing.Side] = standing.Value;
            }
        }
    }
}

template <class TFight, class T> void ReadFights(const T& acMessage, std::vector<TFight>& aFights) noexcept
{
    if constexpr (requires { acMessage.Fights; })
    {
        if (acMessage.Fights.empty())
            return; // nothing new
        const auto cNow = std::chrono::steady_clock::now();
        aFights.clear();
        for (const auto& from : acMessage.Fights)
        {
            TFight fight{from.City, from.X, from.Y};
            if constexpr (requires { from.Z; })
                fight.Z = from.Z;
            for (const auto& troop : from.Troops)
                fight.Troops.push_back({troop.Side, troop.IsAttacking, troop.Soldiers, troop.Sent, cNow + std::chrono::seconds(troop.Seconds)});
            aFights.push_back(std::move(fight));
        }
    }
}

template <class T> void Read(const T& acMessage, auto&& aOwners, auto&& aRelations, auto&& aContested, auto&& aThreat) noexcept
{
    if constexpr (kHasOwners<T>)
    {
        if (acMessage.Owners.empty())
            return;
        aOwners(acMessage.Owners);
        aContested(acMessage.Contested);
        if (!acMessage.Relations.empty())
            aRelations(acMessage.Relations);
        for (const auto& threat : acMessage.Threats)
            aThreat(threat.City, threat.Side, threat.Seconds);
    }
}
// The roads a trail has yet to walk, and camps that can be taken with whoever has them: not every server says
template <class T> std::vector<uint8_t> ReadAhead(const T& acTrail) noexcept
{
    if constexpr (requires { acTrail.Ahead; })
        return {acTrail.Ahead.begin(), acTrail.Ahead.end()};
    else
        return {};
}
template <class T> void ReadSeats(const T& acMessage, auto& aSeats) noexcept
{
    if constexpr (requires { acMessage.Seats; })
    {
        if (acMessage.Owners.empty())
            return;
        aSeats.clear();
        for (const auto& seat : acMessage.Seats)
            aSeats.emplace_back(static_cast<uint8_t>(seat.Place), static_cast<uint8_t>(seat.Side));
    }
}
// Flags, the side this player serves, and what the leaders are after
template <class T> void ReadPoles(const T& acMessage, auto& aPoles, auto& aSworn, auto& aWishes) noexcept
{
    if (acMessage.Owners.empty())
        return;
    aPoles.clear();
    const auto cAdd = [&](const auto& acFlags) {
        for (const auto& flag : acFlags)
        {
            if (flag.Place != T::Flag::kShow)
                aPoles.push_back({flag.Place, flag.Index, flag.Count, flag.Side, flag.Raises, flag.Up});
        }
    };
    cAdd(acMessage.Flags);
    if constexpr (requires { acMessage.Poles; })
        cAdd(acMessage.Poles);
    if constexpr (requires { acMessage.Sworn; })
        aSworn = acMessage.Sworn;
    if constexpr (requires { acMessage.Wishes; })
    {
        if (acMessage.SideWorth.empty())
            return; // nothing new
        aWishes.clear();
        for (const auto& wish : acMessage.Wishes)
            aWishes.push_back({wish.Side, wish.What, wish.Place});
    }
}
} // namespace

void TerritoryService::OnBattle(const NotifyBattle& acMessage) noexcept
{
    const auto cNow = Clock::now();
    std::scoped_lock _(m_lock);
    m_pBirds->Hear(acMessage);
    const std::vector<Worth> cBefore = m_cities;
    ReadWorth(acMessage, m_cities, m_sides, m_treasuries);
    MarkChanges(cBefore);
    m_carriers.clear();
    for (const auto& carrier : acMessage.Carriers)
    {
        if (carrier.Is == NotifyBattle::Carrier::kFlies)
            m_carriers.push_back({carrier.What, carrier.Side, carrier.From, carrier.To, carrier.IsAround, static_cast<float>(std::max(carrier.All, 1u)), cNow + std::chrono::seconds(carrier.Seconds), {static_cast<float>(carrier.X), static_cast<float>(carrier.Y), static_cast<float>(carrier.Z)},
                                  {static_cast<float>(carrier.ToX), static_cast<float>(carrier.ToY), static_cast<float>(carrier.ToZ)}});
    }
    m_leaders.clear();
    for (const auto& leader : acMessage.Leaders)
    {
        if (leader.Side < BattleLeader::kCount)
            m_leaders.push_back({leader.Side, leader.Is, static_cast<float>(leader.X), static_cast<float>(leader.Y), leader.Minutes});
    }
    m_captains.clear();
    for (const auto& captain : acMessage.Captains)
        m_captains.push_back({captain.Is, captain.To, static_cast<float>(captain.X), static_cast<float>(captain.Y), captain.Men, Clean(captain.Name.c_str())});
    ReadNames(acMessage, m_names, m_feelings, m_standings);
    ReadFights(acMessage, m_fights);
    ReadSeats(acMessage, m_seats);
    ReadPoles(acMessage, m_poles, m_sworn, m_wishes);
    ReadCalls(acMessage);
    s_goals.assign(acMessage.Goals.begin(), acMessage.Goals.end());
    Read(
        acMessage,
        [&](const auto& acOwners) {
            m_owners.assign(acOwners.begin(), acOwners.end());
            m_threats.clear();
        },
        [&](const auto& acRelations) { m_relations.assign(acRelations.begin(), acRelations.end()); }, [&](uint32_t aContested) { m_contested = aContested; },
        [&](uint8_t aCity, uint8_t aSide, uint32_t aSeconds) { m_threats.push_back({aCity, aSide, cNow + std::chrono::seconds(aSeconds)}); });
    if (!acMessage.Owners.empty())
    {
        m_trails.clear();
        for (const auto& trail : acMessage.Trails)
            AddTrail(trail.Side, trail.Done, {trail.Places.begin(), trail.Places.end()}, ReadAhead(trail));
    }
    SortThreats();
}

// Whoever watches a place sees at once that somebody died there
void TerritoryService::MarkChanges(const std::vector<Worth>& acBefore) noexcept
{
    constexpr auto kAddsUp = std::chrono::seconds(6);
    const auto cNow = Clock::now();
    m_changes.resize(m_cities.size());
    for (size_t i = 0; i < m_cities.size() && acBefore.size() == m_cities.size(); ++i)
    {
        const std::array<int, 2> cBy{static_cast<int>(m_cities[i].People) - static_cast<int>(acBefore[i].People), static_cast<int>(m_cities[i].Soldiers) - static_cast<int>(acBefore[i].Soldiers)};
        for (size_t which = 0; which < cBy.size(); ++which)
        {
            Change& change = m_changes[i][which];
            if (cBy[which])
                change = {cNow - change.At < kAddsUp ? change.By + cBy[which] : cBy[which], cNow};
        }
    }
}

// Whoever arrives first is written next to the city, the others above
void TerritoryService::SortThreats() noexcept
{
    std::stable_sort(m_threats.begin(), m_threats.end(), [](const Threat& acLeft, const Threat& acRight) { return acLeft.Arrives < acRight.Arrives; });
}

// The roads themselves are known here, the server only says which places and how far
void TerritoryService::AddTrail(uint8_t aSide, uint32_t aDone, const std::vector<uint8_t>& acPlaces, const std::vector<uint8_t>& acAhead) noexcept
{
    constexpr uint8_t kTaken = NotifyBattle::Trail::kTaken;
    const auto cFind = [](size_t aPlace) -> std::optional<std::array<float, 3>> {
        if (aPlace < kTerritoryCities.size())
            return std::array<float, 3>{static_cast<float>(kTerritoryCities[aPlace].X), static_cast<float>(kTerritoryCities[aPlace].Y), static_cast<float>(kTerritoryCities[aPlace].Z)};
        if (const auto cSpot = FindSpot(aPlace))
            return std::array<float, 3>{cSpot->X, cSpot->Y, cSpot->Z};
        return std::nullopt;
    };
    Trail trail;
    trail.Side = aSide;
    for (size_t i = 0; i < acPlaces.size(); ++i)
    {
        const size_t cPlace = acPlaces[i] & ~kTaken;
        const bool cIsLast = i + 1 == acPlaces.size();
        const auto cHere = cFind(cPlace);
        if (cHere && (!cIsLast || aDone >= 1000))
            trail.Places.emplace_back(*cHere, (acPlaces[i] & kTaken) != 0);
        if (cIsLast)
            break;
        const size_t cNext = acPlaces[i + 1] & ~kTaken;
        const float cPart = i + 2 == acPlaces.size() ? static_cast<float>(std::min(aDone, 1000u)) / 1000.f : 1.f;
        if (const BattleRoad* const pRoad = BattleRoad::Of(cPlace, cNext))
        {
            const double cEnd = pRoad->GetLength() * cPart;
            for (double way = 0.; way < cEnd; way += 1500.)
            {
                const auto cAt = pRoad->At(way);
                trail.Line.push_back({cAt.X, cAt.Y, cAt.Z});
            }
            const auto cAt = pRoad->At(cEnd);
            trail.Line.push_back({cAt.X, cAt.Y, cAt.Z});
        }
        else if (const auto cThere = cFind(cNext); cHere && cThere)
        {
            trail.Line.push_back(*cHere);
            trail.Line.push_back({(*cHere)[0] + ((*cThere)[0] - (*cHere)[0]) * cPart, (*cHere)[1] + ((*cThere)[1] - (*cHere)[1]) * cPart, (*cHere)[2] + ((*cThere)[2] - (*cHere)[2]) * cPart});
        }
    }
    if (trail.Line.empty())
        return;
    // What is left of the leg it is on, and the legs behind that
    const auto cWalk = [&](size_t aFrom, size_t aTo, float aStart) {
        if (const BattleRoad* const pRoad = BattleRoad::Of(aFrom, aTo))
        {
            // The points lie at fixed distances along the road, so the dashes stay where they are while the army walks up to them
            const double cLength = pRoad->GetLength(), cFrom = cLength * aStart;
            const auto cPush = [&](double aWay) {
                const auto cAt = pRoad->At(aWay);
                trail.Ahead.push_back({cAt.X, cAt.Y, cAt.Z});
            };
            if (trail.Ahead.empty())
                cPush(cFrom);
            for (double way = (std::floor(cFrom / 1500.) + 1.) * 1500.; way < cLength; way += 1500.)
                cPush(way);
            cPush(cLength);
        }
        else if (const auto cHere = cFind(aFrom), cThere = cFind(aTo); cHere && cThere)
        {
            trail.Ahead.push_back({(*cHere)[0] + ((*cThere)[0] - (*cHere)[0]) * aStart, (*cHere)[1] + ((*cThere)[1] - (*cHere)[1]) * aStart, (*cHere)[2] + ((*cThere)[2] - (*cHere)[2]) * aStart});
            trail.Ahead.push_back(*cThere);
        }
    };
    if (acPlaces.size() >= 2 && aDone < 1000)
        cWalk(acPlaces[acPlaces.size() - 2] & ~kTaken, acPlaces.back() & ~kTaken, static_cast<float>(aDone) / 1000.f);
    for (size_t i = 0, cAt = acPlaces.empty() ? 0 : acPlaces.back() & ~kTaken; !acPlaces.empty() && i < acAhead.size(); cAt = acAhead[i] & ~kTaken, ++i)
        cWalk(cAt, acAhead[i] & ~kTaken, 0.f);
    // Every village the walked line goes through gets its dot, whether they did anything there or not
    constexpr float kPasses = 6000.f;
    const auto cAlong = [&](const std::array<float, 3>& acAt, float& aFar) {
        size_t best = 0;
        aFar = FLT_MAX;
        for (size_t i = 0; i < trail.Line.size(); ++i)
        {
            const float cFar = std::hypot(trail.Line[i][0] - acAt[0], trail.Line[i][1] - acAt[1]);
            if (cFar < aFar)
                aFar = cFar, best = i;
        }
        return best;
    };
    for (const BattleMuster& post : BattleMuster::All())
    {
        if (post.Is != BattleMuster::Kind::kVillage)
            continue;
        const std::array<float, 3> cAt{static_cast<float>(post.Middle.X), static_cast<float>(post.Middle.Y), static_cast<float>(post.Middle.Z)};
        float away = 0.f;
        cAlong(cAt, away);
        if (away < kPasses && std::none_of(trail.Places.begin(), trail.Places.end(), [&](const auto& acPlace) { return std::hypot(acPlace.first[0] - cAt[0], acPlace.first[1] - cAt[1]) < kPasses; }))
            trail.Places.emplace_back(cAt, false);
    }
    std::stable_sort(trail.Places.begin(), trail.Places.end(), [&](const auto& acOne, const auto& acOther) {
        float away = 0.f;
        return cAlong(acOne.first, away) < cAlong(acOther.first, away);
    });
    m_trails.push_back(std::move(trail));
}

bool TerritoryService::IsContested(size_t aCity) const noexcept
{
    return aCity < 32 && m_contested >> aCity & 1;
}

bool TerritoryService::CanShow() const noexcept
{
    return m_isOpen && !m_owners.empty() && m_world.GetServerSettings().TerritoryMapEnabled;
}

TerritoryService::Bond TerritoryService::GetBond(uint8_t aSide, uint8_t aOther) const noexcept
{
    if (aSide == aOther)
        return Bond::kAlly;
    const auto cAt = FindPair(aSide, aOther, m_relations.size());
    if (!cAt || m_relations[*cAt] > static_cast<uint8_t>(Bond::kAlly))
        return Bond::kNeutral;
    return static_cast<Bond>(m_relations[*cAt]);
}

std::optional<int> TerritoryService::GetFeeling(uint8_t aSide, uint8_t aOther) const noexcept
{
    const auto cAt = FindPair(aSide, aOther, m_feelings.size());
    return cAt ? std::optional<int>(m_feelings[*cAt]) : std::nullopt;
}

std::string TerritoryService::NameOf(uint8_t aSide) const noexcept
{
    return aSide < m_names.size() && !m_names[aSide].Name.empty() ? m_names[aSide].Name : GetTerritorySide(aSide).cpName;
}

// For "the ... march on Whiterun"
std::string TerritoryService::PeopleOf(uint8_t aSide) const noexcept
{
    return aSide < m_names.size() && !m_names[aSide].People.empty() ? m_names[aSide].People : NameOf(aSide);
}

// Whoever owns the most first, then the others as in the table
std::vector<uint8_t> TerritoryService::ListSides() const noexcept
{
    std::vector<uint8_t> sides;
    for (uint8_t side = 0; side < kTerritorySides.size(); ++side)
    {
        if (kTerritorySides[side].IsAlwaysListed || CountCities(m_owners, side) || HasVillage(m_owners, side))
            sides.push_back(side);
    }
    std::stable_sort(sides.begin(), sides.end(), [&](uint8_t aLeft, uint8_t aRight) { return CountCities(m_owners, aLeft) > CountCities(m_owners, aRight); });
    return sides;
}

std::vector<BoardExtra::Army> TerritoryService::ComingTo(size_t aPlace) const noexcept
{
    std::scoped_lock _(m_lock);
    const auto cNow = Clock::now();
    std::vector<BoardExtra::Army> coming;
    // A city's list says how many soldiers each side brings
    for (const Fight& fight : m_fights)
    {
        if (IsRoad(fight.City) || fight.City != aPlace)
            continue;
        for (const Troop& troop : fight.Troops)
        {
            if (troop.IsAttacking && troop.Arrives > cNow)
                coming.push_back({troop.Side, PeopleOf(troop.Side), troop.Soldiers, troop.Arrives});
        }
    }
    // For everywhere else only who and when is known
    const size_t cCounted = coming.size();
    for (const Threat& threat : m_threats)
    {
        const bool cIsListed = std::any_of(coming.begin(), coming.begin() + cCounted, [&](const BoardExtra::Army& acArmy) { return acArmy.Side == threat.Side; });
        if (threat.City == aPlace && threat.Arrives > cNow && !cIsListed)
            coming.push_back({threat.Side, PeopleOf(threat.Side), 0, threat.Arrives});
    }
    std::stable_sort(coming.begin(), coming.end(), [](const BoardExtra::Army& acA, const BoardExtra::Army& acB) { return acA.Arrives < acB.Arrives; });
    return coming;
}

uint8_t TerritoryService::HolderOf(size_t aPlace) const noexcept
{
    std::scoped_lock _(m_lock);
    for (const auto& [place, side] : m_seats)
    {
        if (place == aPlace)
            return side;
    }
    const size_t cAt = aPlace < kTerritoryCities.size() ? aPlace : aPlace >= BattleRoad::kVillages ? kTerritoryCities.size() + aPlace - BattleRoad::kVillages : m_owners.size();
    return cAt < m_owners.size() ? m_owners[cAt] : kNoSide;
}

std::string TerritoryService::CallSide(uint8_t aSide) const noexcept
{
    std::scoped_lock _(m_lock);
    return PeopleOf(aSide);
}

void TerritoryService::Choose(int aStep) noexcept
{
    // All of them, then one after the other, and around again
    const auto cSides = ListSides();
    const auto cAt = std::find(cSides.begin(), cSides.end(), static_cast<uint8_t>(m_chosen));
    const int cCount = static_cast<int>(cSides.size()) + 1;
    int at = m_chosen < 0 || cAt == cSides.end() ? 0 : static_cast<int>(cAt - cSides.begin()) + 1;
    at = (at + aStep + cCount) % cCount;
    m_chosen = at == 0 ? -1 : cSides[at - 1];
}

void TerritoryService::OnUpdate(const UpdateEvent&) noexcept
{
    m_pBirds->Update();
    {
        std::scoped_lock calls(m_lock);
        CallKeys(m_transport);
    }
    MarkPlaces();
    // The colors are for Skyrim only, not for Solstheim
    const OpenMap* const pMap = m_transport.IsOnline() && SharedCharacter::IsMenuOpen("MapMenu") ? FindMap() : nullptr;
    const bool cIsOpen = pMap && pMap->pWorld && pMap->pWorld == TESForm::GetById(0x3C);
    if (cIsOpen)
    {
        HookMap(pMap);
        HookInput();
    }
    const bool cIsCovered = cIsOpen && (pMap->IsLocalMapShown || SharedCharacter::IsMenuOpen("MessageBoxMenu") || SharedCharacter::IsMenuOpen("Journal Menu"));
    // The map zooms out until all of Skyrim shows. The camera's limit is read when the map opens, so it's raised before that
    if (TESForm* const pSkyrim = m_transport.IsOnline() ? TESForm::GetById(0x3C) : nullptr)
        RaiseCamera(pSkyrim);
    LookFar(cIsOpen);

    std::scoped_lock _(m_lock);
    if (m_probe && pMap)
        spdlog::info("Territories probe: a map of {:X}, local map {}, {} marks", pMap->pWorld ? pMap->pWorld->formID : 0, pMap->IsLocalMapShown, pMap->MarksCount);
    m_isCovered = cIsCovered;
    if (cIsOpen)
        m_marked = FindMarked(*pMap);
    // One that the colors have replaced isn't there
    const auto cIsLeftOut = [&](size_t aMark) { return cIsOpen && m_areMarksHidden && aMark < m_otherMarks.size() && m_otherMarks[aMark]; };
    m_isOnMark = cIsOpen && pMap->Chosen >= 0 && !cIsLeftOut(static_cast<size_t>(pMap->Chosen));
    s_marks.clear();
    for (uint32_t i = 0; cIsOpen && pMap->pMarks && i < std::min(pMap->MarksCount, 2048u); ++i)
    {
        if (cIsLeftOut(i))
            continue;
        if (const TESObjectREFR* const pMark = TESObjectREFR::GetByHandle(pMap->pMarks[i].Reference))
            s_marks.push_back(pMark->position);
    }
    if (const Cursor* const pCursor = cIsOpen ? FindCursor() : nullptr; pCursor && pCursor->Right + pCursor->Left > 1.f && pCursor->Bottom + pCursor->Top > 1.f)
    {
        const std::array<float, 2> cNow{pCursor->X / (pCursor->Right + pCursor->Left), pCursor->Y / (pCursor->Bottom + pCursor->Top)};
        if (m_cursor[0] >= 0.f && std::abs(cNow[0] - m_cursor[0]) + std::abs(cNow[1] - m_cursor[1]) > 0.003f)
            m_isPad = false;
        m_cursor = cNow;
    }
    if (cIsOpen && HasPadMoved(m_padPacket))
        m_isPad = true;
    const auto& cParty = m_world.GetPartyService();
    m_friends = cParty.IsInParty() && cParty.GetPartyMembers().size() > 1 ? cParty.GetPartyMembers().size() - 1 : 0;
    if (cIsOpen && !m_isOpen)
    {
        m_strength = m_glow = m_pointing = m_pinning = 0.f;
        m_pinned = -1;
        m_answer.clear();
        m_areMarksHidden = false; // the map is a new one
        m_nextMarks = {};
        m_otherMarks.clear();
        m_held.clear();
        m_isPressed = false;
        m_lit = {};
        m_aimed = TerritoryField::kNobody;
        m_lastPaint = {};
    }
    m_isOpen = cIsOpen;
    AskForSight();
    if (!CanShow() || m_isCovered)
    {
        m_wasDown.fill(true); // a key that is held while the map opens wasn't meant for it
        return;
    }
    const int s_keys[] = {ModKeys::Code(ModKeys::kMapColors), VK_UP, VK_DOWN};
    for (size_t i = 0; i < m_wasDown.size(); ++i)
    {
        const bool cIsDown = IsDown(s_keys[i]);
        if (cIsDown && !m_wasDown[i])
        {
            if (i == 0)
            {
                m_isOn = !m_isOn;
                m_pinned = -1;
            }
            else if (m_isOn)
                Choose(i == 1 ? -1 : 1);
        }
        m_wasDown[i] = cIsDown;
    }
}

void TerritoryService::FindPlaces() noexcept
{
    std::vector<const BattleMuster*> places = Villages();
    for (const auto& [place, side] : m_seats)
    {
        const BattleMuster* const pPlace = BattleMuster::At(place);
        if (pPlace && pPlace->Is != BattleMuster::Kind::kVillage && std::find(places.begin(), places.end(), pPlace) == places.end())
            places.push_back(pPlace);
    }
    if (places.size() > TerritoryField::kIds - TerritoryField::kFirstPlace)
    {
        static bool s_told;
        if (!std::exchange(s_told, true))
            spdlog::warn("Territories: {} places, the map has land for {}", places.size(), TerritoryField::kIds - TerritoryField::kFirstPlace);
        places.resize(TerritoryField::kIds - TerritoryField::kFirstPlace);
    }
    std::vector<float> weights = WeighPlaces(places);
    if (places == m_places && weights == m_weights)
        return;
    m_places = std::move(places);
    m_weights = std::move(weights);
    m_pPainter->SetPlaces(CityPoints(m_weights), LandOf(m_places, m_weights));
}

// How much land everybody gets: the nine cities, then acPlaces. A farm with two people has its fields, a town the valley around it (31/12/2026)
std::vector<float> TerritoryService::WeighPlaces(const std::vector<const BattleMuster*>& acPlaces) const noexcept
{
    const auto cWeigh = [&](size_t aAt, bool aIsCity) { return TerritoryField::WeightOf(aAt < m_cities.size() ? m_cities[aAt].PeopleMost : 0, aIsCity); };
    std::vector<float> weights;
    for (size_t i = 0; i < kTerritoryCities.size(); ++i)
        weights.push_back(cWeigh(i, true));
    for (const BattleMuster* const cpPlace : acPlaces)
        weights.push_back(cpPlace->Hold >= BattleRoad::kVillages ? cWeigh(kTerritoryCities.size() + cpPlace->Hold - BattleRoad::kVillages, false) : 1.f);
    return weights;
}

uint8_t TerritoryService::OwnerOfPlace(size_t aIndex) const noexcept
{
    const BattleMuster& cPlace = *m_places[aIndex];
    if (cPlace.Hold >= BattleRoad::kVillages)
    {
        const size_t cAt = kTerritoryCities.size() + cPlace.Hold - BattleRoad::kVillages;
        if (cAt < m_owners.size())
            return m_owners[cAt];
    }
    for (const auto& [place, side] : m_seats)
    {
        if (place == cPlace.Hold)
            return side;
    }
    return cPlace.City < m_owners.size() ? m_owners[cPlace.City] : kNoSide;
}

std::vector<uint8_t> TerritoryService::ListOwners() const noexcept
{
    std::vector<uint8_t> owners(TerritoryField::kIds, kNoSide);
    for (size_t i = 0; i < TerritoryField::kHolds && i < m_owners.size(); ++i)
        owners[i] = m_owners[i];
    owners[TerritoryField::kNobody] = kOutside;
    for (size_t i = 0; i < m_places.size(); ++i)
        owners[TerritoryField::kFirstPlace + i] = OwnerOfPlace(i);
    return owners;
}

void TerritoryService::Aim() noexcept
{
    float x = 0.f, y = 0.f;
    m_aimed = m_pPainter->GetPointed(x, y) && !IsOnPanel() ? m_pPainter->LandAt(x, y) : TerritoryField::kNobody;
}

bool TerritoryService::GetLand(Land& aLand) const noexcept
{
    std::scoped_lock _(m_lock);
    static TerritoryField s_field;
    static std::vector<TerritoryField::Place> s_for;
    static std::vector<TerritoryField::Spot> s_cities;
    const std::vector<const BattleMuster*>& cPlaces = m_places.empty() ? Villages() : m_places;
    const std::vector<float> cWeights = WeighPlaces(cPlaces);
    const std::vector<TerritoryField::Place> cLand = LandOf(cPlaces, cWeights);
    const std::vector<TerritoryField::Spot> cCities = CityPoints(cWeights);
    if (s_field.Ids.empty() || cLand != s_for || cCities != s_cities)
    {
        if (!s_field.Unpack(kMapRuns, kMapWide, kMapHigh))
            return false;
        s_field.Divide(cCities, cLand);
        s_for = cLand;
        s_cities = cCities;
    }
    aLand.Wide = s_field.Wide, aLand.High = s_field.High;
    aLand.Left = kMapLeft, aLand.Bottom = kMapBottom, aLand.Step = kMapPoint;
    aLand.Ids = s_field.Ids;
    aLand.Pieces.clear();
    for (size_t id = 0; id < TerritoryField::kIds; ++id)
    {
        if (id == TerritoryField::kNobody || s_field.Middles[id].X < 0.f)
            continue;
        const bool cIsHold = id < TerritoryField::kHolds;
        const size_t cIndex = cIsHold ? id : id - TerritoryField::kFirstPlace;
        Piece piece;
        piece.Id = static_cast<uint8_t>(id);
        piece.Place = static_cast<uint8_t>(cIsHold ? id : cPlaces[cIndex]->Hold);
        piece.Side = cIsHold ? (id < m_owners.size() ? m_owners[id] : kNoSide) : (cIndex < m_places.size() ? OwnerOfPlace(cIndex) : kNoSide);
        piece.X = kMapLeft + s_field.Middles[id].X * kMapPoint, piece.Y = kMapBottom + s_field.Middles[id].Y * kMapPoint;
        piece.Title = cIsHold ? kTerritoryCities[id].cpHold : NameOfPlace(*cPlaces[cIndex]);
        aLand.Pieces.push_back(std::move(piece));
    }
    return true;
}

void TerritoryService::PaintLand() noexcept
{
    std::scoped_lock _(m_lock);
    if (!CanShow())
        return;
    const auto& cRender = m_world.ctx().at<RenderSystemD3D11>();
    const auto cNow = Clock::now();
    const float cSeconds = m_lastPaint == Clock::time_point{} ? 0.f : std::min(0.1f, std::chrono::duration<float>(cNow - m_lastPaint).count());
    const bool cIsFirst = m_lastPaint == Clock::time_point{};
    m_lastPaint = cNow;
    const auto cToward = [](float& aValue, float aWanted, float aBy) { aValue += (aWanted - aValue) * std::min(1.f, aBy); };
    cToward(m_strength, m_isOn ? 1.f : 0.f, cSeconds * kFadeIn);
    const bool cHasRoadFight = std::any_of(m_fights.begin(), m_fights.end(), [](const Fight& acFight) { return IsRoad(acFight.City); });
    cToward(m_glow, m_threats.empty() && !m_contested && !cHasRoadFight ? 0.f : 1.f, cSeconds * kFadeIn);

    // Who has each piece of land. The colors follow at once, the borders when they have been measured
    FindPlaces();
    const std::vector<uint8_t> cOwners = ListOwners();
    const bool cIsReady = m_pPainter->Prepare(cRender.GetDevice(), cOwners);
    const std::vector<uint8_t>& cShown = m_pPainter->Shown();

    FindBreaches(cOwners);
    TerritoryPainter::Look look;
    for (size_t i = 0; i < look.Edge.size(); ++i)
    {
        const uint8_t cOwner = cOwners[i] == kOutside ? kNoSide : cOwners[i];
        const TerritorySide& cSide = GetTerritorySide(cOwner);
        Rgb fill = ToRgb(cSide.Fill), edge = ToRgb(cSide.Edge);
        float much = cOwner == kNoSide ? 0.55f : 1.f;
        bool isEnemy = false;
        if (m_chosen >= 0 && cOwner != m_chosen && cOwner != kNoSide)
        {
            const Bond cBond = GetBond(static_cast<uint8_t>(m_chosen), cOwner);
            fill = ToRgb(cBond == Bond::kAlly ? kAllyColor : cBond == Bond::kEnemy ? kEnemyColor : kNeutralColor);
            edge = ToRgb(cBond == Bond::kAlly ? 0xC4F0C8 : cBond == Bond::kEnemy ? 0xFFB9AE : 0xD0CCC2);
            much = cBond == Bond::kNeutral ? 0.7f : 0.95f;
            isEnemy = cBond == Bond::kEnemy;
        }
        else if (m_breaches.contains(static_cast<uint8_t>(i)))
        {
            // Enemies in the land: it flickers red until they are gone
            const float cBeat = 0.35f + 0.25f * std::sin(static_cast<float>(ImGui::GetTime()) * 3.5f);
            const Rgb cRed = ToRgb(kEnemyColor);
            fill = {fill.R + (cRed.R - fill.R) * cBeat, fill.G + (cRed.G - fill.G) * cBeat, fill.B + (cRed.B - fill.B) * cBeat};
            edge = ToRgb(0xFF8A78);
        }
        const float cBy = cIsFirst ? 1.f : cSeconds * kRecolor;
        cToward(m_fill[i].R, fill.R, cBy), cToward(m_fill[i].G, fill.G, cBy), cToward(m_fill[i].B, fill.B, cBy), cToward(m_fill[i].A, much, cBy);
        cToward(m_edge[i].R, edge.R, cBy), cToward(m_edge[i].G, edge.G, cBy), cToward(m_edge[i].B, edge.B, cBy);
        const uint8_t cMeasured = i < cShown.size() ? cShown[i] : cOwners[i];
        look.Fill[i] = {m_fill[i].R, m_fill[i].G, m_fill[i].B, m_fill[i].A};
        look.Edge[i] = {m_edge[i].R, m_edge[i].G, m_edge[i].B, static_cast<float>(cMeasured) + (isEnemy ? 0.5f : 0.f)};
    }
    Aim();
    for (size_t i = 0; i < m_lit.size(); ++i)
        cToward(m_lit[i], (i == m_aimed && i != TerritoryField::kNobody) || static_cast<int>(i) == m_pinned ? 1.f : 0.f, cSeconds * 9.f);
    // The one whose panel is open stays lit while the player points at nothing else
    const uint8_t cLit = m_aimed == TerritoryField::kNobody && m_pinned >= 0 ? static_cast<uint8_t>(m_pinned) : m_aimed;
    look.Pointed = static_cast<float>(cLit);
    look.Shows = m_lit[cLit];
    const std::array<float, 2> cAt = m_testAim[0] >= 0.f ? m_testAim : m_isPad ? std::array<float, 2>{0.5f, 0.5f} : m_cursor;
    if (cAt[0] >= 0.f && cAt[0] < 1.f && cAt[1] >= 0.f && cAt[1] < 1.f)
        look.AtX = cAt[0], look.AtY = cAt[1];
    ReadShift(look.OffX, look.OffY);
    look.OffX *= m_shiftBy, look.OffY *= m_shiftBy;
    size_t glows = 0;
    static_assert(kTerritoryCities.size() <= TerritoryPainter::kGlows);
    for (size_t i = 0; i < kTerritoryCities.size(); ++i)
    {
        if (IsContested(i) || std::any_of(m_threats.begin(), m_threats.end(), [&](const Threat& acThreat) { return acThreat.City == i; }))
            look.Glowing[glows++] = {kTerritoryCities[i].X, kTerritoryCities[i].Y, 19000.f, m_glow};
    }
    for (const Fight& fight : m_fights)
    {
        if (IsRoad(fight.City) && glows < TerritoryPainter::kGlows)
            look.Glowing[glows++] = {fight.X, fight.Y, 9000.f, m_glow};
    }
    for (const Threat& threat : m_threats)
    {
        if (const auto cSpot = FindSpot(threat.City); cSpot && glows < TerritoryPainter::kGlows)
            look.Glowing[glows++] = {cSpot->X, cSpot->Y, 8000.f, m_glow};
    }
    if (!cIsReady || (m_strength < 0.004f && glows == 0))
        return;
    look.Glows = static_cast<float>(glows);
    look.Strength = m_strength;
    look.Time = std::fmod(static_cast<float>(ImGui::GetTime()), 1000.f);

    const BSGraphics::Renderer* const pRenderer = BSGraphics::GetRenderer();
    ID3D11ShaderResourceView* const pDepth = pRenderer ? pRenderer->Data.pDepthStencilTargetsA[0].pSRViewDepth : nullptr;
    if (!pDepth && !std::exchange(m_isBlind, true))
        spdlog::error("Territories: the game has no picture of the depth, the land stays as it is");
    if (std::exchange(m_probe, false) && pDepth)
    {
        m_pPainter->Probe(cRender.GetDeviceContext(), pDepth, HUDMenuUtils::GetWorldToCam());
    }
    m_pPainter->Paint(cRender.GetDeviceContext(), pDepth, HUDMenuUtils::GetWorldToCam(), look);
}

void TerritoryService::OnDraw() noexcept
{
    std::scoped_lock _(m_lock);
    DrawCalls(*ImGui::GetBackgroundDrawList(), ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y, m_strength > 0.01f && !m_isCovered);
    if (!CanShow() || m_isCovered)
        return;
    const ImVec2 cSize = ImGui::GetIO().DisplaySize;
    ImDrawList* const pList = ImGui::GetBackgroundDrawList();
    s_written.clear();
    if (m_strength > 0.01f)
        DrawTrails(*pList, cSize.x, cSize.y);
    if (m_strength > 0.01f)
        DrawNames(*pList, cSize.x, cSize.y);
    DrawFallen(*pList, cSize.x, cSize.y);
    if (m_strength > 0.01f)
    {
        DrawHideouts(*pList, cSize.x, cSize.y);
        DrawPosts(*pList, cSize.x, cSize.y);
        DrawLeaderWays(*pList, cSize.x, cSize.y);
        DrawPlans(*pList, cSize.x, cSize.y);
    }
    DrawSight(*pList, cSize.x, cSize.y);
    DrawBreaches(*pList, cSize.x, cSize.y);
    DrawRoadFights(*pList, cSize.x, cSize.y);
    DrawThreats(*pList, cSize.x, cSize.y);
    if (m_strength > 0.01f)
        DrawLeaders(*pList, cSize.x, cSize.y);
    DrawCaptains(*pList, cSize.x, cSize.y);
    DrawCarriers(*pList, cSize.x, cSize.y);
    DrawGoals(*pList, cSize.x, cSize.y);
    DrawLegend(*pList, cSize.x, cSize.y);
    DrawWorth(*pList, cSize.x, cSize.y);
    Point(cSize.x, cSize.y);
    DrawFight(*pList, cSize.x, cSize.y);
    m_size = {cSize.x, cSize.y};
    DrawLand(*pList, cSize.x, cSize.y);
}

namespace
{
// Where a point of the world is on the map, in pixels
std::optional<ImVec2> OnMap(float aX, float aY, float aZ, float aWidth, float aHeight) noexcept
{
    NiPoint3 at{}, screen{};
    at.x = aX, at.y = aY, at.z = aZ;
    if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
        return std::nullopt;
    return ImVec2(aWidth * screen.x, aHeight * (1.f - screen.y));
}

std::string PlaceName(size_t aPlace) noexcept
{
    if (aPlace < kTerritoryCities.size())
        return kTerritoryCities[aPlace].cpName;
    const auto cSpot = FindSpot(aPlace);
    return cSpot ? std::string(cSpot->Name) : std::string();
}
} // namespace

// A crown for the leader of every side: golden where somebody of the player's side or its friends sees him, grey where he was last
void TerritoryService::DrawLeaders(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    constexpr uint32_t kWhite = 0xFFFFFF, kPale = 0xE4E1D8, kGold = 0xF2CE72, kGrey = 0xA9A59B;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const std::array<float, 2> cMouse{m_isPad ? aWidth / 2.f : m_cursor[0] * aWidth, m_isPad ? aHeight / 2.f : m_cursor[1] * aHeight};
    const LeaderAt* pPointed = nullptr;
    ImVec2 pointed{};
    float closest = 16.f * cU;
    std::vector<ImVec2> drawn;
    for (const LeaderAt& leader : m_leaders)
    {
        const auto cAt = OnMap(leader.X, leader.Y, HeightAt(leader.X, leader.Y), aWidth, aHeight);
        const bool cIsHere = leader.Is == NotifyBattle::Leader::kHere;
        const float cAlpha = cAt ? GetRoom(cAt->x / cU, aWidth / cU) * m_strength * (cIsHere ? 1.f : 0.75f) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        // Above the spot, the game's own mark of a city is there. Two in one city stand next to each other
        ImVec2 at(cAt->x, cAt->y - 27.f * cU);
        while (std::any_of(drawn.begin(), drawn.end(), [&](const ImVec2& acOther) { return std::hypot(acOther.x - at.x, acOther.y - at.y) < 21.f * cU; }))
            at.x += 23.f * cU;
        drawn.push_back(at);
        const TerritorySide& side = GetTerritorySide(leader.Side);
        const auto cCrown = [&](float aGrow, uint32_t aColor) {
            const uint32_t cInk = ToInk(aColor, cAlpha);
            const float cHalf = 9.f * cU + aGrow, cTop = at.y - 7.f * cU - aGrow, cBelow = at.y + 6.f * cU + aGrow, cBand = at.y + 1.f * cU - aGrow * 0.5f;
            aList.AddRectFilled(ImVec2(at.x - cHalf, cBand), ImVec2(at.x + cHalf, cBelow), cInk);
            for (const float cWay : {-1.f, 0.f, 1.f})
            {
                const float cTip = at.x + cWay * cHalf, cFrom = std::max(at.x - cHalf, cTip - 6.f * cU - aGrow), cTo = std::min(at.x + cHalf, cTip + 6.f * cU + aGrow);
                aList.AddTriangleFilled(ImVec2(cFrom, cBand + 0.5f), ImVec2(cTip, cTop), ImVec2(cTo, cBand + 0.5f), cInk);
            }
        };
        cCrown(2.5f * cU, 0x000000);
        cCrown(0.f, cIsHere ? kGold : kGrey);
        // The color of his side on the band
        aList.AddRectFilled(ImVec2(at.x - 9.f * cU, at.y + 1.5f * cU), ImVec2(at.x + 9.f * cU, at.y + 4.5f * cU), ToInk(side.Fill, cAlpha));
        if (leader.Is == NotifyBattle::Leader::kDead)
        {
            for (const float cWay : {-1.f, 1.f})
                aList.AddLine(ImVec2(at.x - cWay * 9.f * cU, at.y - 8.f * cU), ImVec2(at.x + cWay * 9.f * cU, at.y + 7.f * cU), ToInk(0xD8483C, cAlpha), 2.4f * cU);
        }
        const float cFar = std::hypot(at.x - cMouse[0], at.y - cMouse[1]);
        if (cFar < closest)
            closest = cFar, pPointed = &leader, pointed = at;
    }
    if (!pPointed)
        return;
    const std::string cWho = BattleLeader::All()[pPointed->Side].cpName, cLeads = "Leads the " + PeopleOf(pPointed->Side);
    std::string where;
    switch (pPointed->Is)
    {
    case NotifyBattle::Leader::kHere: where = "is here right now"; break;
    case NotifyBattle::Leader::kDead: where = "is dead"; break;
    case NotifyBattle::Leader::kSeen: where = pPointed->Minutes == 0 ? "was here a moment ago" : pPointed->Minutes < 60 ? fmt::format("was seen here {} min ago", pPointed->Minutes) : fmt::format("was seen here {} h ago", pPointed->Minutes / 60); break;
    default: where = "lives here, nobody has seen him yet"; break;
    }
    where = cLeads + ", " + where;
    const float cHalf = std::max(cPen.Wide(16.f, cWho), cPen.Wide(15.f, where)) / 2.f + 14.f * cU, cTop = pointed.y - 58.f * cU;
    cPen.Plate(pointed.x, cHalf, cTop, cTop + 40.f * cU, 0.85f);
    cPen.Write(16.f, pointed.x, cTop + 16.f * cU, cWho, ToInk(kWhite, 1.f), 0.5f);
    cPen.Write(15.f, pointed.x, cTop + 34.f * cU, where, ToInk(kPale, 1.f), 0.5f);
}

// A helmet's worth of a mark at every commander of the player's side, and under it the men he has left. Who points at one reads the rest
void TerritoryService::DrawCaptains(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    constexpr uint32_t kWhite = 0xFFFFFF, kPale = 0xE4E1D8, kGold = 0xF2CE72;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const std::array<float, 2> cMouse{m_isPad ? aWidth / 2.f : m_cursor[0] * aWidth, m_isPad ? aHeight / 2.f : m_cursor[1] * aHeight};
    const Captain* pPointed = nullptr;
    ImVec2 pointed{};
    float closest = 20.f * cU;
    for (const Captain& captain : m_captains)
    {
        const auto cAt = OnMap(captain.X, captain.Y, HeightAt(captain.X, captain.Y), aWidth, aHeight);
        const float cAlpha = cAt ? GetRoom(cAt->x / cU, aWidth / cU) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        const TerritorySide& side = GetTerritorySide(m_sworn);
        const float cR = 7.f * cU, cPoint = 9.f * cU;
        // A shield: flat above, pointed below
        const auto cShield = [&](float aGrow, uint32_t aColor, float aMuch) {
            const float cL = cAt->x - cR - aGrow, cE = cAt->x + cR + aGrow, cT = cAt->y - cR - aGrow, cM = cAt->y + 1.f * cU, cB = cAt->y + cPoint + aGrow;
            aList.AddRectFilled(ImVec2(cL, cT), ImVec2(cE, cM), ToInk(aColor, aMuch * cAlpha));
            aList.AddTriangleFilled(ImVec2(cL, cM), ImVec2(cE, cM), ImVec2(cAt->x, cB), ToInk(aColor, aMuch * cAlpha));
        };
        cShield(3.f * cU, 0x000000, 0.7f);
        cShield(1.5f * cU, captain.Name.empty() ? side.Edge : kGold, 1.f);
        cShield(0.f, side.Fill, 1.f);
        if (captain.Is == NotifyBattle::Captain::kFights) // two crossed blades
        {
            for (const float cWay : {-1.f, 1.f})
                aList.AddLine(ImVec2(cAt->x - cWay * 4.f * cU, cAt->y - 4.f * cU), ImVec2(cAt->x + cWay * 4.f * cU, cAt->y + 4.f * cU), ToInk(kWhite, cAlpha), 1.6f * cU);
        }
        const std::string cMen = Count(captain.Men);
        if (captain.Men || captain.Name.empty())
            cPen.Write(15.f, cAt->x, cAt->y + cPoint + 14.f * cU, cMen, ToInk(kWhite, cAlpha), 0.5f);
        const float cFar = std::hypot(cAt->x - cMouse[0], cAt->y - cMouse[1]);
        if (cFar < closest)
            closest = cFar, pPointed = &captain, pointed = *cAt;
    }
    if (!pPointed)
        return;
    const std::string cWhere = PlaceName(pPointed->To);
    const std::string cWho = pPointed->Name.empty() ? "Commander of the " + PeopleOf(m_sworn) : pPointed->Name + ", commander";
    std::string does = fmt::format("{} {}", Count(pPointed->Men), pPointed->Men == 1 ? "man" : "men");
    if (pPointed->Is == NotifyBattle::Captain::kLeads)
        does += " in the platoon";
    else if (!cWhere.empty())
        does += (pPointed->Is == NotifyBattle::Captain::kFights ? ", fighting at " : pPointed->Is == NotifyBattle::Captain::kPatrols ? ", on patrol at " : ", marching to ") + cWhere;
    const float cHalf = std::max(cPen.Wide(16.f, cWho), cPen.Wide(15.f, does)) / 2.f + 14.f * cU, cTop = pointed.y - 58.f * cU;
    cPen.Plate(pointed.x, cHalf, cTop, cTop + 40.f * cU, 0.85f);
    cPen.Write(16.f, pointed.x, cTop + 16.f * cU, cWho, ToInk(kWhite, 1.f), 0.5f);
    cPen.Write(15.f, pointed.x, cTop + 34.f * cU, does, ToInk(kPale, 1.f), 0.5f);
}

// A letter on the road, or a bird above it
void TerritoryService::DrawCarriers(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    constexpr uint32_t kWhite = 0xFFFFFF;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const auto cNow = Clock::now();
    const std::array<float, 2> cMouse{m_isPad ? aWidth / 2.f : m_cursor[0] * aWidth, m_isPad ? aHeight / 2.f : m_cursor[1] * aHeight};
    for (const Carrier& carrier : m_carriers)
    {
        if (m_sworn >= kTerritorySides.size() || (carrier.Side != m_sworn && GetBond(m_sworn, carrier.Side) != Bond::kAlly))
            continue; // birds of others are only heard of because they fly past
        const float cLeft = std::max(0.f, std::chrono::duration<float>(carrier.Arrives - cNow).count()), cPart = std::clamp(1.f - cLeft / carrier.All, 0.f, 1.f);
        const bool cIsBird = carrier.What == NotifyBattle::Carrier::kBird;
        std::array<float, 3> at{};
        if (cIsBird)
        {
            for (size_t i = 0; i < at.size(); ++i)
                at[i] = carrier.Start[i] + (carrier.End[i] - carrier.Start[i]) * cPart;
            at[2] = HeightAt(at[0], at[1]) + 1500.f;
        }
        else if (const BattleRoad* const pRoad = BattleRoad::Of(carrier.From, carrier.To, carrier.IsAround))
        {
            const auto cAt = pRoad->At(pRoad->GetLength() * cPart);
            at = {cAt.X, cAt.Y, cAt.Z};
        }
        else
            continue;
        const auto cAt = OnMap(at[0], at[1], at[2], aWidth, aHeight);
        const float cAlpha = cAt ? GetRoom(cAt->x / cU, aWidth / cU) : 0.f;
        if (cAlpha <= 0.01f)
            continue;
        const TerritorySide& side = GetTerritorySide(carrier.Side);
        if (cIsBird)
        {
            // Two wings that beat
            const float cBeat = std::sin(static_cast<float>(ImGui::GetTime()) * 7.f) * 3.f * cU, cSpan = 11.f * cU;
            for (const auto& [color, thick] : {std::pair(0x000000u, 5.5f), std::pair(side.Edge, 3.f)})
            {
                for (const float cWay : {-1.f, 1.f})
                {
                    aList.AddLine(*cAt, ImVec2(cAt->x + cWay * cSpan * 0.55f, cAt->y - 5.f * cU - cBeat), ToInk(color, cAlpha), thick * cU);
                    aList.AddLine(ImVec2(cAt->x + cWay * cSpan * 0.55f, cAt->y - 5.f * cU - cBeat), ImVec2(cAt->x + cWay * cSpan, cAt->y - cBeat * 0.3f), ToInk(color, cAlpha), thick * 0.8f * cU);
                }
            }
        }
        else
        {
            // An envelope with a seal in the color of the side
            const ImVec2 cCorner(cAt->x - 10.f * cU, cAt->y - 6.5f * cU), cEnd(cAt->x + 10.f * cU, cAt->y + 6.5f * cU);
            aList.AddRectFilled(ImVec2(cCorner.x - 2.f * cU, cCorner.y - 2.f * cU), ImVec2(cEnd.x + 2.f * cU, cEnd.y + 2.f * cU), ToInk(0x000000, 0.7f * cAlpha));
            aList.AddRectFilled(cCorner, cEnd, ToInk(0xE6D9B8, cAlpha));
            aList.AddLine(cCorner, ImVec2(cAt->x, cAt->y + 1.5f * cU), ToInk(0x6B5A3A, cAlpha), 1.3f * cU);
            aList.AddLine(ImVec2(cEnd.x, cCorner.y), ImVec2(cAt->x, cAt->y + 1.5f * cU), ToInk(0x6B5A3A, cAlpha), 1.3f * cU);
            aList.AddCircleFilled(ImVec2(cAt->x, cAt->y + 1.5f * cU), 3.2f * cU, ToInk(side.Fill, cAlpha));
        }
        cPen.Write(14.f, cAt->x, cAt->y + 22.f * cU, ToClock(static_cast<int>(std::ceil(cLeft))), ToInk(kWhite, cAlpha), 0.5f);
        if (std::hypot(cAt->x - cMouse[0], cAt->y - cMouse[1]) > 16.f * cU)
            continue;
        const std::string cTo = PlaceName(carrier.To);
        const std::string cText = cIsBird ? "A commander's bird, on its way to your leader" : carrier.What == NotifyBattle::Carrier::kLetter ? "Your courier to " + cTo : "Courier with orders" + (cTo.empty() ? std::string() : " for " + cTo);
        const float cTop = cAt->y - 40.f * cU;
        cPen.Plate(cAt->x, cPen.Wide(15.f, cText) / 2.f + 14.f * cU, cTop, cTop + 22.f * cU, 0.85f);
        cPen.Write(15.f, cAt->x, cTop + 16.f * cU, cText, ToInk(kWhite, 1.f), 0.5f);
    }
}

// Where every army has walked, in the color of its side, with the places it went through. An army that is no more leaves none
void TerritoryService::DrawTrails(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const float cU = aHeight / kStage;
    const auto cOn = [&](const std::array<float, 3>& acAt, float aAside) -> std::optional<ImVec2> {
        NiPoint3 at{}, screen{};
        at.x = acAt[0], at.y = acAt[1], at.z = acAt[2];
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < -0.2f || screen.x > 1.2f || screen.y < -0.2f || screen.y > 1.2f)
            return std::nullopt;
        return ImVec2(aWidth * screen.x + aAside, aHeight * (1.f - screen.y) + aAside);
    };
    const auto cAlphaAt = [&](float aX) { return m_strength * GetRoom(aX / cU, aWidth / cU); };
    const float cTurn = static_cast<float>(ImGui::GetTime() * 0.9);
    const float cBeat = cTurn - std::floor(cTurn);

    for (const Trail& trail : m_trails)
    {
        const TerritorySide& cSide = GetTerritorySide(trail.Side);
        // Side by side where two walk the same road
        const float cAside = (static_cast<int>(trail.Side % 3) - 1) * 2.5f * cU;
        std::vector<std::optional<ImVec2>> line;
        line.reserve(trail.Line.size());
        for (const auto& point : trail.Line)
            line.push_back(cOn(point, cAside));
        for (const bool cIsBack : {true, false})
        {
            for (size_t i = 1; i < line.size(); ++i)
            {
                if (!line[i - 1] || !line[i])
                    continue;
                const float cAlpha = cAlphaAt(line[i]->x);
                aList.AddLine(*line[i - 1], *line[i], ToInk(cIsBack ? 0x000000 : cSide.Fill, (cIsBack ? 0.7f : 0.95f) * cAlpha), (cIsBack ? 6.f : 3.2f) * cU);
            }
        }

        // Where it still wants to go, in dashes, with a ring around its goal
        std::optional<ImVec2> before;
        for (size_t i = 0; i < trail.Ahead.size(); ++i)
        {
            const auto cAt = cOn(trail.Ahead[i], cAside);
            if (before && cAt && (trail.Ahead.size() - i) % 2) // counted from the goal, which doesn't move
            {
                const float cAlpha = cAlphaAt(cAt->x);
                aList.AddLine(*before, *cAt, ToInk(0x000000, 0.6f * cAlpha), 5.f * cU);
                aList.AddLine(*before, *cAt, ToInk(cSide.Edge, 0.95f * cAlpha), 2.4f * cU);
            }
            before = cAt;
        }
        if (!trail.Ahead.empty())
        {
            if (const auto cGoal = cOn(trail.Ahead.back(), 0.f))
            {
                const float cAlpha = cAlphaAt(cGoal->x);
                aList.AddCircle(*cGoal, 9.f * cU, ToInk(0x000000, 0.8f * cAlpha), 0, 4.5f * cU);
                aList.AddCircle(*cGoal, 9.f * cU, ToInk(cSide.Fill, cAlpha), 0, 2.4f * cU);
            }
        }

        // Where it is now, pointing the way it walks
        if (line.size() > 1 && line.back())
        {
            const ImVec2 cHead = *line.back();
            for (size_t i = line.size() - 1; i-- > 0;)
            {
                if (!line[i])
                    break;
                const float cX = cHead.x - line[i]->x, cY = cHead.y - line[i]->y, cFar = std::hypot(cX, cY);
                if (cFar < 6.f * cU)
                    continue;
                const float cWayX = cX / cFar * cU, cWayY = cY / cFar * cU;
                const ImVec2 cTip(cHead.x + cWayX * 10.f, cHead.y + cWayY * 10.f);
                const ImVec2 cOne(cHead.x - cWayX * 3.f - cWayY * 7.f, cHead.y - cWayY * 3.f + cWayX * 7.f);
                const ImVec2 cOther(cHead.x - cWayX * 3.f + cWayY * 7.f, cHead.y - cWayY * 3.f - cWayX * 7.f);
                const float cAlpha = cAlphaAt(cHead.x);
                aList.AddTriangle(cTip, cOne, cOther, ToInk(0x000000, 0.8f * cAlpha), 3.5f * cU);
                aList.AddTriangleFilled(cTip, cOne, cOther, ToInk(cSide.Fill, cAlpha));
                aList.AddTriangle(cTip, cOne, cOther, ToInk(cSide.Edge, cAlpha), 1.2f * cU);
                break;
            }
        }

        // What it walked through is a dot, what it took a diamond. The last one it reached pings
        for (size_t i = 0; i < trail.Places.size(); ++i)
        {
            const auto cAt = cOn(trail.Places[i].first, 0.f);
            if (!cAt)
                continue;
            const float cAlpha = cAlphaAt(cAt->x), cR = (trail.Places[i].second ? 7.f : 4.f) * cU;
            if (trail.Places[i].second)
            {
                const ImVec2 cUpper(cAt->x, cAt->y - cR), cRight(cAt->x + cR, cAt->y), cLower(cAt->x, cAt->y + cR), cLeft(cAt->x - cR, cAt->y);
                aList.AddQuad(cUpper, cRight, cLower, cLeft, ToInk(0x000000, 0.8f * cAlpha), 4.f * cU);
                aList.AddQuadFilled(cUpper, cRight, cLower, cLeft, ToInk(cSide.Fill, cAlpha));
                aList.AddQuad(cUpper, cRight, cLower, cLeft, ToInk(cSide.Edge, cAlpha), 1.5f * cU);
            }
            else
            {
                aList.AddCircleFilled(*cAt, cR + 1.5f * cU, ToInk(0x000000, 0.8f * cAlpha));
                aList.AddCircleFilled(*cAt, cR, ToInk(cSide.Edge, cAlpha));
            }
            if (i && i + 1 == trail.Places.size())
                aList.AddCircle(*cAt, (7.f + 14.f * cBeat) * cU, ToInk(cSide.Edge, (1.f - cBeat) * cAlpha), 0, 2.f * cU);
        }
    }
}

void TerritoryService::DrawNames(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    // The marks on the screen
    std::vector<Box> marks;
    for (const NiPoint3& mark : s_marks)
    {
        NiPoint3 at = mark, screen{};
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const float cX = aWidth * screen.x, cY = aHeight * (1.f - screen.y);
        marks.push_back({cX - 15.f * cPen.Unit, cY - 19.f * cPen.Unit, cX + 15.f * cPen.Unit, cY + 19.f * cPen.Unit});
    }
    const auto& cMiddles = m_pPainter->Middles();
    const std::vector<uint8_t> cOwners = ListOwners();
    // Where names are written already. The holds are measured first, then come the places, then the holds themselves, so that their flags lie on top
    std::vector<Box> names;
    for (size_t turn = 0; turn < m_places.size() + 2 * kTerritoryCities.size(); ++turn)
    {
        const bool cMeasures = turn < kTerritoryCities.size();
        const size_t n = cMeasures ? m_places.size() + turn : turn - kTerritoryCities.size();
        const bool cIsHold = n >= m_places.size();
        const size_t id = cIsHold ? n - m_places.size() : TerritoryField::kFirstPlace + n;
        if (id >= TerritoryField::kIds || cMiddles[id].X < 0.f)
            continue;
        const float cEast = kMapLeft + cMiddles[id].X * kMapPoint, cNorth = kMapBottom + cMiddles[id].Y * kMapPoint;
        NiPoint3 at{}, screen{}, side{};
        at.x = cEast, at.y = cNorth, at.z = HeightAt(cEast, cNorth);
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < -0.1f || screen.x > 1.1f || screen.y < -0.1f || screen.y > 1.1f)
            continue;
        // As large as the land it stands on
        at.x += cIsHold ? kHoldMiddles[id].Reach : 10000.f;
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, side))
            continue;
        const float cReach = std::hypot((side.x - screen.x) * aWidth, (side.y - screen.y) * aHeight) / cPen.Unit;
        const bool cIsGrown = !cIsHold && SizeOfPlace(m_places[n]->Hold) == PlaceSize::kCity; // a city that was built, seen from farther away
        const float cSize = cIsHold ? std::clamp(cReach * 0.24f, 14.f, 24.f) : cIsGrown ? std::clamp(cReach * 0.55f, 13.f, 20.f) : std::clamp(cReach * 0.45f, 11.f, 16.f);
        const float cSeen = cIsHold ? std::clamp((cReach - 22.f) / 20.f, 0.f, 1.f) * std::clamp((520.f - cReach) / 160.f, 0.f, 1.f) : std::clamp((cReach - (cIsGrown ? 5.f : 9.f)) / 8.f, 0.f, 1.f);
        // Faint, so that the map stays readable, and in full for the land under the pointer, however far out the map is
        const float cLit = m_lit[id];
        const float cAlpha = m_strength * std::max(cSeen, cLit) * (kFaint + (1.f - kFaint) * cLit) * GetRoom(aWidth * screen.x / cPen.Unit, aWidth / cPen.Unit);
        // The flag stays faint. What is written under it doesn't, nobody can read a number that hardly shows
        const float cClear = std::min(1.f, cAlpha / (kFaint + (1.f - kFaint) * cLit) * std::max(0.85f, cLit));
        if (cAlpha <= 0.01f)
            continue;

        const uint8_t cOwner = id < cOwners.size() ? cOwners[id] : kNoSide;
        uint32_t ink = GetTerritorySide(cOwner).Edge;
        std::string below = Upper(cIsHold ? std::string(kTerritoryCities[id].cpHold) : NameOfPlace(*m_places[n]));
        if (m_chosen >= 0 && cOwner != m_chosen && cOwner != kNoSide)
        {
            const Bond cBond = GetBond(static_cast<uint8_t>(m_chosen), cOwner);
            ink = cBond == Bond::kAlly ? 0xB9F2BF : cBond == Bond::kEnemy ? 0xFFB3A8 : 0xDAD6CC;
            if (cIsHold)
                below = cBond == Bond::kAlly ? "ALLY" : cBond == Bond::kEnemy ? "ENEMY" : "NEUTRAL";
        }
        const float cUp = cSize * cPen.Unit, cSmall = std::max(11.f, cSize * 0.66f);
        const std::string cWho = Upper(NameOf(cOwner));
        const float cName = cPen.Wide(cSize, cWho) / 2.f, cLine = cPen.Wide(cSmall, below) / 2.f;
        // The flag itself right in the middle of its land, both lines under it (31/12/2026)
        constexpr float kFlagWide = 0.6f, kFlagHigh = 0.85f, kToLine = 1.53f; // half of it, and from its middle down to the first line
        float cX = aWidth * screen.x, cY = aHeight * (1.f - screen.y);
        // When a mark of the game stands there it steps aside, no farther than it has to
        for (const Box& mark : marks)
        {
            const float cAcross = cX - (mark.Left + mark.Right) / 2.f, cDown = cY - (mark.Top + mark.Bottom) / 2.f;
            const float cPushX = 11.f * cPen.Unit + kFlagWide * cUp - std::abs(cAcross), cPushY = 13.f * cPen.Unit + kFlagHigh * cUp - std::abs(cDown);
            if (cPushX <= 0.f || cPushY <= 0.f)
                continue;
            if (cPushX <= cPushY)
                cX += cAcross < 0.f ? -cPushX : cPushX;
            else
                cY += cDown < 0.f ? -cPushY : cPushY;
            break;
        }
        cY += kToLine * cUp;
        // How many are there and how many belong there: 44/46 when two are dead or carried off, 65/51 when slaves work there too (31/12/2026)
        const size_t cCounts = cIsHold ? id : m_places[n]->Hold >= BattleRoad::kVillages ? kTerritoryCities.size() + m_places[n]->Hold - BattleRoad::kVillages : m_cities.size();
        const Worth cWorth = cCounts < m_cities.size() ? m_cities[cCounts] : Worth{};
        const std::string cFolk = cWorth.PeopleMost || cWorth.People ? fmt::format("{}/{}", cWorth.People, cWorth.PeopleMost) : std::string();
        const float cFolkWide = cFolk.empty() ? 0.f : cPen.Wide(cSmall, cFolk) + 0.95f * cSmall * cPen.Unit;
        // A hold and the place under the pointer say whose they are, every other place only what it is called: its color and flag say the rest
        const bool cSaysWho = cIsHold || cLit > 0.5f;
        const float cHalfText = std::max({cSaysWho ? cName : 0.f, cLine, cFolkWide / 2.f});
        const float cFolkDown = (cSaysWho ? cSize * 1.15f : cSize * 0.35f) + cSmall * 1.05f, cTextDown = cFolkDown + (cFolk.empty() ? 0.f : cSmall);
        const Box text{cX - cHalfText, cY + cSize * 0.35f * cPen.Unit, cX + cHalfText, cY + cTextDown * cPen.Unit};
        if (cMeasures)
        {
            names.push_back(text);
            continue;
        }
        cPen.Banner(cX, cY - cSize * 2.35f * cPen.Unit, cSize * 1.15f, cOwner, cAlpha);
        bool isClear = true;
        if (!cIsHold && cLit <= 0.5f)
            for (const Box& other : names)
                isClear = isClear && (text.Right < other.Left || text.Left > other.Right || text.Bottom < other.Top || text.Top > other.Bottom);
        if (isClear)
        {
            if (cSaysWho)
                cPen.Write(cSize, cX, cY + cSize * 0.35f * cPen.Unit, cWho, ToInk(ink, cAlpha), 0.5f);
            cPen.Write(cSmall, cX, cY + cSize * (cSaysWho ? 1.15f : 0.35f) * cPen.Unit, below, ToInk(cSaysWho || m_chosen < 0 ? 0xFFFFFF : ink, 0.9f * cClear), 0.5f);
            if (!cFolk.empty())
            {
                // Head and shoulders, then the numbers
                const uint32_t cFolkInk = ToInk(cWorth.People < cWorth.PeopleMost ? 0xFFB9A8 : cWorth.People > cWorth.PeopleMost ? 0xB4ECB9 : 0xE9E4D6, cClear);
                const float cS = cSmall * cPen.Unit, cFrom = cX - cFolkWide / 2.f, cFoot = cY + cFolkDown * cPen.Unit;
                aList.AddCircleFilled(ImVec2(cFrom + 0.33f * cS, cFoot - 0.56f * cS), 0.17f * cS, cFolkInk, 12);
                aList.PathArcTo(ImVec2(cFrom + 0.33f * cS, cFoot), 0.32f * cS, 3.14159f, 6.28318f, 12);
                aList.PathFillConvex(cFolkInk);
                cPen.Write(cSmall, cFrom + 0.95f * cS, cFoot, cFolk, cFolkInk);
            }
            if (!cIsHold)
                names.push_back(text);
        }
        if (!cIsHold && cAlpha > 0.2f)
        {
            const float cHalf = std::max(0.65f * cUp, isClear ? cHalfText : 0.f);
            s_written.push_back({cX - cHalf, cY - 2.45f * cUp, cX + cHalf, isClear ? text.Bottom : cY + 0.3f * cUp});
        }
    }
}

// Nothing is written on the land under the legend and the numbers of a side. aX and aWide on the stage, 1 is all of it
float TerritoryService::GetRoom(float aX, float aWide) const noexcept
{
    float room = std::clamp((aX - 340.f) / 50.f, 0.f, 1.f);
    if (m_chosen >= 0 && static_cast<size_t>(m_chosen) < m_sides.size() && m_pinning < 0.5f)
        room = std::min(room, std::clamp((aWide - aX - 372.f) / 50.f, 0.f, 1.f));
    return 1.f - m_strength * (1.f - room);
}

void TerritoryService::DrawThreats(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const auto cNow = Clock::now();
    const float cBeat = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 2.6f);
    std::vector<Box> plates = s_written; // the banners of the villages, then the warnings written so far
    for (size_t i = 0; i < kTerritoryCities.size(); ++i)
    {
        const auto& city = kTerritoryCities[i];
        NiPoint3 at{}, screen{};
        at.x = city.X, at.y = city.Y, at.z = city.Z;
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const float cX = aWidth * screen.x, cAlpha = GetRoom(cX / cU, aWidth / cU);
        if (cAlpha <= 0.01f)
            continue;

        // The small line and the large one, on top of the city's own mark. The next army stands above that
        std::vector<std::pair<std::string, std::string>> notes;
        bool isAtTheGates = false;
        for (const Threat& threat : m_threats)
        {
            if (threat.City != i)
                continue;
            const auto cLeft = std::chrono::ceil<std::chrono::seconds>(threat.Arrives - cNow).count();
            isAtTheGates |= cLeft <= 0;
            notes.emplace_back(Upper(fmt::format("{} {} {}", PeopleOf(threat.Side), cLeft > 0 ? "march on" : "at", city.cpName)), cLeft > 0 ? fmt::format("{}:{:02}", cLeft / 60, cLeft % 60) : IsContested(i) ? "UNDER ATTACK" : "AT THE GATES");
        }
        if (IsContested(i) && !isAtTheGates)
            notes.emplace_back(Upper(city.cpName), "UNDER ATTACK");

        float y = aHeight * (1.f - screen.y) - 30.f * cU;
        for (const auto& [who, when] : notes)
        {
            const float cLarge = when.size() > 6 ? 27.f : 36.f, cHigh = cLarge * 0.80f * cU;
            const float cHalf = (std::max(cPen.Wide(15.f, who), cPen.Wide(cLarge, when)) / 2.f + 26.f * cU);
            cPen.Plate(cX, cHalf, y - cHigh - 16.f * cU, y + 2.f * cU, 0.74f * cAlpha);
            plates.push_back({cX - cHalf, y - cHigh - 16.f * cU, cX + cHalf, y + 2.f * cU});
            cPen.Write(cLarge, cX, y, when, IM_COL32(255, 176 + static_cast<int>(70.f * cBeat), 160 + static_cast<int>(75.f * cBeat), static_cast<int>(255.f * cAlpha)), 0.5f);
            cPen.Write(15.f, cX, y - cHigh - 4.f * cU, who, ToInk(0xFFB4A6, cAlpha), 0.5f);
            y -= cHigh + 34.f * cU;
        }
    }

    // Villages and camps: smaller, and set where they cover no mark and no other warning
    std::vector<Box> marks;
    for (const NiPoint3& mark : s_marks)
    {
        NiPoint3 at = mark, screen{};
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const float cX = aWidth * screen.x, cY = aHeight * (1.f - screen.y);
        marks.push_back({cX - 15.f * cU, cY - 19.f * cU, cX + 15.f * cU, cY + 19.f * cU});
    }
    for (const Threat& threat : m_threats)
    {
        const auto cSpot = FindSpot(threat.City);
        if (!cSpot)
            continue;
        NiPoint3 at{}, screen{};
        at.x = cSpot->X, at.y = cSpot->Y, at.z = cSpot->Z;
        if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
            continue;
        const float cX = aWidth * screen.x, cY = aHeight * (1.f - screen.y), cAlpha = GetRoom(cX / cU, aWidth / cU);
        if (cAlpha <= 0.01f)
            continue;
        const auto cLeft = std::chrono::ceil<std::chrono::seconds>(threat.Arrives - cNow).count();
        const std::string cWho = Upper(fmt::format("{} {} {}", PeopleOf(threat.Side), cLeft > 0 ? "march on" : "at", cSpot->Name));
        const std::string cWhen = cLeft > 0 ? fmt::format("{}:{:02}", cLeft / 60, cLeft % 60) : "UNDER ATTACK";
        const float cHalf = std::max(cPen.Wide(12.f, cWho), cPen.Wide(cWhen.size() > 6 ? 17.f : 22.f, cWhen)) / 2.f + 10.f * cU;
        const float cHigh = 40.f * cU;
        // Above the place, below it, to one side of it, and further out
        const float cWays[][2] = {{0.f, -24.f * cU - cHigh}, {0.f, 24.f * cU}, {cHalf + 20.f * cU, -cHigh / 2.f}, {-cHalf - 20.f * cU, -cHigh / 2.f}, {0.f, -70.f * cU - cHigh}, {0.f, 70.f * cU}, {cHalf + 20.f * cU, -cHigh - 30.f * cU}, {-cHalf - 20.f * cU, 30.f * cU}, {0.f, -116.f * cU - cHigh}};
        Box best{};
        float least = FLT_MAX;
        for (const auto& way : cWays)
        {
            const Box cTry{cX + way[0] - cHalf, cY + way[1], cX + way[0] + cHalf, cY + way[1] + cHigh};
            float covered = 0.f;
            for (const Box& other : plates)
                covered += Covered(cTry, other) * 10.f;
            for (const Box& mark : marks)
                covered += Covered(cTry, mark);
            if (covered < least)
                best = cTry, least = covered;
            if (covered <= 0.f)
                break;
        }
        plates.push_back(best);
        const float cMiddle = (best.Left + best.Right) / 2.f;
        cPen.Plate(cMiddle, cHalf, best.Top, best.Bottom, 0.74f * cAlpha);
        cPen.Write(12.f, cMiddle, best.Top + 14.f * cU, cWho, ToInk(0xFFB4A6, cAlpha), 0.5f);
        cPen.Write(cWhen.size() > 6 ? 17.f : 22.f, cMiddle, best.Bottom - 5.f * cU, cWhen, IM_COL32(255, 176 + static_cast<int>(70.f * cBeat), 160 + static_cast<int>(75.f * cBeat), static_cast<int>(255.f * cAlpha)), 0.5f);
    }
}

// Under the friends' names and health, which the F2 screen's own page writes into this corner: a line of letters, a bar and the room around it for each
float TerritoryService::GetLegendTop(float aWidth, float aHeight) const noexcept
{
    const float cNames = m_friends ? 0.01f * aWidth + static_cast<float>(m_friends) * (34.f + 0.0163f * aWidth) : 0.f;
    return std::clamp(cNames / (aHeight / kStage) + 6.f, 74.f, 164.f);
}

void TerritoryService::DrawLegend(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cLeft = 40.f * cU, cAlpha = m_strength;
    // Always there, so that everybody finds it
    const float cFoot = 612.f * cU;
    const float cWide = cPen.Key(cLeft, cFoot, ModKeys::NameOf(ModKeys::Code(ModKeys::kMapColors)).c_str(), 1.f);
    cPen.Write(16.f, cLeft + cWide + 7.f * cU, cFoot, m_isOn ? "Hide territories" : "Territories", IM_COL32(255, 255, 255, 235));
    if (cAlpha < 0.01f)
        return;

    const auto cSides = ListSides();
    constexpr float kWide = 268.f;
    const float cTop = GetLegendTop(aWidth, aHeight), cRow = std::min(32.f, (472.f - cTop) / static_cast<float>(std::max<size_t>(1, cSides.size())));
    const float cBottom = cTop + 56.f + cRow * static_cast<float>(cSides.size()) + 55.f;
    const float cRight = cLeft + kWide * cU;
    cPen.Dim(0.f, cRight, cRight + 110.f * cU, cTop * cU, cBottom * cU, cAlpha);
    cPen.Write(27.f, cLeft, (cTop + 20.f) * cU, "TERRITORIES", ToInk(0xFFFFFF, cAlpha));
    cPen.Write(14.f, cRight, (cTop + 20.f) * cU, m_chosen < 0 ? "CITIES" : "RELATION", ToInk(0xC9C5BB, cAlpha), 1.f);
    cPen.Rule(cLeft, cRight, (cTop + 31.f) * cU, cAlpha);

    float y = cTop + 40.f;
    for (const uint8_t cSide : cSides)
    {
        const size_t cCities = CountCities(m_owners, cSide);
        const bool cIsChosen = m_chosen == cSide, cHolds = cCities || HasVillage(m_owners, cSide);
        if (cIsChosen)
        {
            const ImU32 cHere = ToInk(0xFFFFFF, 0.20f * cAlpha), cGone = ToInk(0xFFFFFF, 0.f);
            aList.AddRectFilledMultiColor(ImVec2(cLeft - 10.f * cU, y * cU), ImVec2(cRight + 10.f * cU, (y + cRow - 2.f) * cU), cHere, cGone, cGone, cHere);
        }
        const float cStrong = cAlpha * (cHolds || cIsChosen ? 1.f : 0.62f);
        cPen.Banner(cLeft + 11.f * cU, (y + 2.f) * cU, std::min(17.f, cRow * 0.55f), cSide, cAlpha * (cHolds || cIsChosen ? 1.f : 0.8f));
        const float cText = (y + cRow * 0.5f + 4.f) * cU;
        float end = cRight - 30.f * cU; // where the name has to stop
        if (m_chosen < 0 || cIsChosen)
            cPen.Write(20.f, cRight, cText, cCities ? std::to_string(cCities) : "-", ToInk(0xFFFFFF, cStrong), 1.f);
        else
        {
            const Bond cBond = GetBond(static_cast<uint8_t>(m_chosen), cSide);
            const auto cFeeling = GetFeeling(static_cast<uint8_t>(m_chosen), cSide);
            const std::string cWord = cBond == Bond::kAlly ? "Ally" : cBond == Bond::kEnemy ? "Enemy" : "Neutral";
            const ImU32 cInk = ToInk(cBond == Bond::kAlly ? 0x7FE08C : cBond == Bond::kEnemy ? 0xFF6A5C : 0xB9B5AA, cAlpha);
            const float cFrom = cFeeling ? cRight - 36.f * cU : cRight; // the number has its own column
            if (cFeeling)
                cPen.Write(16.f, cRight, cText, Signed(*cFeeling), cInk, 1.f);
            cPen.Write(16.f, cFrom, cText, cWord, cInk, 1.f);
            end = cFrom - cPen.Wide(16.f, cWord) - 10.f * cU;
        }
        const std::string cName = NameOf(cSide);
        const float cBegin = cLeft + 31.f * cU;
        cPen.Write(cPen.Fit(20.f, cName, end - cBegin), cBegin, cText, cName, ToInk(0xFFFFFF, cStrong));
        y += cRow;
    }
    // The two arrow keys
    y += 20.f;
    float x = cLeft;
    for (const float cUp : {1.f, -1.f})
    {
        const float cKey = 15.f * cU, cMiddle = x + cKey / 2.f, cY = y * cU - cKey / 2.f + 3.f * cU, cA = 3.6f * cU;
        aList.AddRectFilled(ImVec2(x, cY - cKey / 2.f), ImVec2(x + cKey, cY + cKey / 2.f), ToInk(0xE8E4DA, 0.92f * cAlpha), 2.5f * cU);
        aList.AddTriangleFilled(ImVec2(cMiddle, cY - cUp * cA), ImVec2(cMiddle + cA, cY + cUp * cA * 0.8f), ImVec2(cMiddle - cA, cY + cUp * cA * 0.8f), ToInk(0x14120F, cAlpha));
        x += cKey + 4.f * cU;
    }
    cPen.Write(16.f, x + 4.f * cU, y * cU, m_chosen < 0 ? "Allies and enemies of one side" : "Next side", ToInk(0xFFFFFF, 0.92f * cAlpha));
    cPen.Write(16.f, cLeft, (y + 21.f) * cU, m_isPad ? "Right on the D-pad: this land's numbers" : "Click a land for its numbers", ToInk(0xFFFFFF, 0.92f * cAlpha));
}

// What the chosen side is worth: how many people, what they earn, and how many soldiers that makes
void TerritoryService::DrawWorth(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    s_detailsFrom = FLT_MAX;
    if (m_strength < 0.01f || m_pinning > 0.99f || m_chosen < 0 || static_cast<size_t>(m_chosen) >= m_sides.size())
        return; // the panel of a piece of land takes its place
    const Pen cPen(aList, aHeight);
    const uint8_t cSide = static_cast<uint8_t>(m_chosen);
    const Worth& cWorth = m_sides[cSide];
    const float cU = cPen.Unit, cAlpha = m_strength * (1.f - m_pinning), cRight = aWidth - 40.f * cU, cLeft = cRight - 300.f * cU;
    constexpr float kTop = 74.f;
    constexpr uint32_t kWhite = 0xFFFFFF, kPale = 0xE4E1D8, kGrey = 0xC9C5BB, kGold = 0xF2CE72;

    // Its cities, and beside them its towns and settlements (31/12/2026)
    struct Group
    {
        const char* cpName;
        PlaceSize Size;
        float High, Text; // of a row
        std::vector<size_t> Places;
    };
    std::array<Group, 3> groups{{{"CITIES", PlaceSize::kCity, 23.f, 17.f, {}}, {"TOWNS", PlaceSize::kTown, 20.f, 16.f, {}}, {"SETTLEMENTS", PlaceSize::kSettlement, 18.f, 15.f, {}}}};
    uint32_t camps = 0;
    for (size_t i = 0; i < m_owners.size() && i < m_cities.size(); ++i)
    {
        if (m_owners[i] != cSide)
            continue;
        const size_t cPlace = PlaceAt(i);
        const BattleMuster* const cpPost = i < kTerritoryCities.size() ? nullptr : BattleMuster::At(cPlace);
        if (i >= kTerritoryCities.size() && (!cpPost || cpPost->Is == BattleMuster::Kind::kCamp || cpPost->Is == BattleMuster::Kind::kHome))
        {
            camps += cpPost != nullptr;
            continue;
        }
        for (Group& group : groups)
        {
            if (group.Size == SizeOfPlace(cPlace))
                group.Places.push_back(i);
        }
    }
    for (Group& group : groups)
        std::stable_sort(group.Places.begin(), group.Places.end(), [&](size_t aLeft, size_t aRight) { return m_cities[aLeft].People > m_cities[aRight].People; });

    // Whatever the server doesn't count yet isn't shown at all, for no side
    const auto cAny = [&](uint32_t Worth::*apField) {
        const auto cHas = [&](const Worth& acWorth) { return acWorth.*apField != 0; };
        return std::any_of(m_sides.begin(), m_sides.end(), cHas) || std::any_of(m_cities.begin(), m_cities.end(), cHas);
    };
    const bool cHasGold = cAny(&Worth::Gold), cHasCaptives = cAny(&Worth::Captives), cHasTreasury = std::any_of(m_treasuries.begin(), m_treasuries.end(), [](uint32_t aGold) { return aGold != 0; });

    struct Column
    {
        const char* cpName;
        const char* cpLong;
        uint32_t Worth::*pField;
        uint32_t Color;
    };
    std::vector<Column> chain{{"PEOPLE", "PEOPLE", &Worth::People, kWhite}}, columns = chain;
    // Gold and soldiers of the others the server keeps to itself (31/12/2026)
    const bool cIsSecret = !cWorth.Gold && !cWorth.Soldiers && !cWorth.NewSoldiers && !(m_sworn < kTerritorySides.size() && (cSide == m_sworn || GetBond(m_sworn, cSide) == Bond::kAlly));
    if (cHasCaptives && !cIsSecret)
        columns.push_back({"CAPTIVES", "CAPTIVES", &Worth::Captives, kPale});
    if (cHasGold && !cIsSecret)
    {
        chain.push_back({"GOLD", "GOLD EARNED", &Worth::Gold, kGold});
        columns.push_back(chain.back());
    }
    if (!cIsSecret)
    {
        chain.push_back({"SOLDIERS", "NEW SOLDIERS", &Worth::NewSoldiers, kWhite});
        columns.push_back(chain.back());
    }

    std::vector<std::tuple<const char*, std::string, uint32_t>> lines;
    if (cIsSecret)
        lines.emplace_back("Gold and soldiers", "unknown, send spies", kGrey);
    if (cHasCaptives && !cIsSecret)
        lines.emplace_back("Captives", Count(cWorth.Captives), kWhite);
    // What its places don't earn, their homeland sends
    uint32_t earned = 0;
    for (size_t i = 0; i < m_owners.size() && i < m_cities.size(); ++i)
        earned += m_owners[i] == cSide ? m_cities[i].Gold : 0;
    if (camps)
        lines.emplace_back("War camps", Count(camps), kWhite);
    if (cWorth.Gold > earned)
        lines.emplace_back("From home", Count(cWorth.Gold - earned) + " gold", kGold);
    if (cWorth.MostSoldiers || cWorth.Soldiers)
        lines.emplace_back("Army", cWorth.MostSoldiers ? Count(cWorth.Soldiers) + " of " + Count(cWorth.MostSoldiers) : Count(cWorth.Soldiers), kWhite);
    if (cWorth.Gear)
        lines.emplace_back("Gear", Count(cWorth.Gear) + " of 4", kWhite);
    if (cHasTreasury && !cIsSecret && cSide < m_treasuries.size())
        lines.emplace_back("Treasury", Count(m_treasuries[cSide]) + " gold", kGold);
    if (cSide < m_standings.size() && m_standings[cSide])
    {
        const int cValue = *m_standings[cSide];
        lines.emplace_back("Your standing", Signed(cValue), cValue > 0 ? 0x7FE08C : cValue < 0 ? 0xFF6A5C : kWhite);
    }

    // The small ones by twos, with nothing but their people. Under the cities as long as that fits, otherwise in a column of their own beside them
    constexpr float kFoot = 628.f, kHead = 38.f, kApart = 30.f, kWide = 300.f, kSmallWide = 262.f, kGap = 16.f;
    const auto cRows = [&](size_t aGroup) { return aGroup ? (groups[aGroup].Places.size() + 1) / 2 : groups[aGroup].Places.size(); };
    const auto cHigh = [&](size_t aGroup) { return cRows(aGroup) ? kHead + groups[aGroup].High * static_cast<float>(cRows(aGroup)) : 0.f; };
    const float cListed = kTop + 114.f + 22.f * static_cast<float>(lines.size()), cSmall = cHigh(1) + cHigh(2);
    const bool cIsBeside = cSmall > 0.f && cListed + cHigh(0) + cSmall > kFoot;
    const float cTight = cIsBeside ? std::min(1.f, (kFoot - kTop) / cSmall) : 1.f;
    const float cBottom = cIsBeside ? std::max(cListed + cHigh(0), kTop + cSmall * cTight) : cListed + cHigh(0) + cSmall;
    const float cEdge = cIsBeside ? cLeft - (kSmallWide + kApart) * cU : cLeft;
    s_detailsFrom = cEdge / cU;
    cPen.Dim(aWidth, cEdge, cEdge - 60.f * cU, kTop * cU, cBottom * cU, cAlpha);
    cPen.Banner(cLeft + 13.f * cU, (kTop - 2.f) * cU, 20.f, cSide, cAlpha);
    const std::string cName = Upper(NameOf(cSide));
    const float cBegin = cLeft + 34.f * cU;
    cPen.Write(cPen.Fit(27.f, cName, cRight - cPen.Wide(14.f, "A DAY") - 12.f * cU - cBegin), cBegin, (kTop + 20.f) * cU, cName, ToInk(kWhite, cAlpha));
    cPen.Write(14.f, cRight, (kTop + 20.f) * cU, "A DAY", ToInk(kGrey, cAlpha), 1.f);
    cPen.Rule(cLeft, cRight, (kTop + 37.f) * cU, cAlpha);

    // One makes the next
    float y = kTop + 70.f;
    const float cPart = 300.f / static_cast<float>(chain.size());
    for (size_t i = 0; i < chain.size(); ++i)
    {
        const float cX = cLeft + cPart * (static_cast<float>(i) + 0.5f) * cU;
        cPen.Write(27.f, cX, y * cU, Count(cWorth.*chain[i].pField), ToInk(chain[i].Color, cAlpha), 0.5f);
        cPen.Write(13.f, cX, (y + 17.f) * cU, chain[i].cpLong, ToInk(kGrey, cAlpha), 0.5f);
        if (i == 0)
            continue;
        const float cTip = cLeft + (cPart * static_cast<float>(i) + 4.f) * cU, cY = (y - 8.f) * cU;
        aList.AddTriangleFilled(ImVec2(cTip - 7.f * cU, cY - 6.f * cU), ImVec2(cTip, cY), ImVec2(cTip - 7.f * cU, cY + 6.f * cU), ToInk(0xBBBDBF, 0.86f * cAlpha));
    }
    y += 44.f;
    for (const auto& [name, text, color] : lines)
    {
        cPen.Write(17.f, cLeft, y * cU, name, ToInk(kPale, cAlpha));
        cPen.Write(17.f, cRight, y * cU, text, ToInk(color, cAlpha), 1.f);
        y += 22.f;
    }
    const auto cNameAt = [&](size_t aIndex) { return aIndex < kTerritoryCities.size() ? std::string(kTerritoryCities[aIndex].cpName) : NameOfPlace(*BattleMuster::At(PlaceAt(aIndex))); };
    if (!groups[0].Places.empty())
    {
        const auto cEnd = [&](size_t aColumn) { return cRight - static_cast<float>(columns.size() - 1 - aColumn) * 55.f * cU; };
        cPen.Rule(cLeft, cRight, (y - 6.f) * cU, cAlpha);
        y += 16.f;
        cPen.Write(13.f, cLeft, y * cU, groups[0].cpName, ToInk(kGrey, cAlpha));
        for (size_t i = 0; i < columns.size(); ++i)
            cPen.Write(13.f, cEnd(i), y * cU, columns[i].cpName, ToInk(kGrey, cAlpha), 1.f);
        for (const size_t cIndex : groups[0].Places)
        {
            y += groups[0].High;
            const std::string cCalled = cNameAt(cIndex);
            cPen.Write(cPen.Fit(groups[0].Text, cCalled, cEnd(0) - cPen.Wide(groups[0].Text, "000") - 8.f * cU - cLeft), cLeft, y * cU, cCalled, ToInk(kWhite, cAlpha));
            for (size_t i = 0; i < columns.size(); ++i)
            {
                const uint32_t cNumber = m_cities[cIndex].*columns[i].pField;
                cPen.Write(groups[0].Text, cEnd(i), y * cU, cNumber ? Count(cNumber) : "-", ToInk(columns[i].Color, cAlpha), 1.f);
            }
        }
        y += 22.f;
    }
    if (cIsBeside)
    {
        // The middle of the map is full of names, more dark behind so that these can be read
        aList.AddRectFilled(ImVec2(cEdge - 12.f * cU, (kTop - 8.f) * cU), ImVec2(cEdge + (kSmallWide + 12.f) * cU, (kTop + cSmall * cTight - 4.f) * cU), ToInk(0x000000, 0.5f * cAlpha), 4.f * cU);
        y = kTop + 6.f;
    }
    const float cFrom = cEdge, cTo = cEdge + (cIsBeside ? kSmallWide : kWide) * cU, cHalf = (cTo - cFrom - kGap * cU) / 2.f;
    for (size_t g = 1; g < groups.size(); ++g)
    {
        const std::vector<size_t>& cPlaces = groups[g].Places;
        if (cPlaces.empty())
            continue;
        uint32_t folk = 0;
        for (const size_t cIndex : cPlaces)
            folk += m_cities[cIndex].People;
        cPen.Rule(cFrom, cTo, (y - 6.f * cTight) * cU, cAlpha);
        y += 16.f * cTight;
        cPen.Write(13.f, cFrom, y * cU, fmt::format("{} {}", cPlaces.size(), cPlaces.size() == 1 ? std::string(groups[g].cpName, std::strlen(groups[g].cpName) - 1) : std::string(groups[g].cpName)), ToInk(kGrey, cAlpha));
        cPen.Write(13.f, cTo, y * cU, Count(folk) + " PEOPLE", ToInk(kGrey, cAlpha), 1.f);
        const float cText = groups[g].Text * std::max(0.8f, cTight);
        for (size_t i = 0; i < cPlaces.size(); ++i)
        {
            const float cX = cFrom + (i < cRows(g) ? 0.f : cHalf + kGap * cU), cY = (y + groups[g].High * cTight * static_cast<float>(i % cRows(g) + 1)) * cU;
            const std::string cCalled = cNameAt(cPlaces[i]);
            const uint32_t cFolk = m_cities[cPlaces[i]].People;
            cPen.Write(cPen.Fit(cText, cCalled, cHalf - cPen.Wide(cText, "00") - 6.f * cU), cX, cY, cCalled, ToInk(kWhite, cAlpha));
            cPen.Write(cText, cX + cHalf, cY, cFolk ? Count(cFolk) : "-", ToInk(kPale, cAlpha), 1.f);
        }
        y += (groups[g].High * static_cast<float>(cRows(g)) + 22.f) * cTight;
    }
}

std::optional<std::array<float, 2>> TerritoryService::FindFight(const Fight& acFight, float aWidth, float aHeight) const noexcept
{
    NiPoint3 at{}, screen{};
    at.x = acFight.X, at.y = acFight.Y, at.z = acFight.Z;
    if (acFight.City < kTerritoryCities.size())
    {
        const auto& city = kTerritoryCities[acFight.City];
        at.x = city.X, at.y = city.Y, at.z = city.Z;
    }
    else if (const auto cSpot = IsRoad(acFight.City) ? std::nullopt : FindSpot(acFight.City))
        at.x = cSpot->X, at.y = cSpot->Y, at.z = cSpot->Z;
    if (!HUDMenuUtils::WorldPtToScreenPt3(at, screen) || screen.z < 0.f || screen.x < 0.f || screen.x > 1.f || screen.y < 0.f || screen.y > 1.f)
        return std::nullopt;
    return std::array{aWidth * screen.x, aHeight * (1.f - screen.y)};
}

// Which city or battle the player points at
void TerritoryService::Point(float aWidth, float aHeight) noexcept
{
    constexpr float kReach = 24.f;
    const Fight* pFound = nullptr;
    if (m_testPoint >= 0)
        pFound = static_cast<size_t>(m_testPoint) < m_fights.size() ? &m_fights[m_testPoint] : nullptr;
    else if (const auto cMarked = std::find_if(m_fights.begin(), m_fights.end(), [&](const Fight& acFight) { return acFight.City == m_marked; }); cMarked != m_fights.end())
        pFound = &*cMarked;
    else
    {
        float nearest = kReach * aHeight / kStage;
        for (const Fight& fight : m_fights)
        {
            const auto cPlace = FindFight(fight, aWidth, aHeight);
            const float cFar = cPlace ? std::hypot((*cPlace)[0] - aWidth * m_cursor[0], (*cPlace)[1] - aHeight * m_cursor[1]) : FLT_MAX;
            if (cFar < nearest)
                nearest = cFar, pFound = &fight;
        }
    }
    if (pFound && m_testPoint < 0 && (IsOnPanel() || (m_pinned >= 0 && pFound->City == PlaceOf(static_cast<uint8_t>(m_pinned)))))
        pFound = nullptr; // the panel has it all
    const bool cIsSame = pFound && pFound->City == m_pointed.City && pFound->X == m_pointed.X && pFound->Y == m_pointed.Y;
    if (pFound && (cIsSame || m_pointing < 0.05f))
        m_pointed = *pFound; // the other one fades first
    const float cBy = std::min(0.1f, ImGui::GetIO().DeltaTime) * 9.f;
    m_pointing = std::clamp(m_pointing + (pFound && pFound->City == m_pointed.City && pFound->X == m_pointed.X ? cBy : -cBy), 0.f, 1.f);
}

// Two swords where armies meet between the cities, the game has no mark of its own there
void TerritoryService::DrawRoadFights(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    for (const Fight& fight : m_fights)
    {
        const auto cPlace = IsRoad(fight.City) ? FindFight(fight, aWidth, aHeight) : std::nullopt;
        if (!cPlace)
            continue;
        const float cX = (*cPlace)[0], cY = (*cPlace)[1], cAlpha = GetRoom(cX / cU, aWidth / cU);
        for (const bool cIsBack : {true, false})
        {
            const ImU32 cInk = cIsBack ? ToInk(0x000000, 0.8f * cAlpha) : ToInk(0xF4EFE6, cAlpha);
            const float cThick = (cIsBack ? 5.f : 2.2f) * cU;
            for (const float cWay : {-1.f, 1.f})
            {
                const auto cAt = [&](float aAlong, float aAcross) { return ImVec2(cX + cWay * (aAlong * 0.707f - aAcross * 0.707f) * cU, cY + (-aAlong * 0.707f - aAcross * 0.707f) * cU); };
                aList.AddLine(cAt(-13.f, 0.f), cAt(14.f, 0.f), cInk, cThick);
                aList.AddLine(cAt(-7.f, -4.5f), cAt(-7.f, 4.5f), cInk, cThick);
            }
        }
    }
}

// Who attacks, who defends, who has joined them, and with how many soldiers
void TerritoryService::DrawFight(ImDrawList& aList, float aWidth, float aHeight) const noexcept
{
    const auto cPlace = m_pointing > 0.01f ? FindFight(m_pointed, aWidth, aHeight) : std::nullopt;
    if (!cPlace)
        return;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit, cAlpha = m_pointing;
    const auto cNow = Clock::now();
    const auto cLeftOf = [&](const Troop& acTroop) { return static_cast<int>(std::max<int64_t>(0, std::chrono::ceil<std::chrono::seconds>(acTroop.Arrives - cNow).count())); };

    const auto cParts = SortTroops(m_pointed);
    const bool cIsAttacked = !cParts[0].empty(), cIsRoadFight = IsRoad(m_pointed.City);
    size_t nearest = 0;
    for (size_t i = 1; cIsRoadFight && i < kTerritoryCities.size(); ++i)
    {
        const auto cFar = [&](size_t aCity) { return std::hypot(kTerritoryCities[aCity].X - m_pointed.X, kTerritoryCities[aCity].Y - m_pointed.Y); };
        if (cFar(i) < cFar(nearest))
            nearest = i;
    }
    // A city, a village, or somewhere on the road
    const BattleMuster* const pVillage = !cIsRoadFight && m_pointed.City >= kTerritoryCities.size() ? BattleMuster::At(m_pointed.City) : nullptr;
    const size_t cCity = cIsRoadFight ? nearest : pVillage ? std::min<size_t>(pVillage->City, kTerritoryCities.size() - 1) : std::min<size_t>(m_pointed.City, kTerritoryCities.size() - 1);
    const size_t cOwnerAt = pVillage ? kTerritoryCities.size() + pVillage->Hold - BattleRoad::kVillages : m_pointed.City;
    const uint8_t cOwner = !cIsRoadFight && cOwnerAt < m_owners.size() ? m_owners[cOwnerAt] : kNoSide;
    const std::string cTitle = cIsRoadFight ? "BATTLE ON THE ROAD" : Upper(pVillage ? NameOfPlace(*pVillage) : std::string(kTerritoryCities[cCity].cpName));
    const std::string cBelow = cIsRoadFight ? fmt::format("Two armies met near {}", kTerritoryCities[cCity].cpName) : cOwner == kNoSide ? kTerritoryCities[cCity].cpHold : fmt::format("{}, held by {}", kTerritoryCities[cCity].cpHold, NameOf(cOwner));
    std::string state;
    if (cIsAttacked)
    {
        int left = INT_MAX;
        for (const Troop* const pTroop : cParts[0])
            left = std::min(left, cLeftOf(*pTroop));
        state = left > 0 ? ToClock(left) : cIsRoadFight ? "FIGHTING" : "UNDER ATTACK";
    }

    constexpr float kWide = 330.f, kEdge = 16.f;
    const float cHigh = 62.f + DrawParties(aList, aHeight, m_pointed, 0.f, 1000.f, 0.f, 0.f) + 10.f;

    // Beside the mark and below its name. Where that doesn't fit, above it and beside the countdown
    const float cStageWide = std::min(aWidth / cU, s_detailsFrom), cMarkX = (*cPlace)[0] / cU, cMarkY = (*cPlace)[1] / cU;
    float top = cMarkY + 24.f, aside = 40.f;
    if (top + cHigh > 632.f)
        top = std::max(8.f, std::min(cMarkY - 24.f, 632.f) - cHigh), aside = 135.f;
    const float cLeftEdge = cMarkX + aside + kWide < cStageWide - 12.f ? cMarkX + aside : std::max(8.f, std::min(s_detailsFrom - kWide, cMarkX - aside - kWide + (s_detailsFrom < cMarkX + aside + kWide ? 60.f : 0.f)));
    const float cLeft = (cLeftEdge + kEdge) * cU, cRight = (cLeftEdge + kWide - kEdge) * cU;
    cPen.Frame(cLeftEdge * cU, top * cU, (cLeftEdge + kWide) * cU, (top + cHigh) * cU, cAlpha);

    float y = top + 27.f;
    cPen.Write(cPen.Fit(26.f, cTitle, cRight - cLeft - (state.empty() ? 0.f : cPen.Wide(state.size() > 8 ? 18.f : 26.f, state) + 10.f * cU)), cLeft, y * cU, cTitle, ToInk(0xFFFFFF, cAlpha));
    if (!state.empty())
        cPen.Write(state.size() > 8 ? 18.f : 26.f, cRight, y * cU, state, ToInk(0xFF9C8C, cAlpha), 1.f);
    y += 18.f;
    cPen.Write(cPen.Fit(15.f, cBelow, cRight - cLeft), cLeft, y * cU, cBelow, ToInk(0xC9C5BB, cAlpha));
    y += 11.f;
    cPen.Rule(cLeft, cRight, y * cU, cAlpha);
    static_cast<void>(DrawParties(aList, aHeight, m_pointed, cLeft, cRight, y + 6.f, cAlpha));
}

std::array<std::vector<const TerritoryService::Troop*>, 3> TerritoryService::SortTroops(const Fight& acFight) const noexcept
{
    std::array<std::vector<const Troop*>, 3> parts;
    for (const Troop& troop : acFight.Troops)
    {
        // Two who aren't friends fight each other over a place too
        const bool cIsRival = troop.IsAttacking && !parts[0].empty() && GetBond(parts[0].front()->Side, troop.Side) != Bond::kAlly;
        parts[!troop.IsAttacking ? 2 : cIsRival ? 1 : 0].push_back(&troop);
    }
    return parts;
}

float TerritoryService::DrawParties(ImDrawList& aList, float aHeight, const Fight& acFight, float aLeft, float aRight, float aTop, float aAlpha) const noexcept
{
    constexpr uint32_t kWhite = 0xFFFFFF, kGrey = 0xC9C5BB;
    constexpr float kRow = 24.f;
    const Pen cPen(aList, aHeight);
    const float cU = cPen.Unit;
    const auto cNow = Clock::now();
    const auto cLeftOf = [&](const Troop& acTroop) { return static_cast<int>(std::max<int64_t>(0, std::chrono::ceil<std::chrono::seconds>(acTroop.Arrives - cNow).count())); };
    const auto cParts = SortTroops(acFight);
    std::array<uint32_t, 3> sums{};
    for (size_t i = 0; i < cParts.size(); ++i)
    {
        for (const Troop* const pTroop : cParts[i])
            sums[i] += pTroop->Soldiers;
    }
    float y = aTop;
    // How strong they are against each other, in their colors
    if (const uint32_t cAll = sums[0] + sums[1] + sums[2]; !cParts[0].empty())
    {
        y += 6.f;
        float x = aLeft;
        const float cRoom = aRight - aLeft - 4.f * cU * static_cast<float>(std::count_if(cParts.begin(), cParts.end(), [](const auto& acPart) { return !acPart.empty(); }) - 1);
        for (const auto& part : cParts)
        {
            for (const Troop* const pTroop : part)
            {
                const float cPart = cAll ? static_cast<float>(pTroop->Soldiers) / static_cast<float>(cAll) * cRoom : 0.f;
                const TerritorySide& side = GetTerritorySide(pTroop->Side);
                aList.AddRectFilled(ImVec2(x, y * cU), ImVec2(x + cPart, (y + 7.f) * cU), ToInk(side.Fill, aAlpha));
                aList.AddRect(ImVec2(x, y * cU), ImVec2(x + cPart, (y + 7.f) * cU), ToInk(side.Edge, 0.75f * aAlpha));
                x += cPart;
            }
            x += part.empty() ? 0.f : 4.f * cU;
        }
        y += 10.f;
    }
    static constexpr std::pair<const char*, uint32_t> s_titles[]{{"ATTACK", 0xFF9C8C}, {"RIVALS, AGAINST BOTH", 0xF2B45A}, {"DEFENSE", 0x9FC6F0}};
    for (size_t i = 0; i < cParts.size(); ++i)
    {
        if (cParts[i].empty())
            continue;
        y += 20.f;
        cPen.Write(15.f, aLeft, y * cU, s_titles[i].first, ToInk(s_titles[i].second, aAlpha));
        cPen.Write(15.f, aRight, y * cU, Count(sums[i]) + (sums[i] == 1 ? " soldier" : " soldiers"), ToInk(kGrey, aAlpha), 1.f);
        y += 6.f;
        for (const Troop* const pTroop : cParts[i])
        {
            const bool cHasJoined = pTroop != cParts[i].front() && i != 1;
            const int cSeconds = cLeftOf(*pTroop);
            const std::string cName = NameOf(pTroop->Side), cNumber = pTroop->Sent > pTroop->Soldiers ? fmt::format("{} of {}", Count(pTroop->Soldiers), Count(pTroop->Sent)) : Count(pTroop->Soldiers);
            const std::string cWhen = cSeconds > 0 ? fmt::format("{} {}", cHasJoined ? "joins in" : "in", ToClock(cSeconds)) : cHasJoined ? "joined" : "";
            const float cText = (y + 17.f) * cU, cNumbers = aRight - 80.f * cU;
            cPen.Banner(aLeft + 9.f * cU, (y + 1.f) * cU, 13.f, pTroop->Side, aAlpha);
            cPen.Write(18.f, aRight, cText, cNumber, ToInk(kWhite, aAlpha), 1.f);
            if (!cWhen.empty())
                cPen.Write(14.f, cNumbers, cText, cWhen, ToInk(cSeconds > 0 ? 0xF2CE72 : kGrey, aAlpha), 1.f);
            const float cBegin = aLeft + 26.f * cU, cStop = cWhen.empty() ? cNumbers + 20.f * cU : cNumbers - cPen.Wide(14.f, cWhen) - 8.f * cU;
            cPen.Write(cPen.Fit(18.f, cName, cStop - cBegin), cBegin, cText, cName, ToInk(kWhite, aAlpha));
            y += kRow;
        }
        y += 6.f;
    }
    if (cParts[0].empty())
    {
        cPen.Write(15.f, aLeft, (y + 20.f) * cU, "No attack that you know of", ToInk(kGrey, aAlpha));
        y += 22.f;
    }
    return y;
}

#include "TerritoryPanel.inl"
#include "TerritorySight.inl"
#include "TerritoryGoals.inl"

void TerritoryService::Test(const std::string& acLine) noexcept
{
    std::istringstream words(acLine);
    std::string skip, what;
    words >> skip >> what;
    if (TestPanel(what, words) || m_pBirds->Test(what))
        return;
    if (what == "battle") // the city or 255, x, y, z, and for every side: which one, 1 if it attacks, soldiers, how many it sent, seconds. Alone: none
    {
        std::scoped_lock _(m_lock);
        Fight fight;
        int city = 0, side = 0, attacks = 0, seconds = 0;
        if (!(words >> city >> fight.X >> fight.Y >> fight.Z))
        {
            m_fights.clear();
            return;
        }
        fight.City = static_cast<uint8_t>(city);
        for (Troop troop; words >> side >> attacks >> troop.Soldiers >> troop.Sent >> seconds;)
        {
            troop.Side = static_cast<uint8_t>(side), troop.IsAttacking = attacks != 0, troop.Arrives = Clock::now() + std::chrono::seconds(seconds);
            fight.Troops.push_back(troop);
        }
        m_fights.push_back(std::move(fight));
        return;
    }
    if (what == "point") // as if the mouse were there: the number of the battle, or nothing
    {
        std::scoped_lock _(m_lock);
        if (!(words >> m_testPoint))
            m_testPoint = -1;
        return;
    }
    if (what == "name" || what == "feelings" || what == "standing") // name: which one, its name, "|" and its people
    {
        std::scoped_lock _(m_lock);
        int number = 0;
        if (what == "feelings")
        {
            for (m_feelings.clear(); words >> number;)
                m_feelings.push_back(static_cast<int8_t>(number));
            return;
        }
        std::string name, people;
        words >> number >> std::ws;
        if (int value = 0; what == "standing")
        {
            words >> value;
            m_standings[number & 15] = static_cast<int8_t>(value);
            return;
        }
        std::getline(words, name, '|');
        std::getline(words, people);
        m_names[number & 15] = {Clean(name), Clean(people)};
        return;
    }
    if (what == "aim") // as if the player pointed there, in parts of the screen. Alone: as they really do
    {
        std::scoped_lock _(m_lock);
        if (!(words >> m_testAim[0] >> m_testAim[1]))
            m_testAim = {-1.f, -1.f};
        return;
    }
    if (what == "shift") // how much of the camera's shift is taken back: 1, -1, or 0 for none
    {
        std::scoped_lock _(m_lock);
        if (!(words >> m_shiftBy))
            m_shiftBy = 1.f;
        return;
    }
    std::vector<uint32_t> numbers;
    for (uint32_t number; words >> number;)
        numbers.push_back(number);
    std::scoped_lock _(m_lock);
    if (what == "on" || what == "off")
        m_isOn = what == "on";
    else if (what == "owners")
        m_owners.assign(numbers.begin(), numbers.end());
    else if (what == "relations")
        m_relations.assign(numbers.begin(), numbers.end());
    else if (what == "choose")
        m_chosen = numbers.empty() ? -1 : static_cast<int>(numbers[0]);
    else if (what == "threat" && numbers.size() == 3)
        m_threats.push_back({static_cast<uint8_t>(numbers[0]), static_cast<uint8_t>(numbers[1]), Clock::now() + std::chrono::seconds(numbers[2])}), SortThreats();
    else if (what == "fight")
        m_contested = numbers.empty() ? 0 : 1u << (numbers[0] & 31);
    else if (what == "city" || what == "side") // which one, people, captives, gold, new soldiers, soldiers, most soldiers, treasury, gear
    {
        numbers.resize(9);
        auto& list = what == "city" ? m_cities : m_sides;
        numbers[0] = std::min(numbers[0], what == "city" ? 127u : 31u);
        list.resize(std::max<size_t>(list.size(), numbers[0] + 1));
        list[numbers[0]] = {numbers[1], numbers[2], numbers[3], numbers[4], numbers[5], numbers[6], numbers[8], what == "city" ? numbers[7] : 0};
        m_treasuries.resize(m_sides.size());
        if (what == "side")
            m_treasuries[numbers[0]] = numbers[7];
    }
    else if (what == "trail" && numbers.size() > 3) // side, thousandths of the last leg, places (128 more when taken), then 99 and those ahead
    {
        const auto cMark = std::find(numbers.begin() + 2, numbers.end(), 99u);
        AddTrail(static_cast<uint8_t>(numbers[0]), numbers[1], {numbers.begin() + 2, cMark}, {cMark == numbers.end() ? cMark : cMark + 1, numbers.end()});
    }
    else if (what == "calm")
        m_threats.clear(), m_trails.clear(), m_contested = 0;
    else if (what == "probe")
        m_probe = true;
}
