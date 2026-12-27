#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/HandleCounts.h>

namespace
{
bool Apply(const uint32_t aId, HandleCounts::Change (*apFind)(const uint8_t*, size_t) noexcept) noexcept
{
    const VersionDbPtr<uint8_t> cFunction(aId);
    uint8_t* pCode = cFunction.Get();
    if (!pCode)
        return false;
    const HandleCounts::Change cChange = apFind(pCode, HandleCounts::kLongest);
    for (size_t i = 0; i < cChange.Size; ++i)
        TiltedPhoques::Put<uint8_t>(pCode + cChange.At + i, cChange.Bytes[i]);
    return cChange.Size != 0;
}

TiltedPhoques::Initializer s_handleCounts(
    []()
    {
        size_t done = 0;
        for (const uint32_t cId : HandleCounts::kTaken)
            done += Apply(cId, &HandleCounts::FindTaken);
        for (const uint32_t cId : HandleCounts::kGiven)
            done += Apply(cId, &HandleCounts::FindGiven);
        constexpr size_t cAll = std::size(HandleCounts::kTaken) + std::size(HandleCounts::kGiven);
        if (done == cAll)
            spdlog::info("Counting who still needs somebody: {} places made safe", done);
        else
            spdlog::error("Counting who still needs somebody: only {} of {} places fit this game version", done, cAll);
    });
} // namespace
