#include "AIProcess.h"

bhkCharacterController* AIProcess::GetCharController() noexcept
{
    TP_THIS_FUNCTION(TGetCharController, bhkCharacterController*, AIProcess);
    POINTER_SKYRIMSE(TGetCharController, getCharController, 39856);
    return TiltedPhoques::ThisCall(getCharController, this);
}

void AIProcess::SetHeadTrackTarget(Actor* apOwner, const NiPoint3& acTarget) noexcept
{
    TP_THIS_FUNCTION(TSetHeadTrackTarget, void, AIProcess, Actor*, const NiPoint3&);
    POINTER_SKYRIMSE(TSetHeadTrackTarget, setHeadTrackTarget, 39887);
    TiltedPhoques::ThisCall(setHeadTrackTarget, this, apOwner, acTarget);
}

void AIProcess::KnockExplosion(Actor* apActor, const NiPoint3* aSourceLocation, float afMagnitude)
{
    TP_THIS_FUNCTION(TKnockExplosion, void, AIProcess, Actor*, const NiPoint3*, float);
    POINTER_SKYRIMSE(TKnockExplosion, knockExplosion, 39895);
    TiltedPhoques::ThisCall(knockExplosion, this, apActor, aSourceLocation, afMagnitude);
}

// An NPC's package looks up one of its settings on a worker thread, and that setting can be one that another thread is just
// making or throwing away: its memory is there, but it has no functions yet. The game calls into nothing then
// (0x45C19F, Salvius Farmhouse, 25/12). It already knows "there is no value", so take that way out.
static TiltedPhoques::Initializer s_packageDataHooks(
    []()
    {
        VersionDbPtr<uint8_t> evaluate(28181);

        struct C : TiltedPhoques::CodeGenerator
        {
            C(uint8_t* apLoc)
            {
                mov(r8, ptr[rbx]);
                test(r8, r8);
                jz("nothing");

                // what was there
                mov(ptr[rsp + 0x20], rcx);
                mov(rcx, rbx);
                mov(ptr[rsp + 0x28], rdx);
                lea(rdx, ptr[rsp + 0x20]);
                jmp_S(apLoc + 0x12F);

                L("nothing");
                jmp_S(apLoc + 0x136);
            }
        } gen(evaluate.Get());

        TiltedPhoques::Jump(evaluate.Get() + 0x11A, gen.getCode());
    });
