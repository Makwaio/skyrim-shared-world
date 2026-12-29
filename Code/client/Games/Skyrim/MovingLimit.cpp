#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/MovingLimit.h>

namespace
{
uint8_t* s_pNumber = nullptr;
uint32_t s_count = MovingLimit::kGame;

TiltedPhoques::Initializer s_movingLimit(
    []()
    {
        const VersionDbPtr<uint8_t> cFunction(MovingLimit::kFunction);
        uint8_t* pCode = cFunction.Get();
        const size_t cAt = pCode ? MovingLimit::FindNumber(pCode, MovingLimit::kSearched) : 0;
        if (cAt)
            s_pNumber = pCode + cAt;
        else
            spdlog::error("The number of characters that can move isn't where it should be, it stays at {}", MovingLimit::kGame);
    });
} // namespace

void MovingLimit::Set(const uint32_t aCount) noexcept
{
    const uint32_t cCount = Clamp(aCount);
    if (!s_pNumber || cCount == s_count)
        return;
    TiltedPhoques::Put<uint32_t>(s_pNumber, cCount);
    s_count = cCount;
    spdlog::info("Up to {} characters can move at the same time", cCount);
}
