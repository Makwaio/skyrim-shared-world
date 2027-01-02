#pragma once

#include <Events/PacketEvent.h>
#include <Services/CartCall.h>
#include <Structs/BattleRoad.h>
#include <Services/Shackles.h>
#include <Structs/GameId.h>

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct World;
struct Player;
struct UpdateEvent;
struct CharacterRemoveEvent;
struct PlayerLeaveEvent;
struct RequestShackle;

/**
 * @brief Bound hands and prisoner carts, as players see them. Players tie people who stand with their back to them, lead them
 * around and put them into carts, the war does the same with its captives. Shackles has the rules.
 *
 * Whoever sends a cart (the war) says once a second how far it is with ShowCart. Where it stands, who drives and who sits
 * where is done here, and every game makes the picture by itself from the same numbers.
 */
struct ShackleService
{
    struct Holder
    {
        entt::entity Player{entt::null}; // null: a side's own men
        uint8_t Side{Shackles::kNoSide};
    };
    struct Cart
    {
        uint32_t Id{}; // never 0
        size_t From{}, To{};
        bool IsAround{};
        double Way{};
        float Speed{}; // 0: it stands, people can get in and out
        uint8_t Side{};
        uint32_t DriverBase{}; // who drives, in the war's plugin. 0: one of the game's own people
        bool IsForPlayers{};   // no driver of its own: a player takes the reins, and the way is kept here
    };

    ShackleService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~ShackleService() noexcept = default;

    TP_NOCOPYMOVE(ShackleService);

    // ---- People. Children and whoever a quest needs have to be sorted out before Bind, a player's own game does that for them
    // NPCs who sit in a jail that a guard walked them to: who, and the city (BattleGround::All)
    [[nodiscard]] std::vector<std::pair<GameId, size_t>> JailedPeople() const noexcept;
    [[nodiscard]] std::optional<Holder> HolderOf(entt::entity aWho) const noexcept;
    bool Bind(entt::entity aWho, entt::entity aBy, uint8_t aSide) noexcept; // aBy null: a side's own men
    bool Untie(entt::entity aWho, entt::entity aBy = entt::null) noexcept;
    // The player's body that cut that one loose, 0 when it was nobody's. Told once
    [[nodiscard]] uint32_t TakeCutBy(uint32_t aWho) noexcept
    {
        const auto it = m_cutBy.find(aWho);
        const uint32_t cBy = it == m_cutBy.end() ? 0 : it->second;
        if (cBy)
            m_cutBy.erase(it);
        return cBy;
    }
    bool Kneel(entt::entity aWho) noexcept; // whom a side's own men have
    bool Pass(entt::entity aWho, entt::entity aBy, uint8_t aSide) noexcept; // somebody else has them now, sold for example
    // True: they are left alone, whoever asked moves them until it's false again
    bool Hand(entt::entity aWho, bool aIsYours) noexcept;

    // ---- Players who are arrested by somebody who isn't one
    // Whether this player just gave up, and then whether anybody of the game may spare them: under 30% of their health
    [[nodiscard]] std::optional<bool> Pleads(entt::entity aPlayer) const noexcept;
    // That one ties them up and brings them to a cart of their side, which is called when there is none. From there PrisonService
    // has them. Null when it's done, or why not
    // aHasToPlead false: a guard arrests them for what they did (IsAskedAgain in the client), then neither their health nor their words matter
    const char* Arrest(entt::entity aPlayer, entt::entity aBy, uint8_t aSide, bool aHasToPlead = true) noexcept;
    [[nodiscard]] static bool IsOn() noexcept;
    // A guard who has arrested somebody walks them to the jail of that city (0 to 8, the order of BattleGround::All). False: nobody
    // holds them, or no such city. JailedEvent when they're in: a player is locked up as ever, an NPC lies on a bed for aDays game days
    bool MarchToJail(entt::entity aWho, size_t aCity, uint32_t aDays = 1) noexcept;
    // Somebody bound whom nobody walks anywhere is put into that city's jail for so many game days, as at the end of a march
    void SendToJail(entt::entity aWho, size_t aCity, uint32_t aDays) noexcept;
    // Everything that holds a player is cut: their sentence is over, or somebody let them go
    void Loose(entt::entity aWho) noexcept;
    // A prisoner is walked to their work and back: aGuard leads them on the rope to aTo. Over when IsEscorted says no
    bool Escort(entt::entity aWho, entt::entity aGuard, uint8_t aSide, const glm::vec3& aTo) noexcept;
    [[nodiscard]] bool IsEscorted(entt::entity aWho) const noexcept;
    [[nodiscard]] static glm::vec3 DoorOf(size_t aCity, const glm::vec3& aNear) noexcept; // of that city's jail
    bool Follow(entt::entity aWho, entt::entity aHolder) noexcept; // bound, and comes along with who has the rope
    // Somebody who goes to jail goes on foot: this guard ties their hands and walks them to the closest one. False: it can't be done here
    bool LeadOff(entt::entity aWho, entt::entity aGuard, uint32_t aDays = 1) noexcept;
    // How many are bound around whoever holds the rope and in no cart yet
    [[nodiscard]] uint32_t BoundBy(entt::entity aHolder) const noexcept;

