#include <TiltedOnlinePCH.h>

#include <Services/CompassService.h>
#include <Services/BattleService.h>
#include <Services/ImguiService.h>
#include <Services/SharedCharacter.h>
#include <Services/SharedMapService.h>
#include <Services/TransportService.h>

#include <Events/UpdateEvent.h>
#include <Forms/TESForm.h>
#include <Games/References.h>
#include <Games/Skyrim/Interface/IMenu.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Messages/NotifyBattle.h>
#include <Misc/BSFixedString.h>
#include <PlayerCharacter.h>
#include <World.h>

#include <imgui.h>

#include "GoalWords.h"
#include "MovieView.h"
#include "TerritorySides.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

namespace
{
constexpr auto kLooksEvery = 250ms;
constexpr auto kIsOld = 100ms; // the HUD wasn't drawn since then
constexpr float kFoesReach = 8192.f, kMineReach = 20000.f, kFades = 0.8f; // beyond that part of the way they fade
constexpr size_t kMostFoes = 60;
constexpr uint32_t kPlayerBlue = 0x2FA8FF, kGold = 0xFFC846;
// The game's own dot: a disc of that size on its stage, with a black ring around it
constexpr float kDisc = 2.1f, kRing = 3.f;

constexpr const char* kHolder = "_root.HUDMovieBaseInstance.CompassShoutMeterHolder";

using TPostDisplay = void(__fastcall*)(IMenu*);
TPostDisplay RealHudDisplay = nullptr;

void __fastcall HookHudDisplay(IMenu* apMenu)
{
    RealHudDisplay(apMenu);
    World::Get().ctx().at<CompassService>().ReadCompass(apMenu->uiMovie);
}

// One of the HUD's own steps, exchanged for ours: nobody else has this list of steps
void HookHud() noexcept
{
    constexpr size_t kPostDisplay = 6;
    static const BSFixedString s_name("HUD Menu");
    IMenu* const pHud = RealHudDisplay || !UI::Get() ? nullptr : UI::Get()->FindMenuByName(s_name);
    if (!pHud || !pHud->uiMovie)
        return;
    void** const pSteps = *reinterpret_cast<void***>(pHud);
    DWORD before = 0;
    if (!VirtualProtect(pSteps + kPostDisplay, sizeof(void*), PAGE_READWRITE, &before))
        return;
    RealHudDisplay = reinterpret_cast<TPostDisplay>(pSteps[kPostDisplay]);
    pSteps[kPostDisplay] = reinterpret_cast<void*>(&HookHudDisplay);
    VirtualProtect(pSteps + kPostDisplay, sizeof(void*), before, &before);
    spdlog::info("Compass: drawing on it now");
}

ImU32 Ink(uint32_t aColor, float aAlpha) noexcept
{
    return IM_COL32(aColor >> 16 & 0xFF, aColor >> 8 & 0xFF, aColor & 0xFF, static_cast<int>(std::clamp(aAlpha, 0.f, 1.f) * 255.f));
}

float LightOf(uint32_t aColor) noexcept
{
    return (0.30f * (aColor >> 16 & 0xFF) + 0.59f * (aColor >> 8 & 0xFF) + 0.11f * (aColor & 0xFF)) / 255.f;
}

uint32_t Lighter(uint32_t aColor, float aBy) noexcept
{
    uint32_t color = 0;
    for (const int cShift : {16, 8, 0})
    {
        const float cPart = static_cast<float>(aColor >> cShift & 0xFF);
        color |= static_cast<uint32_t>(cPart + (255.f - cPart) * aBy) << cShift;
    }
    return color;
}
} // namespace

CompassService::CompassService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
{
    m_updateConnection = aDispatcher.sink<UpdateEvent>().connect<&CompassService::OnUpdate>(this);
    m_drawConnection = aImgui.OnDraw.connect<&CompassService::OnDraw>(this);
    m_battleConnection = aDispatcher.sink<NotifyBattle>().connect<&CompassService::OnBattle>(this);
}

