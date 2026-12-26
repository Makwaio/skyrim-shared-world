#pragma once

struct World;

// Some quest stages lock the player's controls, saving and waiting for a scene, and give them back when it's over.
// Quest stages also reach players who are somewhere else, where that scene never plays: they'd stay locked.
namespace SceneLocks
{
// A stage from another player or from the server is about to be set here (main thread)
void OnRemoteStage(World& aWorld) noexcept;
// Gives the controls back once the players of a scene aren't together any more (main thread)
void OnUpdate(World& aWorld) noexcept;
// The game doesn't save during such a scene. The shared world has to, or nobody can join (main thread)
void AllowSaving() noexcept;
// The world just loaded is a save of whoever kept it, with the vision they were in. This player isn't in it (main thread)
void OnWorldLoaded() noexcept;
} // namespace SceneLocks