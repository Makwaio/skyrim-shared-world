#pragma once

#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <Services/NpcShows.h>
#include <Structs/Inventory.h>
#include <Structs/MeleeTurns.h>

struct World;
struct TransportService;
struct ImguiService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyNpcTalk;
struct NotifyNpcVoice;
struct NotifyNpcsAway;
struct NotifyJoint;
struct HitEvent;
struct InventoryChangeEvent;
struct Actor;
struct TESObjectREFR;
struct SmokeKind;

/**
 * @brief What a player types while standing in front of an NPC goes to that NPC too, and what it answers shows as a
 * subtitle for everyone nearby.
 */
struct NpcTalkService
{
    NpcTalkService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport, ImguiService& aImgui) noexcept;
    ~NpcTalkService() noexcept = default;

    TP_NOCOPYMOVE(NpcTalkService);

    // On the main thread. True when there was someone to hear it.
    bool Say(const std::string& acText, uint32_t aTo = 0) noexcept;
    // For the open microphone: who is right in front of the player's eyes, and whom they were talking with
    struct Ahead
    {
        uint32_t Look{}, Talk{};
        float Far{}, Since{999.f}; // units, and seconds since the last word of either
        bool IsInFront{}, HasAsked{};
        std::string LookName, TalkName;
    };
    [[nodiscard]] Ahead WhoIsAhead() const noexcept;
    // For tests: sends someone to a reference, 0 by path, 1 by keeping an offset, 2 lets them go again
    // Straight after somebody on horseback, to be repeated a few times a second. See RiderService
    static void RideTo(Actor* apRider, Actor* apTarget) noexcept;
    // To a place not far from the target. False: there's no way, so it goes straight ahead
    static bool RideTo(Actor* apRider, Actor* apTarget, const NiPoint3& acPlace) noexcept;
    static void StopRiding(Actor* apRider) noexcept;
    // The same for whoever walks, see ShackleService: to the right of somebody and ahead of them, or to a place
    static void WalkBehind(Actor* apActor, Actor* apTarget, float aRight, float aAhead) noexcept;
    static void SendWalking(Actor* apActor, Actor* apNear, float aX, float aY, float aZ, bool aRuns = false) noexcept;
    static void WalkAlone(Actor* apActor) noexcept;
    static void Creep(Actor* apActor) noexcept; // down on their toes, unless they're fighting
    [[nodiscard]] static bool IsSomebody(const Actor* apActor) noexcept; // and no animal
    [[nodiscard]] static bool IsNeeded(uint32_t aFormId) noexcept;       // by a quest somebody is on
    void TestWalk(uint32_t aFormId, uint32_t aTargetId, int aHow, float aSpeed) noexcept;
    // Busy with a player who has a weapon out: their round waits. And whoever waits for that player's last word, E says sorry
    [[nodiscard]] static bool IsWithSteel(uint32_t aFormId) noexcept;
    [[nodiscard]] bool IsStandingStill(uint32_t aFormId) const noexcept; // can't get at anyone (NpcTurns.inl)
    [[nodiscard]] static bool IsSteered(uint32_t aFormId) noexcept; // somebody walks them by hand right now: a talk, a plan, a lead
    [[nodiscard]] static bool HearsLastWord(uint32_t aFormId) noexcept;
    void OnLastWord(uint32_t aFormId) noexcept;
    // For tests: how somebody lies, sits or stands, after trying one way to get them up
    void TestBody(uint32_t aFormId, const std::string& acWhat) noexcept;
    // Names worth knowing for whoever writes out what the player says
    [[nodiscard]] std::string NamesAround() const noexcept;
    // The player has begun to speak and holds the key: whoever it's meant for turns to them
    void Listen() noexcept;
    // This player smokes something: someone nearby may have an opinion
    void OnSmoked(const std::string& acEvent) noexcept;
    // With a lit joint in the player's mouth: another puff, or to whoever is in front of them
    void Puff() noexcept;
    void PassJoint() noexcept;
    // This player picks something up
    void OnTaking(TESObjectREFR* apObject) noexcept;
    // With their fists, because both of them want it
    [[nodiscard]] bool IsInFistfight(uint32_t aFormId) const noexcept
    {
        return std::any_of(m_fists.begin(), m_fists.end(), [&](const Fists& acFists) { return acFists.FormId == aFormId; }) ||
               std::any_of(m_brawls.begin(), m_brawls.end(), [&](const Brawl& acBrawl) { return acBrawl.Sides[0].FormId == aFormId || acBrawl.Sides[1].FormId == aFormId; });
    }
    // The game wants to have somebody say something of its own, outside of scenes and its dialogue menu
    [[nodiscard]] static bool IsHushed(Actor* apActor) noexcept;
    // A player told them to sit down, and they're on their way there or sit. They're held on the seat with SetRestrained, that's no reason to free them
    [[nodiscard]] bool IsOnSeat(uint32_t aFormId) const noexcept
    {
        const auto it = m_working.find(aFormId);
        return it != m_working.end() && it->second.IsSeat;
    }
    // The Dragonborn's guest, at his table: in every game, the one that has them does it
    void Seat(Actor* apActor) noexcept;
    static void OnOwnLine(uint32_t aFormId, bool aIsPlayer, const char* acpText) noexcept;
    // Words that lie ready with the mod, VoiceCodec.h: a commander's orders. False: they're saying something else
    bool CallOut(Actor* apActor, const std::string& acText, std::string aVoice) noexcept;
    // Kept for whoever was there, so that they know what is meant when it comes up (NpcThere.inl)
    void Noted(Actor* apBy, const std::string& acText, Actor* apTo, bool aIsScripted) noexcept;
    void NotedFor(const std::vector<Actor*>& acWho, const std::string& acWhat) noexcept;
    void NotedFell(Actor* apDead) noexcept;
    // One of the movements by its name, in this game only
    void Perform(Actor* apActor, const std::string& acWhat) noexcept
    {
        if (apActor)
            PlayGesture(apActor, acWhat, nullptr);
    }
    // What is wrong with somebody, for long enough to be sure of it. nullptr when nothing is. See UpdateOdd
    [[nodiscard]] const char* OddOf(uint32_t aFormId) const noexcept
    {
        const auto it = m_odd.find(aFormId);
        return it != m_odd.end() && it->second.IsSure && Clock::now() - it->second.Seen < std::chrono::seconds(2) ? it->second.What.c_str() : nullptr;
    }
    // Onto the floor right above or under them. False when there is none, or they stand on it
    static bool PutOnFloor(Actor* apActor) noexcept;
    // People this game runs who hang on something and walk on the spot get on again, see NpcHangs.inl
    struct HangTold
    {
        uint32_t FormId{};
        NiPoint3 At{};
        uint8_t Step{}, End{};
        float Took{};
    };
    static void FreeHangs(bool aIsOn) noexcept;
    [[nodiscard]] std::vector<HangTold> TakeHangs() noexcept;
    void HeardUpdate(bool aIsNow = false) noexcept;
    // This player puts something into the hands of an NPC, in whatever menu
    void OnHanded(uint32_t aFormId, uint32_t aItemId, Inventory::Entry aItem) noexcept;
    // For tests: without an item only the menu
    void TestHand(uint32_t aFormId, uint32_t aItemId, int32_t aCount) noexcept;

    // The player picks a line in the game's own dialogue. True: it isn't said, because they were turned away
    [[nodiscard]] bool OnTopicPicked(uint32_t aSpeakerId, const char* acpText) noexcept;

    // A blow of this player on somebody who had no part in their fight
    void ForgiveStray(Actor* apActor, int32_t aOwed, bool aGrumbles) noexcept;
    [[nodiscard]] bool IsFistfight(uint32_t aFormId) const noexcept;

    // For the watcher (NpcWatchService), all of it in NpcWatch.inl
    struct Errand
    {
        bool IsTalking{}; // with a player, or saying something
        bool IsSteered{}; // somebody walks them by hand,
        bool IsFreed{};   // and that is the help for those who hang on something (NpcHangs.inl)
        bool IsOnDuty{};  // or what a guard or a patrol has to do with a player: a question, a weapon out, an enemy's uniform
        uint8_t Rank{};   // whose word it is, WalkRules::Rank
        bool IsAtPeace{}; // in a fistfight, hears a player out, or was talked out of a fight
        bool MayDraw{};   // a player told them to have their weapon out
        bool IsHiding{};  // in front of the town hall's door, or through it
        bool HasFolkOrder{};
        bool HasGoal{};   // of the order of their town's leader, and not there yet
        std::string Where;
    };
    [[nodiscard]] Errand ErrandOf(Actor* apActor) const noexcept;
    bool FreeNow(Actor* apActor) noexcept;      // a step aside and on, by the steps of NpcHangs.inl
    bool GoesOn(Actor* apActor) noexcept;       // the order of their town's leader, once more
    [[nodiscard]] static bool IsWatching() noexcept; // the server has it on
    void EndErrand(Actor* apActor) noexcept;    // whatever walks them here: somebody of a higher rank has the say
    // For their memory: what was put right, in a sentence to them. "You ..."
    void Watched(uint32_t aFormId, const std::string& acWhat) noexcept;
    // A greeting, a remark, a line of a scene: on any thread
    static void OnAmbientLine(uint32_t aFormId, const char* acpText) noexcept;
    // For tests, "@watch fake": 3 somebody of ours walks them as well, 8 a line from the helper
    void TestWatch(Actor* apActor, int aRule) noexcept;

  protected:
    void OnHit(const HitEvent& acEvent) noexcept;
    void OnInventoryChange(const InventoryChangeEvent& acEvent) noexcept;
    void OnUpdate(const UpdateEvent&) noexcept;
    void OnDisconnected(const DisconnectedEvent&) noexcept;
    void OnNpcTalk(const NotifyNpcTalk& acMessage) noexcept;
    void OnNpcVoice(const NotifyNpcVoice& acMessage) noexcept;
    void OnNpcsAway(const NotifyNpcsAway& acMessage) noexcept;
    void OnJoint(const NotifyJoint& acMessage) noexcept;

    void OnDraw() noexcept;

  private:
    using Clock = std::chrono::steady_clock;

    struct Line
    {
        std::string Text;
        std::string Voice; // as it came, VoiceCodec.h
        std::string Gesture{}; // instead of words: what the hands do before the next sentence
        uint32_t To{};         // server id of whom it is meant for
        bool IsScripted{};     // a line of the game or of the war, not an answer
        bool WasFighting{};    // when it came: then it's meant for a fight
    };

    // One thing that was said or done, and who was there (NpcThere.inl)
    struct Happened
    {
        Clock::time_point At{};
        std::string By, ByName, To, ToName; // of words: who said them to whom, by the name over their head
        std::string Said;
        std::string What; // or a thing that happened, in a sentence of its own
        std::vector<std::string> There, Told;
        bool IsScripted{};
    };
    std::deque<Happened> m_happened;
    void Keep(Happened&& aOne) noexcept;
    void TellThere(Actor* apListener) noexcept;

    // A fight with room in it (NpcTurns.inl): who was given an enemy when, and who is getting nowhere
    struct Progress
    {
        uint32_t Target{};
        float Best{};
        Clock::time_point Since{};
    };
    std::map<uint32_t, Progress> m_progress;
    std::map<uint32_t, Clock::time_point> m_switched;
    std::map<uint32_t, uint32_t> m_sentTo; // whom each of them was sent for then
    std::map<uint32_t, MeleeTurns::Stand> m_stands; // whether they get anywhere
    std::set<uint32_t> m_held;                      // who is held still because they can't get at anyone
    void ReleaseStanding() noexcept;
    Clock::time_point m_nextApart{}, m_nextTurns{};
    void TakeTurns() noexcept;

    // The mouth of someone who is speaking
    struct Mouth
    {
        std::vector<float> Loudness; // 0 to 1, for every kMouthStep
        Clock::time_point Started{};
    };

    struct Speaker    {
        std::deque<Line> Lines;
        bool IsShowing{};
        Clock::time_point Until{};
        Clock::time_point GetsUpBy{}; // was asleep, answers when out of bed
        uint32_t To{}; // server id of whoever they are talking to
        uint32_t Sound[3]{0xFFFFFFFF}; // Actor::SoundHandle of the line that is heard now
    };

    // An NPC that smokes, the way the mod's own scripts do it
    struct Smoke
    {
        const struct SmokeKind* pKind{};
        Clock::time_point Started{}; // this puff
        Clock::time_point Until{};   // no new puff after this
        float X{}, Y{};              // where they stand
        bool HasLit{};
        bool IsExhaling{};
        bool IsPlaying{}; // the game says the animation runs
        int Interrupted{};
        // Afterwards it stays in the mouth
        uint32_t JointId{};
        std::chrono::seconds Left{300};
        uint32_t SharedWith{}; // the player it can go back to
        bool HasPuffed{};
    };

    // Someone who came along to smoke where nobody sees it
    struct Outing
    {
        uint32_t FormId{};
        Clock::time_point Since{};
        Clock::time_point QuietSince{};
        Clock::time_point There{}; // told them that this is the place
        Clock::time_point NextLook{};
        Clock::time_point Leaves{};
        float FromX{}, FromY{}; // where they were asked
        float LastX{}, LastY{}; // of the player
        bool HasSmoked{};
    };
    void UpdateOuting() noexcept;

    [[nodiscard]] Actor* FindListener(const std::string& acText) noexcept;
    // aIsFirst: nothing happened, they just feel like talking. apOther: to each other instead of to the player
    bool Tell(Actor* apListener, const std::string& acText, bool aIsEvent, bool aIsFirst = false, Actor* apOther = nullptr) noexcept;
    void Act(Actor* apActor, uint32_t aPlayerServerId, const std::string& acAction) noexcept;
    void StartSmoking(Actor* apActor, const std::string& acKind) noexcept;
    void StopSmoking(uint32_t aFormId) noexcept;
    void UpdateSmoking() noexcept;
    void HideSubtitle(uint32_t aFormId) noexcept;
    // How long it takes, 0 when there is nothing to hear
    std::chrono::milliseconds Speak(Actor* apActor, const std::string& acVoice) noexcept;
    void UpdateMouths() noexcept;

    World& m_world;
    TransportService& m_transport;

    std::unordered_map<uint32_t, Speaker> m_speakers; // by form id

    void WakeUp(Actor* apActor, Actor* apPlayer) noexcept;
    void OnMenuTalk(const struct ActivateEvent& acEvent) noexcept;
    void OnOtherMenuTalk(const struct NotifyActivate& acMessage) noexcept;
    void UpdateMenuTalks() noexcept;
    uint32_t m_menuSpeaker{};
    // What came of a talk in the game's own dialogue screen, for when it is closed
    struct AfterMenu
    {
        uint32_t FormId{};
        uint32_t PlayerServerId{};
        std::string Action{};
        Clock::time_point Since{};
    };
    std::vector<AfterMenu> m_afterMenu;
    bool WaitsForMenu(const Actor* apActor, uint32_t aPlayerServerId, const std::string& acAction) noexcept;
    void AfterMenuUpdate() noexcept;
    // To jail on foot: the guard they gave themselves up to, and the bounty that waits until they're in
    struct LedOff
    {
        uint32_t FactionId{};
        int32_t Gold{};
        Clock::time_point Loose{}; // since when their hands are free again
        bool WasBound{};
    };
    LedOff m_ledOff{};
    uint32_t m_screenGuard{};
    Clock::time_point m_screenGuardAt{};
    void LedOffUpdate() noexcept;
    // Whoever turns away from an arrest without an answer: the guard still knows, asks once more, and then takes them along
    struct LawLeft
    {
        uint32_t Guard{};
        uint8_t Times{};
        bool IsOpen{};
        Clock::time_point OpenAt{}, Last{};
    };
    LawLeft m_lawLeft{};
    void LawLeftUpdate() noexcept;
    void BountyBack() noexcept;

  public:
    bool GiveUpTo(uint32_t aGuardId) noexcept; // 0: the guard whose dialogue screen is or was just open. False: the game sees to it

  private:
    std::unordered_map<uint32_t, uint32_t> m_menuTalks; // who a player opened the talk menu with, and that player
    entt::scoped_connection m_menuTalkConnection, m_otherMenuTalkConnection;
    void UpdateAwake() noexcept;
    std::unordered_map<uint32_t, Clock::time_point> m_awake;
    std::unordered_map<uint32_t, uint32_t> m_wokenBy; // the player they get up for // out of bed until then, by form id
    std::map<uint32_t, std::string> m_subtitles; // what is on the screen now, drawn by another thread
    std::mutex m_drawLock;
    uint32_t m_lastListener{};
    Clock::time_point m_lastTalk{};
    uint32_t m_answerBy{}; // who said something to this player last
    Clock::time_point m_answerUntil{};
    bool m_answerAsks{};
    std::unordered_map<uint32_t, Smoke> m_smoking; // by form id
    Outing m_outing;

    // Captives on the way out, behind the player who got them
    struct Trailing
    {
        uint32_t PlayerId{};
        Clock::time_point Until{}; // the helper says it again long before
        Clock::time_point LostSince{};
        bool IsSteered{};
    };
    void UpdateTrail() noexcept;
    std::map<uint32_t, Trailing> m_trailing; // by form id
    Clock::time_point m_nextTrail{};

    // Told to go for a player: brave until it's over
    struct Stirred
    {
        float Confidence{}; // their own
        Clock::time_point Until{};
    };
    std::unordered_map<uint32_t, Stirred> m_stirred; // by form id

    // NPCs out for a player, hidden in every game
    struct Hidden
    {
        bool IsAway{};
        Clock::time_point At{}; // faded out by then
        bool IsVisit{};
        uint32_t CellId{}, WorldId{};
        NiPoint3 Position{};
        float Turn{};
        bool IsPlaced{};
        bool IsHeld{}; // stands at the spot
        bool IsStill{}; // and can't walk
        Clock::time_point FightsUntil{}; // told to go for somebody: the spot doesn't matter until then
        bool HasTurned{};
        Clock::time_point Settles{};    // so long they are put back, the game has just loaded them
        Clock::time_point WalksSince{}; // back to the spot
        bool HasLooked{}; // whether there is a bed at the spot
        uint32_t BedId{};
        bool Lies{};
        int Tries{};
        NiPoint3 Seen{}; // of somebody whom another game moves
        Clock::time_point NextTry{};
    };
    // NPCs who start by themselves
    void UpdateInitiative() noexcept;
    void StartTalk(Actor* apActor) noexcept;
    void StartChat() noexcept;
    // Awake, not busy, and nobody's enemy
    [[nodiscard]] std::vector<Actor*> PeopleAround(float aReach) const noexcept;
    Clock::time_point m_nextLook{}, m_nextFirst{}, m_nextChat{};
    std::unordered_map<uint32_t, Clock::time_point> m_spokeUp;  // by form id
    std::map<std::pair<uint32_t, uint32_t>, Clock::time_point> m_chatted;

    // An NPC who walks ahead of a player. The game that has the NPC moves it, the player's own game says when they're there.
    void Lead(Actor* apActor, Actor* apPlayer, uint32_t aPlaceId) noexcept;
    void LeadTo(Actor* apActor, Actor* apPlayer, uint32_t aPlaceId, const NiPoint3& acTo) noexcept;
    // A new word from a player ends an older "wait here"
    static void EndsWaiting(Actor* apActor) noexcept;
    // What they are doing this minute, for whoever answers in their name: nothing of it has a comma
    [[nodiscard]] std::string NowOf(Actor* apActor) const noexcept;
    void UpdateLead() noexcept;
    struct Leading
    {
        uint32_t PlayerId{};
        uint32_t PlaceId{}; // 0: a spot anywhere on the map, To
        bool IsForMe{};
        bool IsQuiet{};
        bool IsWalking{};
        Clock::time_point Since{};
        Clock::time_point Moved{};
        float X{}, Y{}; // where they were then
        bool UsesPath{}, HasPath{}; // the game's own path finding instead of keeping to the player
        int Tries{};
        float ToX{}, ToY{}, ToZ{};
        std::chrono::seconds Most{300}; // longer than this they don't lead: more for a far place
    };
    std::unordered_map<uint32_t, Leading> m_leading; // by form id
    Clock::time_point m_nextLead{};
    uint32_t m_quietPlace{}; // the last one that was offered
    uint32_t m_guard{};      // away from their post with this player
    Clock::time_point m_guardUntil{};

    // A guard who was attacking a player and got paid or talked out of it. Every game keeps this, the one that has the guard acts on it.
    void MakePeace(Actor* apActor, Actor* apPlayer, uint32_t aGold, bool aIsAlly) noexcept;
    void UpdatePeace() noexcept;

    // Whoever attacks a player and hears them out: nobody strikes until it's over
    struct Listening
    {
        uint32_t PlayerId{};
        uint32_t Speaker{}; // the one who talks, the others wait for them
        Clock::time_point Until{};
        float Health{};
    };
    void ParleyStart(Actor* apActor, Actor* apPlayer, uint32_t aSeconds) noexcept;
    void ParleyEnd(Actor* apActor, Actor* apPlayer, bool aIsPeace) noexcept;
    void ParleyUpdate() noexcept;
    std::unordered_map<uint32_t, Listening> m_listening; // by form id
    Clock::time_point m_nextListening{};
    struct Peace
    {
        uint32_t PlayerId{};
        bool IsAlly{}; // fights for the player now
        Clock::time_point Since{};
        Clock::time_point Until{};
        Clock::time_point HurtAt{};
        float Health{};
    };
    std::unordered_map<uint32_t, Peace> m_peace; // by form id
    Clock::time_point m_nextPeace{};

    // A guard who was told that this player did something. The game of the player who is accused does all of it.
    void UpdateQuestion() noexcept;
    void UpdateWatch() noexcept;

    // Haggling, loans, and whoever comes to get their money back
    [[nodiscard]] std::string DebtTraits(Actor* apActor) const noexcept;
    [[nodiscard]] bool DebtAct(Actor* apActor, bool aIsMe, const std::string& acAction) noexcept;
    void DebtUpdate() noexcept;
    void DebtUpdateDeal() noexcept;
    void DebtEndVisit() noexcept;
    struct Deal
    {
        uint32_t FormId{}; // the merchant
        uint32_t Percent{};
        int32_t Gold{}; // this player's, before the trade
        bool IsTrading{};
        Clock::time_point Until{};
    };
    Deal m_deal;
    struct Creditor // on their way to this player
    {
        uint32_t FormId{};
        bool IsWalking{};
        Clock::time_point Since{};
        Clock::time_point NextTry{};
    };
    Creditor m_creditor;
    // Who doesn't serve this player any more
    [[nodiscard]] std::string ServesTraits(Actor* apActor) const noexcept;
    [[nodiscard]] bool RefusalAct(Actor* apActor, bool aIsMe, const std::string& acAction) noexcept;
    void RefusalUpdate() noexcept;
    struct Refusal // one that has to be said out loud
    {
        uint32_t FormId{};
        const char* cpWants{};
        Clock::time_point Since{};
    };
    Refusal m_refusal;
    void MenuPickUpdate() noexcept;
    struct MenuPick // in the Dragonborn's own menu
    {
        uint32_t FormId{};
        std::string Words;
        Clock::time_point Since{};
    };
    MenuPick m_menuPick;
    std::set<uint32_t> m_refused; // by form id
    uint32_t m_topicSpeaker{};    // the last one this player picked a line with
    // Things that change hands: from the ground, and between this player and an NPC
    [[nodiscard]] std::string ItemTraits(Actor* apActor, const std::string& acText, bool aIsEvent) noexcept;
    [[nodiscard]] bool ItemAct(Actor* apActor, Actor* apPlayer, bool aIsMe, const std::string& acAction) noexcept;
    void ItemUpdate() noexcept;
    void ItemClear() noexcept;
    bool PlayHands(Actor* apActor, const char* acpName) const noexcept;
    // "wave", "kneel 30": the hands and the head in a talk, and whatever the helper wants somebody to be seen doing
    void PlayGesture(Actor* apActor, const std::string& acWhat, Actor* apTo) noexcept;
    void EndGesture(Actor* apActor) const noexcept;
    void UpdateGestures() noexcept;
    struct Gesture
    {
        Clock::time_point Until{}; // none: as long as they speak
        bool IsPose{};
        float X{}, Y{};
    };
    NpcShows m_shows;
    std::unordered_map<uint32_t, Gesture> m_gestures; // those that don't end by themselves, by form id
    // Two who met out of sight (IsVisit), once a player is close enough to overhear them
    [[nodiscard]] bool StartMeeting() noexcept;
    struct Things
    {
        uint32_t FormId{};
        int32_t Count{};
        Inventory::Entry What{}; // this very piece, with its enchantment and all
        bool IsUnheard{};        // only this game saw it go to them
    };
    struct Pick
    {
        char Kind{}; // d a shared drop, r always there, n only in this game
        uint32_t Number{};
        std::string Name;
        bool Brings{};
        Things What{}; // since it was seen
        bool IsTaken{};
    };
    struct Picking // every game keeps count, the one that has the NPC moves them
    {
        uint32_t PlayerId{};
        bool IsForMe{};
        std::deque<Pick> Todo;
        std::vector<Things> Got; // for the player
        std::string Names;
        float X{}, Y{};           // of the NPC, when they last moved
        float ThingX{}, ThingY{}; // where it was
        bool UsesPath{}, HasPath{};
        int Tries{};
        bool IsDown{}; // on one knee
        Clock::time_point Since{}, Step{}, Moved{}, PutsAway{}, Bent{}, Gave{};
    };
    [[nodiscard]] bool UpdatePick(Actor* apActor, Actor* apPlayer, Picking& aPicking) noexcept; // true: over
    void UpdatePicking() noexcept;
    std::unordered_map<uint32_t, Picking> m_picking; // by form id
    std::unordered_map<uint32_t, Clock::time_point> m_kneeling; // until when
    Clock::time_point m_nextPicking{};
    struct Giving // the gift menu, for one NPC
    {
        uint32_t FormId{};
        bool HasAsked{}, HasOpened{};
        Clock::time_point OpensAt{}, Closed{};
        std::vector<Things> Items;
    };
    void OpenHand(Actor* apActor, std::chrono::milliseconds aIn) noexcept;
    void UpdateGiving() noexcept;
    Giving m_giving;
    struct Handed // what they hold and have to decide about
    {
        std::vector<Things> Items;
        bool IsTold{}, IsBack{}; // back with the player, because no answer came
        bool IsAway{};           // they went out of sight with it, it comes back when they meet again
        Clock::time_point Since{}, NextTry{}, Met{};
    };
    void UpdateHanded() noexcept;
    std::unordered_map<uint32_t, Handed> m_handed; // by form id
    std::unordered_map<uint32_t, std::pair<uint32_t, Clock::time_point>> m_dressing; // puts this on when it has arrived, until then
    std::unordered_map<uint32_t, Clock::time_point> m_deals; // until when it's about what they carry
    bool m_isHandKeyDown{};
    std::map<uint32_t, uint32_t> m_owed; // who waits for how much, by form id. As the helper said a moment ago: kDebts
    std::map<uint32_t, Clock::time_point> m_demanded;
    Clock::time_point m_nextDebt{}, m_nextOwed{};
    void EndQuestion() noexcept;
    void CallOff(Actor* apGuard, Actor* apPlayer) noexcept;
    [[nodiscard]] std::string WhatGuardsSee(Actor* apGuard) const noexcept;
    struct Question
    {
        uint32_t FormId{};
        bool IsAsking{};  // they stand in front of this player
        bool IsChasing{}; // this player ran
        bool IsArrest{};  // there is a bounty already: they take this player's gold or take them to jail
        bool IsWalking{};
        bool IsAskedAgain{}; // nobody answered the first time
        bool IsJudged{};     // nor the second time: the helper says what comes of it
        bool IsIrons{};      // under arrest, their hands get bound
        Clock::time_point LastWord{}; // between these two, what is said to others doesn't count
        Clock::time_point Since{};
        Clock::time_point SeenAt{};
        Clock::time_point FarSince{};
        Clock::time_point NextTry{};
    };
    Question m_question;
    // A weapon out in front of a patrol, see NpcSteel.inl
    struct Steel
    {
        enum Stage : uint8_t
        {
            kAsks, // the server may not mind
            kWarned,
            kAgain,
            kRope,
            kBound,
            kFree
        };
        uint32_t Front{}, Second{};
        uint8_t Side{};
        Stage Now{};
        Clock::time_point Since{}, SeenAt{}, NextTry{}, LastWord{};
    };
    Steel m_steel;
    Clock::time_point m_nextSteel{}, m_nextSteelLook{}, m_steelOut{}, m_steelTrouble{}, m_nextTrouble{};
    void UpdateSteel() noexcept;
    // An enemy's uniform, see NpcColors.inl
    uint32_t m_colorsWalk{};
    void UpdateColors() noexcept;
    void SteerColors() noexcept;
    void EndColors(const char* acpWhy) noexcept;
    const std::map<uint8_t, int>& WornColors() noexcept;
    void OnSteel(Actor* apFront, const std::string& acWhat) noexcept;
    void EndSteel(const char* acpWhy, std::chrono::seconds aQuiet) noexcept;
    Clock::time_point m_nextQuestion{}, m_nextWatch{}, m_nextArrest{}, m_nextWanted{};
    [[nodiscard]] bool GoesToArrest(Actor* apGuard) noexcept;
    void UpdateWanted() noexcept;
    void UpdateBeasts() noexcept;
    Clock::time_point m_nextBeasts{};
    void FreeFromSpot(Actor* apActor, std::chrono::seconds aTime) noexcept;
    // Whoever a player talked with not long ago, or who is speaking: a hit or a fight ends that, and they say something about it
    struct FightTalk
    {
        Clock::time_point Talked{}, Said{}, Fought{}, Began{};
        int Count{};       // lines in this fight
        bool WasFighting{};
    };
    void UpdateFights() noexcept;
    void CutOff(Actor* apActor) noexcept;
    void TalksNow(Actor* apActor) noexcept;
    std::unordered_map<uint32_t, FightTalk> m_fights; // by form id
    std::set<uint32_t> m_hits;                        // by this player, since the last update
    std::unordered_map<uint32_t, int> m_hurt; // by form id: hits of this player since they last talked
    std::deque<std::pair<Clock::time_point, bool>> m_taken; // things that weren't this player's, and whether out of a pocket

    // What an NPC set out to do, step by step. Every game keeps count, the one that has the NPC moves it, and the game of
    // the player who asked for it tells the server when there is something to say.
    void StartPlan(Actor* apActor, Actor* apPlayer, const std::string& acPlan) noexcept;
    void UpdatePlans() noexcept;
    struct Plan
    {
        uint32_t Id{};
        uint32_t PlayerId{};
        std::vector<std::string> Steps;
        size_t At{};
        bool IsForMe{};
        bool HasSent{}; // and it was answered
        int Sends{};
        uint32_t Called{}; // someone else who was moved
        uint32_t VictimId{};
        float VictimHealth{};
        bool HasStruck{};
        Clock::time_point Since{};
        Clock::time_point Moved{};
        Clock::time_point NextTry{};
        float X{}, Y{}, Z{};
        float LastX{}, LastY{};
        std::chrono::seconds Longest{}; // for the step they're on, when it goes somewhere
    };
    // Someone was paid to rob, stab or kill another NPC. The game of the player who paid has both of them meanwhile.
    enum class Deed
    {
        kBusy,
        kDone,
        kFailed
    };
    Deed UpdateDeed(Actor* apActor, Plan& aPlan, const std::string& acVerb, Actor* apVictim) noexcept;
    void Report(uint32_t aFormId, const std::string& acText) noexcept;
    void UpdateReports() noexcept;
    // Only for their memory (NpcWatch.inl): one after the other, and nothing of it is an answer
    struct Note
    {
        uint32_t FormId{};
        std::string Text;
        bool IsSaid{};
    };
    std::deque<Note> m_notes;
    std::map<std::pair<uint32_t, size_t>, Clock::time_point> m_saidAt; // who, and what: not the same again and again
    Clock::time_point m_nextNote{};
    std::set<uint32_t> m_toldToDraw;
    void Said(Actor* apActor, const std::string& acText) noexcept;
    void UpdateNotes() noexcept;
    // This player's game couldn't let them do what they said yes to
    void Refused(Actor* apActor, const Actor* apPlayer, const std::string& acAction, const char* acpWhy) noexcept;
    [[nodiscard]] std::string DoingOf(Actor* apActor) const noexcept;
    [[nodiscard]] const char* CantSay(Actor* apActor, const Speaker& acSpeaker, const Line& acLine) const noexcept; // nullptr: they can
    // Two NPCs with their fists, until one has enough
    void BrawlStart(Actor* apOne, Actor* apOther) noexcept;
    void BrawlUpdate() noexcept;
    void BrawlClear() noexcept;
    struct Brawl
    {
        struct Side
        {
            uint32_t FormId{};
            std::vector<uint32_t> Held; // weapons, back in their hands afterwards
            float Health{1.f};          // part of what they can have
            bool MadeSafe{};             // protected only for this
            Clock::time_point NextBlow{};
        } Sides[2];
        Clock::time_point Since{}; // or since it's over
        bool IsForMe{}, HasBegun{}, IsOver{};
    };
    std::vector<Brawl> m_brawls;
    Clock::time_point m_nextBrawl{};

    // An NPC and a player with their fists, because both want it
    [[nodiscard]] bool CanFist(Actor* apActor) const noexcept;
    [[nodiscard]] std::string FistTraits(Actor* apActor) const noexcept;
    void FistsStart(Actor* apActor, Actor* apPlayer) noexcept;
    void FistsUpdate() noexcept;
    void FistsClear() noexcept;
    struct Fists
    {
        uint32_t FormId{}, PlayerId{};
        std::vector<uint32_t> Held, MyHeld; // weapons of the NPC and of this player
        bool IsForMe{}, MadeSafe{}, HasBegun{}, IsOver{};
        int32_t Bounty{}; // before it
        const char* cpEnd{}; // what the NPC talks about afterwards
        Clock::time_point Since{}, NextBlow{};
    };
    void FistsEnd(const Fists& acFists, bool aIsReal) noexcept;
    std::vector<Fists> m_fists; // one for each player around
    Clock::time_point m_nextFists{};

    // A minute on the road with somebody who isn't one of Skyrim's own followers
    void RoadUpdate() noexcept;
    // First the words, then they go
    struct Parting
    {
        uint32_t FormId{};
        std::string Text{}; // what makes them speak
        bool Goes{};        // this was goodbye
        bool IsSaid{}, HasSpoken{};
        Clock::time_point Said{};
    };
    Parting m_parting;
    void Part(Actor* apActor, const std::string& acText, bool aGoes, bool aIsSaid = false) noexcept;
    void PartUpdate() noexcept;
    struct Road
    {
        uint32_t FormId{};
        float X{}, Y{}, Ran{}, Walked{}, Rested{}; // seconds
        int Minutes{};
        Clock::time_point Next{}, Tells{};
    };
    Road m_road;

    // What became of what they decided for this player, for the record
    struct Did
    {
        std::string Action;
        float X{}, Y{};
        Clock::time_point Since{};
        int Told{};
    };
    void DidUpdate() noexcept;
    std::map<uint32_t, Did> m_did; // by form id, the last one counts
    Clock::time_point m_nextDid{};

    // How close and how fast, because a player said so. Every game keeps track, the one that owns the NPC moves them.
    void BodyStart(Actor* apActor, Actor* apPlayer, const std::string& acWay) noexcept;
    void BodyUpdate() noexcept;
    void BodyEnd(uint32_t aFormId) noexcept;
    void EndSeat(Actor* apActor) noexcept;
    struct BodyWay
    {
        uint32_t PlayerId{};
        float Apart{}; // how far from the player, 0: they stand where they are
        bool OnlyWalks{}, Hurries{}, Follows{}, GoesAway{}, Holds{};
        Clock::time_point Until{}, HoldUntil{};
        float X{}, Y{}, Z{};    // where they stand
        float PlayerX{}, PlayerY{};
        bool IsSteered{};
        int Frees{};            // stuck: 1 walks, 2 let go of everything, 3 was put next to the player
        float FreeX{}, FreeY{}; // where they last got ahead
        Clock::time_point FreeSince{};
    };
    void BodyFree(Actor* apActor, const Actor* apPlayer, BodyWay& aWay) noexcept;
    std::map<uint32_t, BodyWay> m_bodyWays; // by form id
    void WalksAlong() noexcept;
    struct Lagging // the companion, when they don't come along
    {
        uint32_t FormId{};
        float X{}, Y{};
        Clock::time_point Since{};
    } m_lagging;
    Clock::time_point m_nextBody{};
    std::set<uint32_t> m_toldName; // who heard this player's name in the game's own dialogue

    struct DeedReport
    {
        uint32_t FormId{};
        std::string Text;
        int Tries{3};
        Clock::time_point Next{};
    };
    std::vector<DeedReport> m_reports; // for the server, said more than once: it's deaf while they talk

    // Neighbours stand together against dragons and bandits. Only for actors of this game.
    void TownUpdate() noexcept;
    void TownJoin(Actor* apActor, Actor* apFoe, bool aIsDragon) noexcept;
    void TownLetGo(uint32_t aFormId) noexcept;
    void TownEnd() noexcept;
    [[nodiscard]] std::string TownTraits(uint32_t aFormId) const noexcept;
    struct TownSide
    {
        float Confidence{}, Assistance{}; // their own
        uint32_t FoeId{};
        bool Fights{}, WasArmed{};
        Clock::time_point Since{}, Seen{}, NextTry{};
    };
    struct TownDeed
    {
        std::string Did, Name; // stood, hid or ignored, and against whom
        uint32_t FoeId{}, VictimId{};
        Clock::time_point At{};
    };
    std::unordered_map<uint32_t, TownSide> m_townSides; // by form id
    std::unordered_map<uint32_t, TownDeed> m_townMemory;
    std::map<std::pair<uint32_t, uint32_t>, int> m_townFeels; // form id and a player's server id: how much they like them
    Clock::time_point m_nextTown{};

    // Nobody is safe, except those a quest in the journal needs right now. The others become protected instead of
    // essential: players can kill them, a dragon over the town can't.
    void UpdateMortals() noexcept;
    void EndMortals() noexcept;
    struct Mortal
    {
        uint32_t BaseId{};
        uint32_t BaseFlags{}; // essential and protected as they were
        uint32_t Flags{};
    };
    std::unordered_map<uint32_t, Mortal> m_mortals; // by form id
    std::unordered_map<uint32_t, Clock::time_point> m_exposed; // someone was hired to kill them
    std::set<uint32_t> m_needed; // by a quest
    Clock::time_point m_nextMortals{}, m_nextNeeded{};

    std::unordered_map<uint32_t, Plan> m_plans; // by form id
    Clock::time_point m_nextPlans{};

    // Daily life: NPCs of this game walk to a chopping block, a forge or the smith. The server's helper knows what is needed.
    bool StartDaily() noexcept;
    void UpdateWork() noexcept;
    void UpdatePosed() noexcept;
    struct Posed // told to sit, in another player's game
    {
        Clock::time_point Since{}, Still{};
        float X{}, Y{};
        bool HasBegun{};
    };
    std::unordered_map<uint32_t, Posed> m_posed; // by form id
    Clock::time_point m_nextPosed{};
    struct Work
    {
        uint32_t TargetId{}; // a block or a forge, or the smith
        bool IsVisit{};
        bool HasBegun{};
        bool IsPlaying{}; // sent the animation because the furniture didn't
        Clock::time_point Since{};
        Clock::time_point Moved{};
        Clock::time_point Began{};
        float X{}, Y{};
        bool IsSocial{};  // a friend, and no order (last: Work is filled by position)
        bool IsMourner{}; // to somebody who was just killed
        bool IsSeat{};    // a player told them to sit down
        NiPoint3 Stood{}; // before that
        bool IsBearer{};  // to a body that lies in town
    };
    std::unordered_map<uint32_t, Work> m_working; // by form id
    std::unordered_map<uint32_t, Clock::time_point> m_worked;
    Clock::time_point m_nextDaily{}, m_nextWork{};
    std::string m_workplaces; // goes along with the question

    // Who waits at a door until the rain is over
    struct Shelter
    {
        float X{}, Y{}, Z{};
        float LastX{}, LastY{};
        Clock::time_point Since{}, Moved{};
        bool IsThere{};
    };
    void UpdateShelter() noexcept;
    void UpdateFolk() noexcept; // NpcFolk.inl
    void UpdateHall() noexcept; // NpcHall.inl
    [[nodiscard]] static bool HasFolkOrder(uint32_t aFormId) noexcept;
    // One boss at a time. Under orders: a soldier of an army, somebody bound, or one a leader has a place for
    [[nodiscard]] bool IsUnderOrders(Actor* apActor) const noexcept;
    // Under orders, or already busy with a job of ours: nothing of daily life gives them a second one
    [[nodiscard]] bool IsSpokenFor(Actor* apActor) const noexcept;
    void UpdateFolkSingles() noexcept;
    void FreeForgotten() noexcept;