void CompassService::OnBattle(const NotifyBattle& acMessage) noexcept
{
    const size_t cBefore = m_goals.size();
    m_goals.clear();
    for (const auto& goal : acMessage.Goals)
    {
        if (goal.IsLater) // one thing after the other, the map has them all
            continue;
        NiPoint3 at{};
        at.x = static_cast<float>(goal.X), at.y = static_cast<float>(goal.Y);
        m_goals.push_back({at, goal.Side, GoalWords(goal)});
    }
    if (m_goals.size() != cBefore)
    {
        for (const auto& goal : acMessage.Goals)
            spdlog::info("Compass: sent to {} {}: {}, {}{}", goal.X, goal.Y, GoalWords(goal), GoalSource(goal), goal.IsLater ? ", later" : "");
        if (acMessage.Goals.empty())
            spdlog::info("Compass: sent nowhere any more");
    }
}

void CompassService::ReadCompass(void* apMovie) noexcept
{
    const auto cRead = [&](const char* acpWhat) {
        char path[160];
        std::snprintf(path, sizeof(path), "%s%s", kHolder, acpWhat);
        return MovieView::Read(apMovie, path);
    };
    const auto cSeen = cRead("._visible"), cIsThere = cRead(".Compass._visible"), cAlpha = cRead("._alpha"), cAll = MovieView::Read(apMovie, "_root.HUDMovieBaseInstance._alpha");
    const auto cWide = cRead(".Compass.CompassMask_mc._width"), cAt = cRead(".Compass.DirectionRect._x");
    const auto cZero = MovieView::Read(apMovie, "_root.HUDMovieBaseInstance.CompassZeroX"), cFull = MovieView::Read(apMovie, "_root.HUDMovieBaseInstance.CompassThreeSixtyX");
    Compass compass;
    if (cSeen.value_or(0.) > 0. && cIsThere.value_or(0.) > 0. && cWide && cAt && cZero && cFull && std::abs(*cFull - *cZero) > 1.)
    {
        char path[160];
        std::snprintf(path, sizeof(path), "%s.Compass.DirectionRect.MarkerHolder", kHolder);
        // The middle of the compass moves over the strip with the directions, its marks lie on that
        const float cMiddle = static_cast<float>(-*cAt), cHalf = static_cast<float>(*cWide / 2.);
        const auto cHere = MovieView::OnScreen(apMovie, path, {cMiddle, 0.f}), cEnd = MovieView::OnScreen(apMovie, path, {cMiddle + cHalf, 0.f});
        if (cHere && cEnd && cEnd->X > cHere->X)
        {
            compass.X = cHere->X, compass.Y = cHere->Y, compass.Half = cEnd->X - cHere->X;
            compass.Unit = compass.Half / cHalf;
            compass.Turned = static_cast<float>((*cAt - *cZero) / (*cFull - *cZero) * 360.);
            compass.Shows = static_cast<float>(cHalf * 360. / std::abs(*cFull - *cZero));
            compass.Alpha = static_cast<float>(cAlpha.value_or(100.) / 100. * cAll.value_or(100.) / 100.);
        }
    }
    compass.SeenAt = Clock::now();
    std::scoped_lock _(m_drawLock);
    m_compass = compass;
}

