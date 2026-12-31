#include <TiltedOnlinePCH.h>

// Somebody has done what they were told in between and goes back to what they were at before (AIProcess, id 39187). That can be nothing at
// all: the package is gone meanwhile, as when everybody of a battle is sent home at one blow. The game asks for it a few lines further on and
// then looks for something new to do, but before that it counts the steps of a package that isn't there (0x6EAD20, 30/12/2026 23:52).
// Without a package there are no steps to compare with, the same as for a package that has none (-1).
namespace
{
TiltedPhoques::Initializer s_endOfPackage(
    []()
    {
        const VersionDbPtr<uint8_t> cFrom(39187);
        constexpr uint32_t kAt = 0xCC;
        // mov rcx, [rdi+20]; mov ecx, [rcx+D8]; cmp ecx, -1; je +0B
        constexpr uint8_t cExpected[] = {0x48, 0x8B, 0x4F, 0x20, 0x8B, 0x89, 0xD8, 0x00, 0x00, 0x00, 0x83, 0xF9, 0xFF, 0x74, 0x0B};
        if (!cFrom.Get() || std::memcmp(cFrom.Get() + kAt, cExpected, sizeof(cExpected)) != 0)
        {
            spdlog::error("End of a package: it isn't where it should be, left alone");
            return;
        }

        struct C : TiltedPhoques::CodeGenerator
        {
            C(uint8_t* apAt)
            {
                mov(rcx, ptr[rdi + 0x20]);
                test(rcx, rcx);
                jz("none");
                mov(ecx, dword[rcx + 0xD8]);
                jmp_S(apAt + 10);

                L("none");
                jmp_S(apAt + 26);
            }
        } gen(cFrom.Get() + kAt);

        TiltedPhoques::Jump(cFrom.Get() + kAt, gen.getCode());
        for (uint32_t i = 5; i < 10; ++i)
            TiltedPhoques::Put<uint8_t>(cFrom.Get() + kAt + i, 0xCC); // nobody comes by here any more
        spdlog::info("End of a package: somebody may have nothing to go back to");
    });
} // namespace
