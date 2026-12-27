#pragma once

#include <cstdint>
#include <vector>

/**
 * The people and places a quest picks when it starts. A game that starts a quest because another one did is told their
 * picks first, and uses them instead of rolling the dice itself.
 */
namespace QuestPicks
{
struct Pick
{
    uint32_t AliasId{};
    uint32_t FormId{}; // in this game. The player stands for "whoever plays here"
};

// Counts for the next half minute, the start can come through later than the call
void Expect(uint32_t aQuestFormId, std::vector<Pick> aPicks) noexcept;
// It stopped: the next time it's about something else
void Forget(uint32_t aQuestFormId) noexcept;
} // namespace QuestPicks
