#pragma once

#include <Structs/GoreCuts.h>

#include <NetImmerse/NiPointer.h>

#include <array>
#include <chrono>
#include <list>
#include <memory>
#include <vector>

struct Actor;
struct NiAVObject;
struct NiNode;
struct TESObjectCELL;

/**
 * @brief Bodies that lost something, and what they lost.
 *
 * The part that comes off is a copy of the person as they are at that moment, with their face and their armor, where everything
 * but that part is shrunk to a point. It isn't an actor and not even an object of the game: it falls and rolls by a few points
 * and sticks of its own, here in this game only, and is gone after a while. On the body the same part shrinks to a point.
 *
 * Everything here runs on the main thread, Draw right before a picture is drawn.
 */
struct GorePieces
{
    using Clock = std::chrono::steady_clock;
    using Vec = glm::vec3;

    // As the game has it, a row after the other
    struct Turn
    {
        Vec Row[3]{{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};

        Vec operator*(const Vec& acV) const noexcept;
        Turn operator*(const Turn& acOther) const noexcept;
        Turn Back() const noexcept;
    };
    // Where a node is, in the world or on its parent
    struct Placed
    {
        Turn Rot;
        Vec At{0.f};
        float Scale{1.f};
    };

    // What is inside: skeletons are bones all through, the long dead have dried up
    enum class Flesh : uint8_t
    {
        kBleeds,
        kDry,
        kNone
    };

    GorePieces() noexcept = default;
    ~GorePieces() noexcept = default;
    TP_NOCOPYMOVE(GorePieces);

    [[nodiscard]] static Flesh FleshOf(const Actor* apActor) noexcept;
    // Which parts this body can lose at all, by its bones. None of a ghost
    [[nodiscard]] static uint16_t PartsOf(Actor* apActor) noexcept;
    // aPush: how fast the part flies, in units a second. Without a piece the part is only gone, for bodies that were cut earlier.
    // False if the body isn't drawn right now
    bool Cut(Actor* apActor, uint8_t aPart, const Vec& acPush, uint32_t aSeed, bool aHasPiece) noexcept;
    // In one piece again
    [[nodiscard]] bool IsHeadOff(uint32_t aFormId) const noexcept;
    void Mend(uint32_t aFormId) noexcept;
    [[nodiscard]] bool Bleeds(uint32_t aFormId) const noexcept;  // a cut body with blood in it
    [[nodiscard]] static const char* WoundOn(uint8_t aPart) noexcept; // the bone of the body the wound is on
    [[nodiscard]] bool IsKnown(uint32_t aFormId) const noexcept;

    void Draw() noexcept;
    void Clear() noexcept;
    void Report() const noexcept;

private:
    struct Point
    {
        Vec At, Before, Speed, Normal;
        float Radius;
        bool Touches;
    };
    struct Stick
    {
        uint8_t A, B;
        float Length;
        bool IsLeast; // not nearer than that, further is fine
    };
    struct Bone
    {
        NiAVObject* pNode;   // held by the root of the piece
        uint8_t From, To;    // it points from one to the other
        uint8_t Side;        // and turns with this one, kNoSide if with none
        Vec Pointed;         // where it pointed
        Turn First, Now;     // from the three points to the node, and the node now
        Vec Offset;          // from the first point to the node, as the node sees it
        float Scale;
        bool IsRoot;         // the one the part begins with
    };
    // Fingers, toes and the like aren't nodes on most people, only places the skin knows. On a piece they stay as they were on this node
    struct Small
    {
        NiAVObject* pNode;
        Placed OnNode;
    };
    struct Piece
    {
        NiPointer<NiNode> Root{};
        std::vector<Small> Smalls;
        std::shared_ptr<std::vector<Placed>> Places; // of those, in the world. The skin of the copy points in here
        std::vector<Point> Points;
        std::vector<Stick> Sticks;
        std::vector<Bone> Bones;
        const void* pWorld{};
        uint32_t ActorId{};
        uint8_t Part{};
        Clock::time_point Born, StillSince;
        bool Sleeps{};
        float Rolled{}; // so many seconds on the ground
    };
    struct Body
    {
        uint32_t ActorId;
        uint16_t Parts;
        NiNode* pRoot;       // as it was drawn last, only to compare
        Clock::time_point NextLook, QuietAt;
        std::vector<NiPointer<NiAVObject>> Wounds;
        Flesh Made;
        std::vector<const NiAVObject*> Hidden; // hair of a head that's gone, only to compare
    };
    // Blood that still comes out somewhere
    struct Spring
    {
        uint32_t ActorId;    // of a body, or 0 for a piece
        const NiNode* pPiece;
        uint8_t Part;
        Clock::time_point Next;
        int32_t Left;
    };

    // Blood that runs out onto the ground under a cut body
    struct Pool
    {
        std::vector<NiPointer<NiAVObject>> Model; // none until it lies there, a NiPointer alone can't be moved around
        uint32_t ActorId;
        uint8_t Part;
        float Wide;              // how wide it gets, of the model's own size
        Clock::time_point After; // not before, the body is still falling
        Clock::time_point Since; // the wound lies still since then, or the pool began to spread then
        Vec Lay{0.f};            // where the wound was then
    };

    void Splat(const Piece& acPiece, Clock::time_point aNow) noexcept; // a small one under a part that has come to lie
    void Pour(uint32_t aFormId, uint8_t aPart) noexcept;
    void Spread(Clock::time_point aNow, const Vec& acPlayer) noexcept;
    static void Dry(Pool& aPool) noexcept;
    bool Copy(Actor* apActor, uint8_t aPart, const Vec& acPush, uint32_t aSeed) noexcept;
    bool Shrink(Body& aBody, Actor* apActor, uint8_t aPart) noexcept;
    void Dress(Body& aBody, Actor* apActor, uint8_t aPart) noexcept;
    static void Bones(Piece& aPiece, NiNode* apBody, uint8_t aPart) noexcept;
    static void Step(Piece& aPiece, float aSeconds) noexcept;
    static void Pose(Piece& aPiece) noexcept;
    static void Bind(Piece& aPiece, NiNode* apBody) noexcept;
    void Kick(Piece& aPiece) const noexcept;
    void Bleed() noexcept;
    static void Remove(Piece& aPiece) noexcept;

    std::list<Piece> m_pieces; // a NiPointer can't be moved around in a vector without a reference getting lost
    std::vector<Body> m_bodies;
    std::vector<Spring> m_springs;
    std::vector<Pool> m_pools;
    Clock::time_point m_lastDraw{};
    uint32_t m_again{}; // how often the game gave a part its size back
};