    // ---- A cart that comes to a place, waits there, takes whoever is put into it and drives home. CartArrivedEvent when it's there
    struct Trip
    {
        uint32_t Id{};
        uint8_t Side{};
        CartCall Is;
        uint32_t Seats{PrisonerCart::kPrisoners};
        double Health{1.};  // of the carriage, enemies around it take it down
        bool IsBroken{};    // it stands where it is
        bool IsWagon{};     // the war's carriage: where it ends up it stays, to be sent again
        size_t Dest{BattleRoad::kPlaces}; // the city whose jail house somebody chose for it
    };
    // A carriage that waited in aFrom drives to the jail house of aTo
    std::optional<uint32_t> SendCarriageTo(uint8_t aSide, size_t aFrom, size_t aTo) noexcept;
    // One on the road gets another city. Whoever is in it goes there
    bool Redirect(uint32_t aId, uint8_t aSide, size_t aTo) noexcept;
    // Where that cart stands or drives
    [[nodiscard]] std::optional<glm::vec3> TripAt(uint32_t aId) const noexcept;
    // So much of it is gone. True when that was the end of it
    bool Damage(uint32_t aId, double aPart) noexcept;
    // Who fights whom although nobody has ordered it: a carriage's guards go for those who got off it
    void SetHunts(std::map<uint32_t, uint32_t> aHunts) noexcept { m_hunts = std::move(aHunts); }
    // aDelay in seconds: the bird has to get there first. The number of the cart, or nothing when the side has no place or no road goes there
    std::optional<uint32_t> SendCart(uint8_t aSide, float aX, float aY, double aDelay = 0.) noexcept;
    // A carriage that was made in aCity: it drives the whole road from there. aLength: how far, in units
    std::optional<uint32_t> SendCarriage(uint8_t aSide, size_t aCity, float aX, float aY) noexcept;
    void SendHome(uint32_t aId) noexcept; // doesn't wait any longer
    [[nodiscard]] const std::map<uint32_t, Trip>& GetTrips() const noexcept { return m_trips; }

    // ---- Carts
    void ShowCart(const Cart& acCart) noexcept; // new, or further on its way
    void RemoveCart(uint32_t aId) noexcept;     // whoever sat in it stands there, still bound
    // Of somebody bound, whoever holds them. The seat, or nothing when the cart is full, unknown or too far away
    std::optional<uint8_t> PutIn(entt::entity aWho, uint32_t aCart, float aReach = 900.f) noexcept;
    void EmptyCart(uint32_t aId) noexcept;
    [[nodiscard]] std::vector<entt::entity> InCart(uint32_t aId) const noexcept;
    // How far it is now. Only different from what ShowCart said when a player drives
    [[nodiscard]] std::optional<double> WayOf(uint32_t aId) const noexcept;

    // The server window's /shackle
    void Command(const std::string& acLine) noexcept;

    // Thieves who creep to where the war sends them, by their body's number. Sent along with those who walk a captive
    void SetThiefWalks(std::map<uint32_t, glm::vec3> aWalks, std::map<uint32_t, uint32_t> aMarks) noexcept
    {
        m_thiefWalks = std::move(aWalks);
        m_thiefMarks = std::move(aMarks); // whom each goes for, see TakedownService
    }