public:
    // The number of a villager in FolkList.inl, -1 for everybody else: guards, soldiers, strangers. And the place they live in
    [[nodiscard]] static int FolkNumber(uint32_t aFormId) noexcept;
    [[nodiscard]] static int FolkPlace(int aNumber) noexcept;

private:
    void EndShelter(uint32_t aFormId, bool aLetGo) noexcept;
    std::unordered_map<uint32_t, Shelter> m_sheltering; // by form id
    std::set<uint32_t> m_wentDry;                       // once in the same rain
    Clock::time_point m_rainSince{}, m_dryAt{}, m_nextShelter{}, m_nextSeek{};

    bool StartVisit() noexcept;
    Clock::time_point m_nextVisit{};

    // Whoever lies dead in town is carried to where the dead of that town lie
    void UpdateBearers() noexcept;
    void StartBearer(Actor* apBody) noexcept;
    struct Bearer
    {
        uint32_t BodyId{};
        Clock::time_point Since{};
        bool IsUp{};
    };
    std::unordered_map<uint32_t, Bearer> m_bearers;          // by form id, while they kneel
    std::unordered_map<uint32_t, Clock::time_point> m_lying; // bodies, and from when on somebody may come for them
    Clock::time_point m_nextLying{}, m_nextBearer{};

    void UpdateBodies() noexcept;
    struct Body
    {
        uint32_t FormId{};
        bool IsByMe{};
        Clock::time_point At{};
    };
    std::deque<Body> m_bodies;
    std::set<uint32_t> m_seenAlive;
    Clock::time_point m_nextBodies{}, m_nextMourner{};
    std::string m_body; // while the server is told
    bool m_isBodyMine{};

    // The player who smokes along with an NPC
    void SmokeAlong(const SmokeKind* apKind) noexcept;
    void UpdateAlong() noexcept;
    struct Along
    {
        const struct SmokeKind* pKind{};
        Clock::time_point Started{};
        float X{}, Y{};
        int Puffs{};
        bool HasLit{};
        bool IsExhaling{};
        int Most{3};
        uint32_t JointId{}; // goes in the mouth afterwards
        bool HadJoint{};    // or back to where it was
        bool WasFirstPerson{};
    };
    Along m_along;
    void EndAlong() noexcept;

    // Joints and blunts in the mouth are clothes of the mod, so they reach the other games like all clothes. The game an
    // actor belongs to puts them on, and takes them off when they're burnt up.
    struct Joint
    {
        uint32_t FormId{};
        Clock::time_point Until{};
        uint32_t PassTo{}; // an NPC gives it back to this player
        Clock::time_point PassAt{};
    };
    struct Handing
    {
        uint32_t FromId{}, ToId{}, FormId{};
        std::chrono::seconds Left{};
        Clock::time_point At{};
        bool HasLetGo{};
    };
    void UpdateJoints() noexcept;
    void UpdateJointKey() noexcept;
    void UpdateHanding() noexcept;
    void UpdateView() noexcept;
    void KeepJoint(uint32_t aFormId, const Smoke& acSmoke) noexcept;
    [[nodiscard]] std::chrono::seconds TimeLeft(uint32_t aFormId) const noexcept;
    void SendJoint(const Actor* apFrom, const Actor* apTo, uint32_t aFormId) noexcept;
    std::unordered_map<uint32_t, Joint> m_joints; // by form id, only actors of this game
    std::vector<Handing> m_handing;
    Clock::time_point m_nextJoints{}, m_nextJointScan{}, m_nextPass{};
    Clock::time_point m_jointKeyAt{}, m_thirdSince{}, m_keepsThirdUntil{};
    bool m_isJointKeyDown{}, m_hasPassed{};

    // What a player tells their companion to do. Only in that player's game.
    void Order(Actor* apActor, const std::string& acOrder) noexcept;
    void UpdateOrder() noexcept;
    enum class Job
    {
        kNone,
        kLoot,
        kAttack,
        kBackOff,
        kPick
    };
    struct Task
    {
        Job What{Job::kNone};
        uint32_t FormId{}; // who does it
        uint32_t TargetId{};
        Clock::time_point Since{};
        Clock::time_point Moved{};
        Clock::time_point There{};
        float X{}, Y{};
        bool UsesPath{}, HasPath{};
        int Tries{};
        int Picked{}, Broke{}; // tries at the lock, and lockpicks lost
    };
    void EndTask() noexcept;
    Task m_task;
    uint32_t m_sneaks{}; // was told to
    Clock::time_point m_nextOrder{}, m_nextSneak{};

    // How this player looks, for everyone they talk to, and now and then somebody says something about it by themselves
    [[nodiscard]] std::string Looks() const noexcept;
    void UpdateNotice() noexcept;

    // Something is wrong with somebody close by: looked for by the facts of the game, and somebody who sees it says so
    void UpdateOdd() noexcept;
    void UpdateHangs() noexcept;
    std::vector<HangTold> m_hangsTold;
    struct Odd
    {
        std::string What{}; // the last thing that was wrong, and since when
        Clock::time_point Since{}, Seen{}, Turned{}, Stood{};
        float X{}, Y{}, Z{}, Heading{}, Turn{};
        int32_t Foot{}, Steps{}; // the left foot in front of the body (1) or behind it (-1), and how often in a row it changed
        Clock::time_point Step{};
        bool WasAlive{}, IsSure{};
    };
    std::unordered_map<uint32_t, Odd> m_odd;                                // by form id
    std::map<std::pair<uint32_t, std::string>, Clock::time_point> m_oddTold; // not the same again
    Clock::time_point m_nextOdd{}, m_nextOddTurn{}, m_nextOddTold{}, m_oddFrom{};
    uint32_t m_oddCell{}, m_oddFloor{};
    struct Kill
    {
        std::string Name;
        bool IsBig{};
        Clock::time_point At{};
    };
    std::unordered_map<uint32_t, Clock::time_point> m_struck; // hit by this player, by form id
    std::deque<Kill> m_kills;
    std::map<std::pair<uint32_t, std::string>, Clock::time_point> m_noticed; // who, and what. 0 is anybody
    std::deque<Clock::time_point> m_remarks;                                 // of the last hour
    Clock::time_point m_nextNotice{}, m_nextRemark{}, m_drawnSince{}, m_bareSince{}, m_dressedAt{};
    uint32_t m_wears{};
    std::string m_notice; // while the server is told

    // Weapon in hand: children that no quest needs aren't safe any more
    void UpdateChildren() noexcept;
    void CloseRaces() noexcept;
    bool m_isOpen{};
    ptrdiff_t m_flagsAt{};
    Clock::time_point m_nextChildren{};
    std::unordered_map<uint32_t, uint32_t> m_guarded; // the others are safe until then: base form id, their flags before

    // Somebody who is out on a visit, in a game whose player is close enough to see them there. False when nobody here can
    bool UpdateVisitor(Actor* apActor, Hidden& aHidden) noexcept;
    // In bed, or on the way into it. False: there is no bed, or something else comes first
    [[nodiscard]] bool UpdateSleep(Actor* apActor, Hidden& aHidden) noexcept;
    void LeaveSpot(Actor* apActor, Hidden& aHidden) noexcept;
    void KeepStill(Actor* apActor, Hidden& aHidden) noexcept;
    void UpdateHidden() noexcept;
    std::map<uint32_t, Hidden> m_hidden; // by form id
    void UpdateFollower() noexcept;
    uint32_t m_brave{};               // the companion who got some courage
    float m_confidence{}, m_assistance{}; // and had this much before
    Clock::time_point m_nextHidden{};
    std::unordered_map<uint32_t, Clock::time_point> m_reacted; // who said something about smoking, and when
    Clock::time_point m_lastReaction{};

    std::unordered_map<uint32_t, std::string> m_voices; // by server id, waiting for the words
    std::unordered_map<uint32_t, Mouth> m_mouths;       // by form id
    uint32_t m_soundNumber{};

    entt::scoped_connection m_hitConnection;
    entt::scoped_connection m_takeConnection;
    entt::scoped_connection m_drawConnection;
    entt::scoped_connection m_voiceConnection;
    entt::scoped_connection m_awayConnection;
    entt::scoped_connection m_jointConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectedConnection;
    entt::scoped_connection m_talkConnection;
};