void CompassService::OnUpdate(const UpdateEvent&) noexcept
{
    const PlayerCharacter* const pMe = PlayerCharacter::Get();
    if (!m_transport.IsOnline() || !pMe || !pMe->parentCell || SharedCharacter::IsLoadingScreenUp())
    {
        m_marks.clear();
        if (!m_transport.IsOnline())
            m_goals.clear();
        std::scoped_lock _(m_drawLock);
        m_dots.clear();
        m_signs.clear();
        return;
    }
    HookHud();
    const auto cNow = Clock::now();
    if (cNow >= m_nextLook)
    {
        m_nextLook = cNow + kLooksEvery;
        m_marks = m_world.ctx().at<BattleService>().ListForCompass();
        // Whoever is too far away to be in this game, as the server says every other second
        for (const auto& [at, name] : m_world.ctx().at<SharedMapService>().ListFarPlayers())
            m_marks.push_back({0, Is::kPlayer, 0xFF, at});
    }
    std::vector<Dot> dots;
    size_t foes = 0;
    for (Mark& mark : m_marks)
    {
        if (mark.FormId)
        {
            const Actor* const cpActor = Cast<Actor>(TESForm::GetById(mark.FormId));
            if (!cpActor || cpActor->IsDead())
                continue;
            mark.At = cpActor->position;
        }
        const float cX = mark.At.x - pMe->position.x, cY = mark.At.y - pMe->position.y;
        dots.push_back({std::atan2(cX, cY) * 57.29578f, std::hypot(cX, cY), mark.What, mark.Side, mark.FormId != 0});
        foes += mark.What == Is::kFoe;
    }
    // The closest on top, and the most important kind above the others
    std::sort(dots.begin(), dots.end(), [](const Dot& acOne, const Dot& acOther) { return acOne.What != acOther.What ? acOne.What < acOther.What : acOne.Away > acOther.Away; });
    if (foes > kMostFoes)
        dots.erase(dots.begin(), dots.begin() + (foes - kMostFoes));
    std::vector<Sign> signs;
    for (const Goal& goal : m_goals)
    {
        const auto cAt = m_world.ctx().at<SharedMapService>().FromMap(goal.At);
        if (!cAt)
            continue;
        const float cX = cAt->x - pMe->position.x, cY = cAt->y - pMe->position.y;
        signs.push_back({std::atan2(cX, cY) * 57.29578f, std::hypot(cX, cY), goal.Side, pMe->IsInCombat() ? std::string{} : goal.Says});
    }
    std::scoped_lock _(m_drawLock);
    m_signs = std::move(signs);
    m_dots = std::move(dots);
    if (cNow >= m_nextWord && !m_dots.empty())
    {
        m_nextWord = cNow + 60s;
        const auto cCount = [&](Is aWhat) { return std::count_if(m_dots.begin(), m_dots.end(), [&](const Dot& acDot) { return acDot.What == aWhat; }); };
        spdlog::info("Compass: {} players, {} enemies, {} of the own platoon. It's at {:.0f} {:.0f}, {:.0f} wide, a unit is {:.2f}, points to {:.0f}, shows {:.0f} each way, {:.2f} visible", cCount(Is::kPlayer), cCount(Is::kFoe), cCount(Is::kMine), m_compass.X, m_compass.Y, m_compass.Half * 2.f, m_compass.Unit,
                     m_compass.Turned, m_compass.Shows, m_compass.Alpha);
    }
}

void CompassService::OnDraw() noexcept
{
    std::scoped_lock _(m_drawLock);
    if ((m_dots.empty() && m_signs.empty()) || m_compass.Alpha <= 0.01f || Clock::now() - m_compass.SeenAt > kIsOld)
        return;
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const float cU = m_compass.Unit;
    for (const Dot& dot : m_dots)
    {
        const float cBeside = std::remainder(dot.Heading - m_compass.Turned, 360.f);
        if (std::abs(cBeside) >= m_compass.Shows)
            continue;
        const float cReach = dot.What == Is::kFoe ? kFoesReach : kMineReach;
        const float cFar = dot.What == Is::kPlayer ? 0.f : dot.Away / cReach;
        // It ends softly on both sides, as the compass does
        const float cAlpha = m_compass.Alpha * std::clamp((1.f - cFar) / (1.f - kFades), 0.f, 1.f) * std::clamp((m_compass.Shows - std::abs(cBeside)) / (m_compass.Shows * 0.06f), 0.f, 1.f);
        if (cAlpha <= 0.01f)
            continue;
        const ImVec2 cAt(m_compass.X + cBeside / m_compass.Shows * m_compass.Half, m_compass.Y);
        const auto cDisc = [&](float aSize, uint32_t aColor) { list.AddCircleFilled(cAt, aSize * cU, Ink(aColor, cAlpha), 24); };
        const TerritorySide& side = GetTerritorySide(dot.Side);
        if (dot.What == Is::kPlayer)
        {
            const float cSize = dot.IsLoaded ? 1.25f : 1.f;
            cDisc(kRing * cSize, 0x000000);
            cDisc(kDisc * cSize * 1.05f, kPlayerBlue);
        }
        else if (dot.What == Is::kMine) // a lighter shade, and the hem of their banner around it
        {
            cDisc(kRing * 1.12f, 0x000000);
            cDisc(kDisc * 1.28f, side.Edge);
            cDisc(kDisc * 0.8f, Lighter(side.Fill, 0.3f));
        }
        else
        {
            cDisc(kRing * 1.04f, 0x000000);
            if (LightOf(side.Fill) < 0.15f) // black on black says nothing
            {
                cDisc(kDisc * 1.1f, side.Edge);
                cDisc(kDisc * 0.7f, side.Fill);
            }
            else
                cDisc(kDisc * 1.04f, side.Fill);
        }
    }
    DrawSigns();
}