  private:
    std::map<uint32_t, glm::vec3> m_thiefWalks;
    std::map<uint32_t, uint32_t> m_thiefMarks;
    std::map<uint32_t, uint32_t> m_hunts; // by the guard
    using Clock = std::chrono::steady_clock;

    struct Shown
    {
        Cart What{};
        std::array<uint32_t, PrisonerCart::kSeats> Guests{};
        uint32_t DriverId{}, HorseId{};
        Clock::time_point AskedDriver{}, AskedHorse{};
        bool HasStopped{}, IsTest{};
    };

    void OnUpdate(const UpdateEvent&) noexcept;
    void OnRequest(const PacketEvent<RequestShackle>& acMessage) noexcept;
    void OnRemove(const CharacterRemoveEvent& acEvent) noexcept;
    void OnLeave(const PlayerLeaveEvent& acEvent) noexcept;

    void Tie(Player& aPlayer, uint32_t aMe, const RequestShackle& acMessage) noexcept;
    void WatchCrew(Shown& aShown) noexcept;
    void WatchDead() noexcept;
    void WatchTrips(double aSeconds) noexcept;
    void WatchArrests(double aSeconds) noexcept;
    void WatchMarches(double aSeconds) noexcept;
    void Jail(uint32_t aWho, size_t aCity, uint32_t aDays) noexcept;
    void Finish() noexcept; // tells the others about bonds that ended
    void Tell(bool aIsAll) noexcept;
    [[nodiscard]] std::array<bool, PrisonerCart::kSeats> TakenIn(const Shown& acShown) const noexcept;
    [[nodiscard]] std::optional<PrisonerCart::Pose> PoseOf(const Cart& acCart) const noexcept;
    [[nodiscard]] glm::vec3 GetPlace(uint32_t aWho) const noexcept;
    [[nodiscard]] bool IsUnderTheSky(uint32_t aWho) const noexcept;
    [[nodiscard]] float AwayFrom(uint32_t aWho, const Cart& acCart) const noexcept;
    [[nodiscard]] GameId IdOf(const char* acpPlugin, uint32_t aId) const noexcept;
    void Say(Player& aPlayer, const char* acpText) const noexcept;

    World& m_world;
    Shackles m_shackles;
    std::map<uint32_t, uint32_t> m_cutBy;
    std::map<uint32_t, Shown> m_carts;
    std::map<uint32_t, Clock::time_point> m_gaveUp; // players who'd let somebody tie them, by the id of their body
    struct Taken
    {
        uint32_t By{};
        uint8_t Side{};
        double Since{};
        bool HasCalled{}, HasNoRoad{};
    };
    struct Rider // the one who arrested a player rides home with them and takes them in
    {
        uint32_t Guard{}, Who{};
    };
    std::vector<std::pair<uint32_t, Rider>> m_escorting; // by trip
    void Seat(uint32_t aTrip, uint32_t aGuard, uint32_t aWho) noexcept;
    bool TurnFor(Trip& aTrip) noexcept; // onto a road to Dest from where it is
    std::map<uint32_t, Trip> m_trips;
    std::map<uint32_t, Taken> m_arrests;      // by the player
    std::map<uint32_t, glm::vec3> m_walks;     // whoever leads one of them, and where to
    struct March
    {
        uint32_t Guard{};
        size_t City{};
        uint32_t Days{};
        double Since{}, Most{}; // seconds. After Most they're in, whatever was in the way
        glm::vec3 Door{};
        bool IsEscort{}; // to work and back, nobody is locked up at the end
    };
    struct Jailed // an NPC, on a bed or just let out
    {
        size_t City{};
        uint32_t Bed{};
        double Until{};   // days of the world
        double Out{};     // seconds since they were let out, 0: still in
        glm::vec3 Door{};
    };
    std::map<uint32_t, March> m_marches; // by the prisoner
    std::map<uint32_t, Jailed> m_jailed;
    std::map<uint32_t, double> m_loose; // NPCs a broken march left bound in the street, seconds
    uint32_t m_beds{};
    uint32_t m_lastTrip{};
    Clock::time_point m_last{}, m_nextSecond{}, m_nextAll{}, m_lastSecond{};

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_requestConnection;
    entt::scoped_connection m_removeConnection;
    entt::scoped_connection m_leaveConnection;
};
