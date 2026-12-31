#pragma once

struct Actor;
struct World;
struct TransportService;

// Somebody to try every move on (31/12/2026: "spawn in front of me an enemy that I can test attacks on, they'll be invulnerable but still
// able to perform grabs/knockdowns"). A key calls them, the same key sends them away. They lose health down to their last point, so everything that needs
// somebody weak works too, never die, and are fresh again a while after the last blow. Never saved, on nobody's side, gone with their player.
namespace TrainingPartner
{
// On any thread, in every player's game, whoever called them
[[nodiscard]] bool IsOne(const Actor* apActor) noexcept;
// Every frame, on the game's own thread
void Update(World& aWorld, TransportService& aTransport) noexcept;
// Calls or sends away, as the key does
void Press() noexcept;
[[nodiscard]] const char* Report() noexcept;
} // namespace TrainingPartner
