#include "ActionReplayCache.h"
#include <Game/Animation/AnimationEventLists.h>
#include <optional>

static uint32_t SeatOf(const ActionEvent& acAction) noexcept
{
    return acAction.State1 >> 14 & 0xF; // 1 wants to sit, 2 on the way, 3 sits, 4 gets up, 5 to 8 the same for beds
}

static bool IsDoneOnly(const ActionEvent& acAction) noexcept
{
    const std::string_view cName(acAction.EventName.c_str());
    return cName == "IdleStop" || cName == "IdleStopInstant"; // with eating or drinking. They still sit
}

void ActionReplayCache::FollowPose(const ActionEvent& acAction) noexcept
{
    const uint32_t cSeat = SeatOf(acAction);
    if (cSeat == 0 || cSeat == 4 || cSeat >= 8)
    {
        m_pose.reset();
        return;
    }
    if (acAction.EventName.empty() || IsDoneOnly(acAction))
        return;
    if (IsExitAction(acAction))
    {
        m_pose.reset();
        return;
    }
    const std::string cName(acAction.EventName.c_str());
    std::string pose;
    if (cName.ends_with("EnterInstant"))
        pose = cName;
    else if (const auto cInstant = FindInstantCounterpartForAction(cName))
        pose = std::string(*cInstant);
    else if (!m_pose && cSeat == 3 && (cName.starts_with("Chair") || cName.starts_with("IdleChair") || cName.starts_with("idleChair"))) // eats or drinks on a chair, nobody said how they got there
        pose = cName.find("CHILD") != std::string::npos ? "IdleChairCHILDEnterInstant" : "IdleChairEnterInstant";
    if (pose.empty())
        return;
    // It's said twice, the second time without the idle that belongs to it
    if (m_pose && !acAction.IdleId && m_pose->EventName == String(pose.c_str()))
        return;
    m_pose = acAction;
    if (pose != cName)
    {
        m_pose->EventName = String(pose.c_str());
        m_pose->TargetEventName = String(pose.c_str());
        m_pose->ActionId = 0;
        m_pose->IdleId = 0;
    }
    m_pose->State1 = (acAction.State1 & ~(0xFu << 14)) | (cSeat < 5 ? 3u : 7u) << 14;
}

ActionReplayChain ActionReplayCache::FormRefinedReplayChain() noexcept
{
    if (m_pose)
    {
        // Sits down at once, and goes on with what they're doing there
        constexpr size_t kMost = 2;
        size_t from = m_actions.size();
        while (from > 0 && m_actions.size() - from < kMost)
        {
            const ActionEvent& cAction = m_actions[from - 1];
            const std::string_view cName(cAction.EventName.c_str());
            if (SeatOf(cAction) != SeatOf(*m_pose) || IsExitAction(cAction) || cName.ends_with("EnterInstant") || FindInstantCounterpartForAction(cName))
                break;
            --from;
        }
        ActionReplayChain chain;
        chain.ResetAnimationGraph = true;
        chain.Actions.push_back(*m_pose);
        for (; from < m_actions.size(); ++from)
            chain.Actions.push_back(m_actions[from]);
        return chain;
    }
    const bool shouldResetAnimGraph = RefineReplayCache();

    ActionReplayChain chain;
    chain.ResetAnimationGraph = shouldResetAnimGraph;
    chain.Actions = (shouldResetAnimGraph && !m_actions.empty())
        ? Vector<ActionEvent>{m_actions.begin() + 1, m_actions.end()} // Drop the exit action
        : m_actions;

    return chain;
}

void ActionReplayCache::AppendAll(const Vector<ActionEvent>& acActions) noexcept
{
    for (const auto& action : acActions)
    {
        FollowPose(action);
        if (ShouldIgnoreAction(action))
            continue;
        m_actions.push_back(action);
    }

    if (m_actions.size() > kReplayCacheMaxSize)
        m_actions.erase(m_actions.begin(), m_actions.end() - kReplayCacheMaxSize);
}

bool ActionReplayCache::RefineReplayCache() noexcept
{
    int32_t dropAllUpToIndex = -1;

    for (int32_t i = m_actions.size() - 1; i >= 0; --i)
    {
        ActionEvent& action = m_actions[i];

        // Instant counterparts of actions are highly preferred for animation replay
        if (auto instantAnimName = FindInstantCounterpartForAction(action.EventName))
        {
            action.EventName = String{*instantAnimName};
            action.TargetEventName = String{*instantAnimName};
            action.ActionId = 0;
            action.IdleId = 0;
        }

        if (IsExitAction(action))
        {
            // An "exit" action is found, meaning the actor has likely returned to its root/normal
            // state, and the clients should reset the animation state before running replay
            dropAllUpToIndex = i;
            break;
        }
    }

    if (dropAllUpToIndex == -1)
        return false;

    m_actions.erase(m_actions.begin(), m_actions.begin() + dropAllUpToIndex);
    return true;
}

bool ActionReplayCache::IsExitAction(const ActionEvent& acAction) noexcept
{
    if (AnimationEventLists::kExitSpecial.contains(acAction.EventName))
        return true;

    // Not found in special exit actions, let's check the suffix
    const String& originalName = acAction.EventName;
    String lowercaseName{acAction.EventName};
    std::transform(originalName.begin(), originalName.end(), lowercaseName.begin(),
                   [](unsigned char c) { return std::tolower(c); });

    return lowercaseName.starts_with("idle") &&
           (lowercaseName.ends_with("exit") || lowercaseName.ends_with("exitstart"));
}

bool ActionReplayCache::ShouldIgnoreAction(const ActionEvent& acAction) noexcept
{
    return AnimationEventLists::kIgnore.contains(acAction.EventName);
}

std::optional<std::string_view> ActionReplayCache::FindInstantCounterpartForAction(std::string_view aAction) noexcept
{
    auto it = AnimationEventLists::kIdleToInstant.find(aAction);
    if (it == AnimationEventLists::kIdleToInstant.end())
        return std::nullopt;

    auto& [_, instantAnimationName] = *it;
    if (!instantAnimationName.empty())
    {
        return {instantAnimationName};
    }
    return std::nullopt;
}

void ActionReplayCache::Clear() noexcept
{
    m_actions.clear();
    m_pose.reset();
}