// A gold sign in the shape of a kite with the color of who has sent them in it: nothing else on the compass looks like that. Whoever faces it reads
// below what it is and how far away. Behind their back an arrow at that end says which way to turn
void CompassService::DrawSigns() const noexcept
{
    constexpr float kThere = 2500.f, kMeters = 0.0143f;
    ImDrawList& list = *ImGui::GetBackgroundDrawList();
    const float cU = m_compass.Unit;
    const Sign* pFaced = nullptr;
    float least = 0.14f * m_compass.Shows;
    for (const Sign& sign : m_signs)
    {
        const float cBeside = std::remainder(sign.Heading - m_compass.Turned, 360.f);
        const bool cIsBeyond = std::abs(cBeside) >= m_compass.Shows * 0.97f;
        const float cX = m_compass.X + std::clamp(cBeside / m_compass.Shows, -0.97f, 0.97f) * m_compass.Half, cY = m_compass.Y;
        const float cAlpha = m_compass.Alpha * (sign.Away < kThere ? 0.45f : 1.f);
        const TerritorySide& side = GetTerritorySide(sign.Side);
        if (cIsBeyond)
        {
            const float cWay = cBeside > 0.f ? 1.f : -1.f;
            const auto cArrow = [&](float aGrow, uint32_t aColor) {
                list.AddTriangleFilled(ImVec2(cX + cWay * (4.6f + aGrow * 1.8f) * cU, cY), ImVec2(cX - cWay * (2.6f + aGrow) * cU, cY - (4.4f + aGrow * 1.4f) * cU), ImVec2(cX - cWay * (2.6f + aGrow) * cU, cY + (4.4f + aGrow * 1.4f) * cU), Ink(aColor, cAlpha));
            };
            cArrow(1.f, 0x000000);
            cArrow(0.f, kGold);
            continue;
        }
        const auto cKite = [&](float aSize, uint32_t aColor) {
            list.AddQuadFilled(ImVec2(cX, cY - 5.4f * aSize * cU), ImVec2(cX + 4.f * aSize * cU, cY - 0.8f * aSize * cU), ImVec2(cX, cY + 6.6f * aSize * cU), ImVec2(cX - 4.f * aSize * cU, cY - 0.8f * aSize * cU), Ink(aColor, cAlpha));
        };
        cKite(1.32f, 0x000000);
        cKite(1.05f, kGold);
        cKite(0.56f, 0x000000);
        cKite(0.44f, LightOf(side.Fill) < 0.15f ? side.Edge : side.Fill);
        if (std::abs(cBeside) < least && !sign.Says.empty())
            least = std::abs(cBeside), pFaced = &sign;
    }
    if (!pFaced)
        return;
    ImFont* font = ImGui::GetFont();
    for (ImFont* pOne : ImGui::GetIO().Fonts->Fonts)
    {
        if (std::strcmp(pOne->GetDebugName(), "Battle 20") == 0)
            font = pOne;
    }
    const float cMeters = pFaced->Away * kMeters, cHigh = 15.f * cU;
    const std::string cSays = pFaced->Away < kThere ? pFaced->Says : cMeters < 1000.f ? fmt::format("{}, {:.0f} m", pFaced->Says, std::round(cMeters / 10.f) * 10.f) : fmt::format("{}, {:.1f} km", pFaced->Says, cMeters / 1000.f);
    const float cWide = font->CalcTextSizeA(cHigh, FLT_MAX, 0.f, cSays.c_str()).x;
    const ImVec2 cAt(std::floor(m_compass.X - cWide / 2.f), std::floor(std::max(1.f, m_compass.Y - 11.f * cU - cHigh))); // above it, whoever is looked at has their name below
    for (const auto& [x, y] : {std::pair{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}, {0.f, 1.f}, {1.f, 1.f}, {2.f, 2.f}})
        list.AddText(font, cHigh, ImVec2(cAt.x + x, cAt.y + y), Ink(0x000000, 0.6f * m_compass.Alpha), cSays.c_str());
    list.AddText(font, cHigh, cAt, Ink(0xFFE3A0, m_compass.Alpha), cSays.c_str());
}
