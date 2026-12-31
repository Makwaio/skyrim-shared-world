#pragma once

#include <string>
#include <vector>

/**
 * @brief What a player says or types to their own men, brought into the words BattleService::Obey knows. Everything on the command
 * wheel can be said the way it stands there: "Take point", "Town hall", "Recruit", with "group 2", "half of you" or "ten men" in front
 * of it or "with ten men" behind. Knows nothing of the game, so it can be tested without it.
 */
namespace SquadWords
{
// The same said in clauses of the form "<who> <what>". aMen lead by whoever says it, aFree of them without a job. Without men only
// taking somebody in is an order here, everything else stays as it was said
[[nodiscard]] std::string Rewrite(const std::string& acText, size_t aMen, size_t aFree) noexcept;
} // namespace SquadWords
