#include "Projectile.h"
#include <Games/Skyrim/Forms/TESObjectWEAP.h>
#include <Games/Skyrim/Forms/MagicItem.h>
#include <Games/Skyrim/Forms/TESAmmo.h>
#include <Actor.h>
#include <Games/ActorExtension.h>
#include <World.h>
#include <Events/ProjectileLaunchedEvent.h>
#include <Games/Skyrim/Forms/TESObjectCELL.h>
#include <Forms/SpellItem.h>
#include <PlayerCharacter.h>
#include <Services/RiderService.h>
#include <Services/SpecialAttackService.h>

#include <cmath>

TP_THIS_FUNCTION(TLaunch, BSPointerHandle<Projectile>*, BSPointerHandle<Projectile>, Projectile::LaunchData& arData);
static TLaunch* RealLaunch = nullptr;

BSPointerHandle<Projectile>* Projectile::Launch(BSPointerHandle<Projectile>* apResult, LaunchData& apLaunchData) noexcept
{
    BSPointerHandle<Projectile>* result = TiltedPhoques::ThisCall(RealLaunch, apResult, apLaunchData);

    TP_ASSERT(result, "No projectile handle returned.");
    if (!result)
    {
        spdlog::error("No projectile handle returned.");
        return nullptr;
    }

    TESObjectREFR* pObject = TESObjectREFR::GetByHandle(result->handle.iBits);
    Projectile* pProjectile = Cast<Projectile>(pObject);

    TP_ASSERT(pProjectile, "No projectile found.");
    if (!pProjectile)
    {
        spdlog::error("No projectile found.");
        return nullptr;
    }

    pProjectile->fPower = apLaunchData.fPower;
    SpecialAttackService::OnFlight(pProjectile, result->handle.iBits);

    return result;
}

BSPointerHandle<Projectile>* TP_MAKE_THISCALL(HookLaunch, BSPointerHandle<Projectile>, Projectile::LaunchData& arData)
{
    // sync concentration spells through spell cast sync, the rest through projectile sync
    if (arData.pSpell)
    {
        if (auto* pSpell = Cast<SpellItem>(arData.pSpell))
        {
            if (pSpell->eCastingType == MagicSystem::CastingType::CONCENTRATION)
            {
                return TiltedPhoques::ThisCall(RealLaunch, apThis, arData);
            }
        }
    }

    if (arData.pShooter)
    {
        Actor* pActor = Cast<Actor>(arData.pShooter);
        if (pActor)
        {
            ActorExtension* pExtendedActor = pActor->GetExtension();
            if (pExtendedActor->IsRemote())
            {
                apThis->handle.iBits = 0;
                return apThis;
            }
        }
    }

    // From the saddle it would go wherever the horse looks
    if (arData.pFromAmmo && arData.pShooter)
    {
        const float cHeading = arData.fZAngle, cPitch = arData.fXAngle;
        const Actor* pRider = Cast<Actor>(arData.pShooter);
        if (pRider && RiderService::Aim(pRider, arData.Origin, arData.fZAngle, arData.fXAngle)) // before anybody hears of it
            spdlog::info("Riders: {:X} aims {:.2f} {:.2f}, the game had {:.2f} {:.2f}", pRider->formID, arData.fZAngle, arData.fXAngle, cHeading, cPitch);
    }

    // The dark bow shoots two arrows. The second one leaves right above the first, as it lay on the string, and goes the same way
    static thread_local const Projectile* s_pFirst = nullptr;
    TESForm* pDragon = nullptr;
    Actor* pArcher = !s_pFirst && arData.pFromAmmo && arData.pShooter ? Cast<Actor>(arData.pShooter) : nullptr;
    const bool cIsDouble = pArcher && SpecialAttackService::OnShot(pArcher, arData.pFromWeapon, arData.pFromAmmo, pDragon);
    if (pDragon)
        arData.pProjectileBase = pDragon;

    ProjectileLaunchedEvent Event{};
    Event.Origin = arData.Origin;
    if (arData.pProjectileBase)
        Event.ProjectileBaseID = arData.pProjectileBase->formID;
    if (arData.pShooter)
        Event.ShooterID = arData.pShooter->formID;
    if (arData.pFromWeapon)
        Event.WeaponID = arData.pFromWeapon->formID;
    if (arData.pFromAmmo)
        Event.AmmoID = arData.pFromAmmo->formID;
    Event.ZAngle = arData.fZAngle;
    Event.XAngle = arData.fXAngle;
    Event.YAngle = arData.fYAngle;
    if (arData.pParentCell)
        Event.ParentCellID = arData.pParentCell->formID;
    if (arData.pSpell)
        Event.SpellID = arData.pSpell->formID;
    Event.CastingSource = arData.eCastingSource;
    Event.UnkBool1 = arData.bUnkBool1;
    Event.Area = arData.iArea;
    Event.Power = arData.fPower;
    Event.Scale = arData.fScale;
    Event.AlwaysHit = arData.bAlwaysHit;
    Event.NoDamageOutsideCombat = arData.bNoDamageOutsideCombat;
    Event.AutoAim = arData.bAutoAim;
    Event.UnkBool2 = arData.bUnkBool2;
    Event.DeferInitialization = arData.bDeferInitialization;
    Event.ForceConeOfFire = arData.bForceConeOfFire;

    auto result = TiltedPhoques::ThisCall(RealLaunch, apThis, arData);

    TP_ASSERT(result, "No projectile handle returned.");

    TESObjectREFR* pObject = TESObjectREFR::GetByHandle(result->handle.iBits);
    Projectile* pProjectile = Cast<Projectile>(pObject);

    TP_ASSERT(pProjectile, "No projectile found.");

    // How long a player has drawn is used up by the first arrow, the game gave the second the least there is and it fell to the ground
    if (s_pFirst)
    {
        pProjectile->fPower = s_pFirst->fPower;
        pProjectile->fDamage = s_pFirst->fDamage;
        spdlog::info("Special attack: both arrows with strength {:.2f}, damage {:.1f}", pProjectile->fPower, pProjectile->fDamage);
    }
    Event.Power = pProjectile->fPower;
    SpecialAttackService::OnFlight(pProjectile, result->handle.iBits);

    World::Get().GetRunner().Trigger(Event);

    if (cIsDouble)
    {
        constexpr float kApart = 2.4f;
        const float cFlat = std::sin(arData.fXAngle) * kApart; // up from the arrow's own way, not from the ground
        arData.Origin.x += std::sin(arData.fZAngle) * cFlat;
        arData.Origin.y += std::cos(arData.fZAngle) * cFlat;
        arData.Origin.z += std::cos(arData.fXAngle) * kApart;
        s_pFirst = pProjectile;
        BSPointerHandle<Projectile> second{};
        HookLaunch(&second, arData);
        s_pFirst = nullptr;
    }

    return result;
}

