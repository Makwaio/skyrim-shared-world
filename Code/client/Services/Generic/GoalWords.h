#pragma once

#include <Messages/NotifyBattle.h>

#include <string>

// What the player is to do where a commander sends them, for the map and the compass

inline std::string GoalWords(const NotifyBattle::Goal& acGoal) noexcept
{
    using Goal = NotifyBattle::Goal;
    const std::string cPlace = acGoal.Place.c_str();
    switch (acGoal.Is)
    {
    case Goal::kAttack: return "Attack " + cPlace;
    case Goal::kDefend: return "Defend " + cPlace;
    case Goal::kReinforce: return "Bring your men to " + cPlace;
    case Goal::kPatrol: return "Patrol to " + cPlace;
    case Goal::kMeet: return "Your " + (acGoal.Men > 1 ? std::to_string(acGoal.Men) + " men wait here" : std::string("men wait here"));
    case Goal::kHelp: return "Come to " + cPlace;
    case Goal::kStay: return "Catch up with " + cPlace;
    default: return "Hold " + cPlace;
    }
}

inline std::string GoalSource(const NotifyBattle::Goal& acGoal) noexcept
{
    const std::string cBy = acGoal.By.c_str();
    return cBy == "you" ? std::string("your own order") : "ordered by " + cBy;
}
