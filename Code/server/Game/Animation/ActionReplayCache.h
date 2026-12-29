#pragma once

#include <Structs/ActionEvent.h>
#include <Structs/ActionReplayChain.h>
#include <optional>

//
// Note: the _best_ solution to the 'proper animation state' problem is to implement animation graphs serialization,
// and then send the graphs over the network. But since that is a pretty hard reverse engineering task,
// let's do simple action replays until better days.
//

class ActionReplayCache
{
public:
    ActionReplayCache() = default;
    ~ActionReplayCache() = default;

    static constexpr uint32_t kReplayCacheMaxSize = 32;

    ActionReplayChain FormRefinedReplayChain() noexcept;

    /// Appends actions to the replay cache
    void AppendAll(const Vector<ActionEvent>& acActions) noexcept;

    const Vector<ActionEvent>& GetActions() const noexcept { return m_actions; };

    void Clear() noexcept;

    // How somebody sits or lies, from the moment they sat down until they get up
    bool HasPose() const noexcept { return m_pose.has_value(); }
    void ForgetPose() noexcept { m_pose.reset(); }

private:
    void FollowPose(const ActionEvent& acAction) noexcept;
    // Returns true if clients should reset the animation graph of the Actor before replaying
    bool RefineReplayCache() noexcept;
    static bool IsExitAction(const ActionEvent& acAction) noexcept;
    static bool ShouldIgnoreAction(const ActionEvent& acAction) noexcept;
    static std::optional<std::string_view> FindInstantCounterpartForAction(std::string_view aAction) noexcept;

    Vector<ActionEvent> m_actions{};
    std::optional<ActionEvent> m_pose{};
};