// FlameProjectile and BeamProjectile, every frame: out of the hand, the way the caster looks. And the way somebody looks
using TUpdateStream = void(Projectile*, float);
using TAimHeading = float(Actor*);
static TUpdateStream* RealUpdateFlame = nullptr;
static TUpdateStream* RealUpdateBeam = nullptr;
static TAimHeading* RealAimHeading = nullptr;
static thread_local const Projectile* s_pStream = nullptr;

static void HookUpdateFlame(Projectile* apThis, float aDelta)
{
    s_pStream = apThis;
    RealUpdateFlame(apThis, aDelta);
    s_pStream = nullptr;
}

static void HookUpdateBeam(Projectile* apThis, float aDelta)
{
    s_pStream = apThis;
    RealUpdateBeam(apThis, aDelta);
    s_pStream = nullptr;
}

// Another player's copy holds its hand further to the side than the hand they see themselves, so from close up the stream went past whoever
// they aim at. If that's the player of this game, it goes from the hand to where they look at that distance
static float HookAimHeading(Actor* apThis)
{
    constexpr float kFarthest = 1500.f, kBody = 40.f, kLeast = 20.f;
    const float cHeading = RealAimHeading(apThis);
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!s_pStream || !pPlayer || !apThis->GetExtension()->IsRemotePlayer())
        return cHeading;
    const float cX = std::sin(cHeading), cY = std::cos(cHeading);
    const float cToX = pPlayer->position.x - apThis->position.x, cToY = pPlayer->position.y - apThis->position.y;
    const float cAhead = cToX * cX + cToY * cY, cBeside = cToX * cY - cToY * cX;
    if (cAhead < 0.f || cAhead > kFarthest || std::abs(cBeside) > kBody)
        return cHeading;
    const float cFromX = apThis->position.x + cX * cAhead - s_pStream->position.x, cFromY = apThis->position.y + cY * cAhead - s_pStream->position.y;
    if (cFromX * cX + cFromY * cY < kLeast)
        return cHeading;
    const float cAimed = std::atan2(cFromX, cFromY);
    return cAimed < 0.f ? cAimed + 6.2831853f : cAimed;
}
static TiltedPhoques::Initializer s_projectileHooks(
    []()
    {
        POINTER_SKYRIMSE(TLaunch, s_launch, 44108);

        RealLaunch = s_launch.Get();

        TP_HOOK(&RealLaunch, HookLaunch);
        POINTER_SKYRIMSE(TUpdateStream, s_updateFlame, 43894);
        POINTER_SKYRIMSE(TUpdateStream, s_updateBeam, 43749);
        POINTER_SKYRIMSE(TAimHeading, s_aimHeading, 37929);
        RealUpdateFlame = s_updateFlame.Get();
        RealUpdateBeam = s_updateBeam.Get();
        RealAimHeading = s_aimHeading.Get();
        TP_HOOK(&RealUpdateFlame, HookUpdateFlame);
        TP_HOOK(&RealUpdateBeam, HookUpdateBeam);
        TP_HOOK(&RealAimHeading, HookAimHeading);

        VersionDbPtr<uint8_t> hookLoc(34452);

        struct C : TiltedPhoques::CodeGenerator
        {
            C(uint8_t* apLoc)
            {
                // replicate
                mov(rbx, ptr[rsp + 0x50]);

                // nullptr check
                cmp(rbx, 0);
                jz("exit");
                // jump back
                jmp_S(apLoc + 0x379);

                L("exit");
                // return false; scratch space from the registers
                mov(al, 0);
                add(rsp, 0x138);
                pop(r15);
                pop(r14);
                pop(r13);
                pop(r12);
                pop(rdi);
                pop(rsi);
                pop(rbx);
                pop(rbp);
                ret();
            }
        } gen(hookLoc.Get());
        TiltedPhoques::Jump(hookLoc.Get() + 0x374, gen.getCode());
    });
