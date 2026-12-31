#include "War.h"

#include <Structs/CityGate.h>
#include <Structs/WarRanks.h>

#include <bit>
#include <charconv>
#include <cmath>
#include <numeric>
#include <sstream>

// Every commander of an army and of a place is somebody: he has a name, a home, and he takes as many men as he was told to, of the kinds
// he was told to. March and the places only count, here is who it is

namespace
{
constexpr uint32_t kFives = 5;             // men who walk side by side, a platoon is made of those
constexpr double kLooksEvery = 5.;         // seconds
constexpr double kRiseEvery = 0.25;        // hours between two who ride to where a commander is missing
constexpr double kArrangesEvery = 6.;      // hours, for the leaders who play by themselves
constexpr uint32_t kSpare = 2;             // so many without men stay at a place, the others go back to being soldiers
constexpr double kFallsBeaten = 0.5, kFallsWinning = 0.12; // where nobody saw it, one of those who were in the fight
constexpr size_t kCouncil = 3;             // so many have a say at least, in a side that has as many places
constexpr double kLoneMen = 10.;           // without a commander, before one from somewhere else rides there

// Shield, sword, greatsword, bow, mage, elite, healer, special, other
constexpr uint16_t kMelee = 0b001100101, kRanged = 0b001011010;

// In the order of BattleSide::All, every first one goes with every last one
constexpr std::array<std::array<const char*, 12>, 13> kFirst{{
    {"Cassius", "Titus", "Lucan", "Marcus", "Quintus", "Decimus", "Flavius", "Galen", "Aulus", "Rufus", "Servius", "Hadrian"},
    {"Swims", "Wades", "Hides", "Dives", "Walks", "Waits", "Hunts", "Sleeps", "Listens", "Climbs", "Stands", "Runs"},
    {"Hrodmar", "Thorgar", "Eirik", "Skjald", "Ulfgeir", "Haldan", "Gunnvald", "Styrkar", "Vebjorn", "Asgrim", "Orvar", "Kolgrim"},
    {"Torbern", "Aldgar", "Jorund", "Halfred", "Bersi", "Einar", "Steinar", "Vigfus", "Osmund", "Hallvard", "Ketil", "Trygve"},
    {"Cathal", "Bran", "Madach", "Uaine", "Torcall", "Nechtan", "Domhall", "Eoghan", "Lorcan", "Cormag", "Fearchar", "Conall"},
    {"Aranion", "Ondovar", "Sorandil", "Valmirion", "Telanwe", "Hidarin", "Lorcalin", "Ancalmir", "Earundil", "Hyarion", "Naarandil", "Quaranel"},
    {"Drals", "Athyn", "Garel", "Nevos", "Tolvyn", "Vedam", "Ralen", "Ilver", "Mavon", "Sulen", "Bralyn", "Dreynos"},
    {"Rahim", "Kasheem", "Jaleel", "Zubayr", "Nadir", "Tariq", "Samir", "Farouk", "Hakan", "Idris", "Malik", "Bashir"},
    {"Gharn", "Mugdul", "Urzog", "Bolrak", "Ghorzul", "Lashgar", "Nagrub", "Rogmar", "Shagrod", "Throgdan", "Ulmug", "Vorgak"},
    {"Aurelian", "Vasil", "Corvin", "Lucien", "Mordan", "Silvan", "Dorian", "Ambrose", "Varick", "Radu", "Leopold", "Stefan"},
    {"Halvar", "Rorstad", "Bertrand", "Edwyn", "Gareth", "Osric", "Tolan", "Durand", "Wulf", "Marten", "Lothar", "Roland"},
    {"Adelbrand", "Cerwin", "Aldous", "Tilman", "Rodrik", "Hollis", "Emeric", "Osgood", "Lambert", "Fulk", "Anselm", "Gerold"},
    {"Caedmon", "Elowar", "Ansgar", "Theodric", "Joram", "Silas", "Matthis", "Ephraim", "Gideon", "Nathaniel", "Tobiah", "Corwin"},
}};
constexpr std::array<std::array<const char*, 12>, 13> kLast{{
    {" Varro", " Arrian", " Vesnia", " Pelagian", " Salvian", " Corvane", " Tertian", " Valgan", " Otho", " Merrik", " Calvinian", " Drusan"},
    {"-In-Silence", "-At-Dawn", "-In-Reeds", "-By-Moonlight", "-In-Deep-Water", "-Among-Roots", "-Against-The-Tide", "-Under-Ice", "-Before-Rain", "-With-Spears", "-In-Mud", "-Near-Stones"},
    {" Ice-Vein", " Bear-Arm", " Snow-Hand", " Iron-Side", " Storm-Eye", " One-Axe", " Frost-Beard", " Long-Tooth", " Grey-Cloak", " Broken-Shield", " Winter-Born", " Deep-Voice"},
    {" Field-Watch", " Mead-Hall", " Plains-Rider", " Cloud-Gate", " Tall-Grass", " Gold-Barley", " White-Road", " Horse-Friend", " Sun-Shield", " Wind-Reader", " Oak-Heart", " High-Tower"},
    {" Thorn-Heart", " Red-Antler", " of the Crag", " Briar-Hand", " Bone-Reader", " Raven-Feather", " Stag-Runner", " Black-Moss", " of Hag Rock", " Stone-Song", " Two-Blades", " Deep-Cave"},
    {" of Alinor", " of Auridon", " of Cloudrest", " of Dusk", " of Firsthold", " of Lillandril", " of Shimmerene", " of Skywatch", " of Sunhold", " of Russafeld", " of Corgrad", " of Vulkhel"},
    {" Veloth", " Sarvur", " Indoren", " Redas", " Arethi", " Omayn", " Hlaalo", " Dralor", " Ulvil", " Andrano", " Oran", " Salvi"},
    {" at-Taneth", " al-Sentinel", " af-Dunestar", " at-Rihad", " al-Hegathe", " af-Lainlyn", " at-Bergama", " al-Gilane", " af-Stros", " at-Totambu", " al-Abibon", " af-Dragonstar"},
    {" gro-Bagol", " gro-Shub", " gro-Larg", " gro-Durga", " gro-Yag", " gro-Dush", " gro-Morn", " gro-Khash", " gro-Batul", " gro-Uzg", " gro-Bura", " gro-Narz"},
    {" Nocte", " the Pale", " Drake", " Graves", " Vane", " Ash", " Crypt", " Hollow", " Dusk", " Black-Vein", " Wane", " Coldblood"},
    {" Dawn-Breaker", " Crossbow", " Sunhilt", " Marsh", " Stoutbolt", " Lightward", " Greaves", " Silver", " Hardin", " Holt", " Stake", " Ashford"},
    {" the Steadfast", " the Stern", " of the Beacon", " the Patient", " the Just", " of the Horn", " the Vigilant", " the Grey", " the Merciful", " of the Road", " the Quiet", " the Unbent"},
    {" of the Lamp", " the Faithful", " the Gentle", " of the Gate", " the Watchful", " of the Hill", " the Penitent", " of the Well", " the Bold", " of the Long Road", " the Kind", " the Forgiven"},
}};

uint32_t Whole(const War::Kinds& acMen) noexcept
{
    return std::accumulate(acMen.begin(), acMen.end(), 0u);
}

BattleSide::Mix AsMix(const War::Kinds& acMen) noexcept
{
    WarMix::Men men{};
    std::copy(acMen.begin(), acMen.end(), men.begin());
    return WarMix::Parts(men);
}

// So many of a mix, as whole men
War::Kinds AsKinds(const BattleSide::Mix& acMix, uint32_t aMen) noexcept
{
    const WarMix::Men cParts = WarMix::Of(acMix, aMen);
    War::Kinds men{};
    uint32_t given = 0;
    double sum = 0.;
    for (size_t i = 0; i < men.size(); ++i)
    {
        sum += cParts[i];
        const uint32_t cUpTo = std::min(aMen, static_cast<uint32_t>(std::lround(sum)));
        men[i] = static_cast<uint16_t>(cUpTo - std::min(given, cUpTo));
        given = std::max(given, cUpTo);
    }
    if (given < aMen)
        men[std::max_element(cParts.begin(), cParts.end()) - cParts.begin()] += static_cast<uint16_t>(aMen - given);
    return men;
}

bool HasWishes(const War::JoinRule& acRule) noexcept
{
    return Whole(acRule.Want) != 0;
}

// How many more of a kind he takes
uint32_t RoomFor(const War::JoinRule& acRule, const War::Kinds& acHas, size_t aKind) noexcept
{
    if (!(acRule.Accepts >> aKind & 1u))
        return 0;
    return HasWishes(acRule) ? acRule.Want[aKind] - std::min(acRule.Want[aKind], acHas[aKind]) : 0xFFFFu;
}

// Some of each, as many of them as there are more
void Take(War::Kinds& aFrom, War::Kinds& aTo, uint32_t aMen, const War::JoinRule* apRule) noexcept
{
    while (aMen)
    {
        War::Kinds can{};
        for (size_t i = 0; i < can.size(); ++i)
            can[i] = static_cast<uint16_t>(std::min<uint32_t>(aFrom[i], apRule ? RoomFor(*apRule, aTo, i) : 0xFFFFu));
        const uint32_t cAll = Whole(can);
        if (!cAll)
            return;
        const uint32_t cTakes = std::min(aMen, cAll);
        uint32_t taken = 0;
        for (size_t i = 0; i < can.size(); ++i)
        {
            const auto cOnes = static_cast<uint16_t>(static_cast<uint64_t>(can[i]) * cTakes / cAll);
            aFrom[i] -= cOnes;
            aTo[i] += cOnes;
            taken += cOnes;
        }
        if (!taken) // the last few, one by one from where there are most
        {
            const size_t cMost = std::max_element(can.begin(), can.end()) - can.begin();
            --aFrom[cMost];
            ++aTo[cMost];
            taken = 1;
        }
        aMen -= taken;
    }
}

const BattleMuster* PostAt(size_t aPlace) noexcept
{
    const auto posts = BattleMuster::All();
    const auto it = std::find_if(posts.begin(), posts.end(), [&](const BattleMuster& acPost) { return acPost.Hold == aPlace; });
    return it == posts.end() ? nullptr : &*it;
}

uint32_t InFives(uint32_t aMen) noexcept
{
    return (aMen + kFives - 1) / kFives * kFives;
}
} // namespace

// Those who are choosy first, so that somebody who takes only archers gets them before one who takes everybody
std::vector<War::Kinds> War::Share(Kinds& aMen, const std::vector<std::pair<uint32_t, JoinRule>>& acWho, bool aIsForced) noexcept
{
    std::vector<size_t> turn(acWho.size());
    std::iota(turn.begin(), turn.end(), size_t{});
    std::stable_sort(turn.begin(), turn.end(), [&](size_t aA, size_t aB) {
        const auto cPicky = [&](size_t aOne) { return std::popcount(acWho[aOne].second.Accepts) - (HasWishes(acWho[aOne].second) ? 1 : 0); };
        return cPicky(aA) < cPicky(aB);
    });
    std::vector<Kinds> has(acWho.size());
    for (const size_t cOne : turn)
        Take(aMen, has[cOne], acWho[cOne].first, &acWho[cOne].second);
    // On a march nobody walks alone because he isn't what they asked for
    for (size_t i = 0; aIsForced && i < acWho.size(); ++i)
        Take(aMen, has[i], acWho[i].first - std::min(acWho[i].first, Whole(has[i])), nullptr);
    return has;
}

std::vector<War::Named*> War::AtHome(uint8_t aSide, size_t aPlace) noexcept
{
    std::vector<Named*> all;
    for (Named& one : m_officers)
    {
        if (one.Side == aSide && !one.Army && one.Home == aPlace)
            all.push_back(&one);
    }
    std::sort(all.begin(), all.end(), [](const Named* apA, const Named* apB) { return apA->Slot < apB->Slot; });
    return all;
}

std::vector<War::Kinds> War::SharesAt(uint8_t aSide, size_t aPlace, const std::vector<Named*>& acWho, Kinds& aLoose) const noexcept
{
    const double cReady = std::floor(ReadyAt(aPlace));
    aLoose = AsKinds(StockAt(aPlace), static_cast<uint32_t>(cReady));
    std::vector<std::pair<uint32_t, JoinRule>> who;
    for (const Named* pOne : acWho)
        who.emplace_back(pOne->Rule.Join ? pOne->Rule.Most : 0u, pOne->Rule);
    return Share(aLoose, who, false);
}

War::Named& War::Raise(uint8_t aSide, size_t aHome) noexcept
{
    Named& one = m_officers.emplace_back();
    one.Id = ++m_lastOfficer;
    one.Side = aSide;
    one.Home = one.At = aHome;
    // Nobody of the same name as one who is still around
    const auto& first = kFirst[std::min<size_t>(aSide, kFirst.size() - 1)];
    const auto& last = kLast[std::min<size_t>(aSide, kLast.size() - 1)];
    const size_t cAll = first.size() * last.size(), cFrom = m_random() % cAll;
    for (size_t i = 0; i < cAll && one.Name.empty(); ++i)
    {
        // A step that has nothing in common with their number, so that neither half is the one of somebody before him for long
        const size_t cOne = (cFrom + i * 61) % cAll;
        const std::string cName = std::string(first[cOne / last.size()]) + last[cOne % last.size()];
        if (std::none_of(m_officers.begin(), m_officers.end(), [&](const Named& acOther) { return acOther.Side == aSide && acOther.Name == cName; }))
            one.Name = cName;
    }
    if (one.Name.empty())
        one.Name = first[cFrom % first.size()];
    return one;
}

void War::Falls(uint32_t aId, size_t aWhere) noexcept
{
    const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return acOne.Id == aId; });
    if (it == m_officers.end())
        return;
    if (m_played.count(it->Side) || it->IsCouncil)
        m_news.push_back(RankOf(it->Side) + " " + it->Name + (aWhere < BattleRoad::kPlaces ? std::string(" has fallen at ") + NameOf(aWhere) : std::string(" has fallen")));
    m_officers.erase(it);
}

std::string War::RankOf(uint8_t aSide) noexcept
{
    return WarRanks::Of(aSide, WarRanks::kCommander);
}

// He was in a fight that nobody saw to the end. Whether he lives
bool War::Survives(const Named& acWho, const Army* apArmy) noexcept
{
    if (!acWho.HasFought)
        return true;
    std::uniform_real_distribution<double> chance(0., 1.);
    const bool cHasWon = apArmy ? apArmy->Is == State::kLost : acWho.At < BattleRoad::kPlaces && HolderOf(acWho.At) == acWho.Side;
    return chance(m_random) >= (cHasWon ? kFallsWinning : kFallsBeaten);
}

// Who leads an army that leaves now, and how many each of them has. Everybody else of them follows whoever takes over
std::vector<March::Platoon> War::Line(uint8_t aSide, size_t aFrom, uint32_t aMen, const BattleSide::Mix& acMix, uint32_t aArmy) noexcept
{
    const auto cPicked = std::exchange(m_picked, {});
    std::vector<uint32_t> who; // numbers: the list can move
    std::map<uint32_t, uint32_t> his; // men of those who were chosen by name: they all go
    for (const auto& [id, men] : cPicked)
    {
        if (std::any_of(m_officers.begin(), m_officers.end(), [&, one = id](const Named& acOne) { return acOne.Id == one && acOne.Side == aSide && !acOne.Army; }))
            who.push_back(id), his[id] = men;
    }
    // Those who have just fought there and go home, or on
    std::vector<uint32_t> dead;
    for (Named& one : m_officers)
    {
        if (!cPicked.empty() || one.Side != aSide || !one.Army)
            continue;
        const Army* pArmy = Find(one.Army);
        if (pArmy && pArmy->Is <= State::kSiege && pArmy->Walk.IsOn())
            continue;
        one.At = pArmy ? pArmy->To : one.At;
        if (one.At == aFrom)
            (Survives(one, pArmy) ? who : dead).push_back(one.Id);
    }
    for (const uint32_t cId : dead)
        Falls(cId, aFrom);
    if (who.empty() && aFrom < BattleRoad::kPlaces && HolderOf(aFrom) == aSide)
    {
        // Whoever speaks for the place stays there
        std::vector<Named*> home = AtHome(aSide, aFrom);
        std::erase_if(home, [](const Named* apOne) { return apOne->IsCouncil; });
        std::stable_sort(home.begin(), home.end(), [](const Named* apA, const Named* apB) { return apA->Rule.Most > apB->Rule.Most; });
        for (const Named* pOne : home)
            who.push_back(pOne->Id);
    }
    std::vector<March::Platoon> all;
    Kinds left = AsKinds(acMix, aMen);
    const auto cAdd = [&](Named& aOne, uint32_t aSize) {
        aOne.Army = aArmy;
        aOne.Slot = static_cast<uint32_t>(all.size());
        aOne.Men = aSize;
        aOne.HasFought = false;
        all.push_back({static_cast<uint8_t>(aSize), true, {}});
        aMen -= aSize;
    };
    for (const uint32_t cId : who)
    {
        const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return acOne.Id == cId; });
        if (!aMen || it == m_officers.end())
            break;
        Kinds has{};
        uint32_t size = 0;
        if (const auto cHis = his.find(cId); cHis != his.end())
            size = std::min(cHis->second, aMen);
        else
        {
            // Whole rows, and whoever finds nobody he takes stays where he is
            Take(left, has, std::min<uint32_t>(it->Rule.Most, aMen), &it->Rule);
            size = std::min({InFives(Whole(has)), aMen, uint32_t{it->Rule.Most}});
        }
        Take(left, has, size - std::min(size, Whole(has)), nullptr);
        if (size)
            cAdd(*it, size);
        else if (it->Army)
            it->Army = 0; // KeepOfficers finds him a place
    }
    // The rest choose the best of them
    while (aMen && (all.empty() || aMen >= kFives) && all.size() < 60)
        cAdd(Raise(aSide, aFrom < BattleRoad::kPlaces && HolderOf(aFrom) == aSide ? aFrom : SeatOf(aSide)), std::min(aMen, BattleSide::kPlatoon));
    if (aMen)
        all.push_back({static_cast<uint8_t>(std::min(aMen, 250u)), false, {}});
    return all;
}

// What each of them is, as their commanders want them
void War::LineUp(Army& aArmy) noexcept
{
    std::vector<std::pair<uint32_t, JoinRule>> who;
    for (const March::Platoon& platoon : aArmy.Walk.GetPlatoons())
        who.emplace_back(platoon.Size, JoinRule{});
    if (who.empty() || WarMix::IsEmpty(aArmy.Mix))
        return;
    uint32_t men = 0;
    for (const auto& [size, _] : who)
        men += size;
    for (const Named& one : m_officers)
    {
        if (one.Army == aArmy.Id && one.Slot < who.size())
            who[one.Slot].second = one.Rule;
    }
    Kinds all = AsKinds(aArmy.Mix, men);
    std::vector<BattleSide::Mix> mixes;
    for (const Kinds& has : Share(all, who, true))
        mixes.push_back(Whole(has) ? AsMix(has) : aArmy.Mix);
    aArmy.Walk.DressPlatoons(mixes);
}

// A world that was just read, or men who march since before anybody had a name
void War::NameThem(Army& aArmy) noexcept
{
    std::vector<Named*> who;
    for (Named& one : m_officers)
    {
        if (one.Army == aArmy.Id)
            who.push_back(&one);
    }
    std::sort(who.begin(), who.end(), [](const Named* apA, const Named* apB) { return apA->Slot < apB->Slot; });
    uint32_t left = aArmy.Walk.CountOnFoot();
    std::vector<March::Platoon> all;
    if (who.empty())
    {
        const uint32_t cLeads = aArmy.Walk.CountCaptains();
        for (uint32_t i = 0; left && i < 60; ++i)
        {
            const uint32_t cSize = std::min(left, BattleSide::kPlatoon);
            all.push_back({static_cast<uint8_t>(cSize), i < cLeads, {}});
            left -= cSize;
            if (i >= cLeads)
                continue;
            Named& one = Raise(aArmy.Side, aArmy.From < BattleRoad::kPlaces && HolderOf(aArmy.From) == aArmy.Side ? aArmy.From : SeatOf(aArmy.Side));
            one.Army = aArmy.Id;
            one.Slot = i;
            one.Men = cSize;
        }
    }
    else
    {
        for (size_t i = 0; i < who.size(); ++i)
        {
            const auto cOthers = static_cast<uint32_t>(who.size() - i - 1) * kFives;
            const uint32_t cSize = std::min(InFives(std::clamp(who[i]->Men, 1u, 50u)), left > cOthers ? left - cOthers : std::min(left, kFives));
            if (!cSize) // fewer men than commanders are left: he's one of the men
            {
                who[i]->Army = 0;
                continue;
            }
            who[i]->Slot = static_cast<uint32_t>(all.size());
            who[i]->Men = cSize;
            all.push_back({static_cast<uint8_t>(cSize), true, {}});
            left -= cSize;
        }
        // Whoever has lost his commander, or has just come in, goes with one who has room for him
        for (Named* pOne : who)
        {
            if (pOne->Army != aArmy.Id || !left || pOne->Men >= pOne->Rule.Most || pOne->Men % kFives)
                continue;
            const uint32_t cMore = std::min(left, pOne->Rule.Most - pOne->Men);
            pOne->Men += cMore;
            all[pOne->Slot].Size += static_cast<uint8_t>(cMore);
            left -= cMore;
        }
        if (left)
            all.push_back({static_cast<uint8_t>(std::min(left, 250u)), false, {}});
    }
    aArmy.Walk.SetPlatoons(std::move(all));
    LineUp(aArmy);
}

// The last ones of an army stay at the place they took, and whoever leads those with them
void War::StayBehind(const Army& acArmy, size_t aPlace) noexcept
{
    for (Named& one : m_officers)
    {
        if (one.Army != acArmy.Id || acArmy.Walk.IsPlatoonLed(one.Slot))
            continue;
        one.Army = 0;
        one.Slot = 0xFFFF;
        one.HasFought = false;
        one.At = aPlace;
        if (HolderOf(aPlace) == one.Side)
            one.Home = aPlace;
    }
}

// The men on the road and at home as they are now, and who leads them
void War::KeepOfficers() noexcept
{
    if (!m_rules.Posts.IsOn)
        return;
    std::vector<std::pair<uint32_t, size_t>> dead;
    for (Named& one : m_officers)
    {
        if (!one.Army)
            continue;
        const Army* pArmy = Find(one.Army);
        if (pArmy && pArmy->Is <= State::kSiege && pArmy->Walk.IsOn() && pArmy->Left != 0u)
        {
            const std::vector<uint32_t> cMen = pArmy->Walk.PlatoonMen();
            const uint32_t cAll = std::accumulate(cMen.begin(), cMen.end(), 0u);
            one.At = pArmy->To;
            one.HasFought = one.HasFought || pArmy->Is == State::kSiege || pArmy->Is == State::kField;
            if (one.Slot >= cMen.size() || !pArmy->Walk.IsPlatoonLed(one.Slot))
                dead.emplace_back(one.Id, WhereIs(one.Army) ? PlaceNear(*WhereIs(one.Army)) : pArmy->To);
            else
                one.Men = pArmy->Left && cAll ? static_cast<uint32_t>(static_cast<uint64_t>(cMen[one.Slot]) * *pArmy->Left / cAll) : cMen[one.Slot];
            continue;
        }
        one.At = pArmy ? pArmy->To : one.At;
        if (!Survives(one, pArmy))
        {
            dead.emplace_back(one.Id, one.At);
            continue;
        }
        one.Army = 0;
        one.HasFought = false;
        one.Slot = 0xFFFF;
        if (one.At < BattleRoad::kPlaces && HolderOf(one.At) == one.Side)
            one.Home = one.At;
    }
    for (const auto& [id, where] : dead)
        Falls(id, where);
    // Whose place was taken: he's dead with the others or gets away to the closest one of theirs
    dead.clear();
    std::uniform_real_distribution<double> chance(0., 1.);
    for (Named& one : m_officers)
    {
        if (one.Army || (one.Home < BattleRoad::kPlaces && HolderOf(one.Home) == one.Side))
            continue;
        size_t to = BattleRoad::kPlaces;
        double least = 0.;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            const BattleRoad* pRoad = HolderOf(place) == one.Side && PostAt(place) && one.Home < BattleRoad::kPlaces ? BattleRoad::Of(one.Home, place) : nullptr;
            if (pRoad && (to == BattleRoad::kPlaces || pRoad->GetLength() < least))
                to = place, least = pRoad->GetLength();
        }
        if (to == BattleRoad::kPlaces || chance(m_random) < kFallsBeaten)
            dead.emplace_back(one.Id, one.Home);
        else
        {
            one.Home = one.At = to;
            one.Slot = 0xFFFF;
            one.IsCouncil = false;
        }
    }
    for (const auto& [id, where] : dead)
        Falls(id, where);
    // Men who are trained get a commander as they always did, and where one is missing somebody without men rides over
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = HolderOf(place);
        if (!cHolder || !PostAt(place))
            continue;
        std::vector<Named*> home = AtHome(*cHolder, place);
        Kinds loose{};
        std::vector<Kinds> has = SharesAt(*cHolder, place, home, loose);
        const auto cReady = static_cast<uint32_t>(std::floor(ReadyAt(place)));
        const auto it = m_leaderless.find(place);
        const uint32_t cNeeded = (cReady + BattleSide::kPlatoon - 1) / BattleSide::kPlatoon, cMissing = it == m_leaderless.end() ? 0u : std::min(it->second, cNeeded);
        for (size_t n = home.size(); n < cNeeded - cMissing && Whole(loose); ++n)
        {
            Named& one = Raise(*cHolder, place);
            one.Slot = 0xFFFF;
            Kinds his{};
            Take(loose, his, one.Rule.Most, nullptr);
        }
        home = AtHome(*cHolder, place); // the list has moved
        // Every one of them keeps his number at the place as long as he's there
        std::set<uint32_t> taken;
        for (Named* pOne : home)
        {
            if (pOne->Slot != 0xFFFF && !taken.insert(pOne->Slot).second)
                pOne->Slot = 0xFFFF;
        }
        for (Named* pOne : home)
        {
            for (uint32_t slot = 0; pOne->Slot == 0xFFFF && slot <= home.size(); ++slot)
            {
                if (taken.insert(slot).second)
                    pOne->Slot = slot;
            }
        }
        home = AtHome(*cHolder, place);
        has = SharesAt(*cHolder, place, home, loose);
        std::vector<uint32_t> spare;
        for (size_t i = 0; i < home.size(); ++i)
        {
            home[i]->Men = Whole(has[i]);
            if (!home[i]->Men && !home[i]->IsCouncil && !home[i]->WasTold)
                spare.push_back(home[i]->Id);
        }
        // One who has nobody to lead
        if (!spare.empty() && m_hours >= m_ridesAt)
        {
            for (size_t other = 0; other < BattleRoad::kPlaces; ++other)
            {
                const auto cShort = m_leaderless.find(other);
                if (other == place || HolderOf(other) != *cHolder || cShort == m_leaderless.end() || !cShort->second || ReadyAt(other) < kLoneMen || !BattleRoad::Of(place, other))
                    continue;
                Named& one = *std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return acOne.Id == spare.back(); });
                one.Home = one.At = other;
                one.Slot = 0xFFFF;
                --cShort->second;
                spare.pop_back();
                m_ridesAt = m_hours + kRiseEvery;
                if (m_played.count(one.Side))
                    m_news.push_back(RankOf(one.Side) + " " + one.Name + " rides from " + NameOf(place) + " to " + NameOf(other) + ", there are men without a commander");
                break;
            }
        }
        for (size_t i = kSpare; i < spare.size(); ++i)
            std::erase_if(m_officers, [&](const Named& acOne) { return acOne.Id == spare[i]; });
    }
    SeatCouncils();
}

// One of every city and every large town speaks for it. A side that has few of those hears others too
void War::SeatCouncils() noexcept
{
    for (uint8_t side = 0; side < BattleSide::All().size(); ++side)
    {
        std::vector<size_t> places;
        for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
        {
            if (HolderOf(place) == side && PostAt(place) && (SizeOf(place) == Size::kCity || CityGate::NeedsRam(place)))
                places.push_back(place);
        }
        std::vector<std::pair<double, size_t>> others;
        for (size_t place = 0; places.size() < kCouncil && place < BattleRoad::kPlaces; ++place)
        {
            if (HolderOf(place) == side && PostAt(place) && std::find(places.begin(), places.end(), place) == places.end())
                others.emplace_back(-ReadyAt(place), place);
        }
        std::sort(others.begin(), others.end());
        // Whoever sits there already goes before somebody new
        std::stable_partition(others.begin(), others.end(), [&](const auto& acOne) { return std::any_of(m_officers.begin(), m_officers.end(), [&](const Named& acWho) { return acWho.IsCouncil && acWho.Side == side && acWho.Home == acOne.second && !acWho.Army; }); });
        for (size_t i = 0; places.size() < kCouncil && i < others.size(); ++i)
            places.push_back(others[i].second);
        for (Named& one : m_officers)
        {
            if (one.Side == side && !one.Army && std::find(places.begin(), places.end(), one.Home) == places.end())
                one.IsCouncil = false;
        }
        for (const size_t cPlace : places)
        {
            const std::vector<Named*> cHome = AtHome(side, cPlace);
            const auto cHas = std::find_if(cHome.begin(), cHome.end(), [](const Named* apOne) { return apOne->IsCouncil; });
            for (Named* pOne : cHome)
                pOne->IsCouncil = pOne == (cHas != cHome.end() ? *cHas : cHome.front());
            // He is the one who stands in front of the barracks
            if (Named* pOne = cHome.empty() ? nullptr : cHas != cHome.end() ? *cHas : cHome.front(); pOne && pOne->Slot)
            {
                const uint32_t cWas = pOne->Slot;
                for (Named* pOther : cHome)
                    pOther->Slot = pOther->Slot == 0u ? cWas : pOther->Slot;
                pOne->Slot = 0;
            }
        }
    }
}

// What a leader who plays by himself tells them: a big group for the walls, one of archers and mages behind it, and the others as they come
void War::ArrangeOfficers() noexcept
{
    if (m_hours < m_arrangesAt)
        return;
    m_arrangesAt = m_hours + kArrangesEvery;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const auto cHolder = HolderOf(place);
        if (!cHolder || m_played.count(*cHolder) || BattleSide::All()[*cHolder].Decides)
            continue;
        const std::vector<Named*> cHome = AtHome(*cHolder, place);
        const Kinds cMen = AsKinds(StockAt(place), static_cast<uint32_t>(std::floor(ReadyAt(place))));
        uint32_t melee = 0, ranged = 0;
        for (size_t i = 0; i < cMen.size(); ++i)
        {
            melee += kMelee >> i & 1u ? cMen[i] : 0u;
            ranged += (kRanged & ~kMelee) >> i & 1u ? cMen[i] : 0u;
        }
        for (size_t i = 0; i < cHome.size(); ++i)
        {
            Named& one = *cHome[i];
            if (one.WasTold)
                continue;
            JoinRule rule;
            if (cHome.size() >= 3 && i == 1 && melee >= 40)
                rule.Most = static_cast<uint8_t>(std::min(50u, melee / 2 / kFives * kFives)), rule.Accepts = kMelee;
            else if (cHome.size() >= 3 && i == 2 && ranged >= 10)
                rule.Most = static_cast<uint8_t>(std::clamp(InFives(ranged), 10u, 30u)), rule.Accepts = kRanged;
            one.Rule = rule;
        }
    }
}

// ---- What the others ask ------------------------------------------------------------------------------------------------------

War::Officer War::Describe(const Named& acOne, const Kinds& acHas) const noexcept
{
    Officer officer;
    officer.Id = acOne.Id;
    officer.Side = acOne.Side;
    officer.Name = acOne.Name;
    officer.Title = RankOf(acOne.Side);
    officer.Home = acOne.Home;
    officer.Army = acOne.Army;
    officer.Men = acOne.Army ? acOne.Men : Whole(acHas);
    officer.Has = acHas;
    officer.IsCouncil = acOne.IsCouncil;
    officer.Rule = acOne.Rule;
    officer.Is = !acOne.Army ? Officer::State::kHome : Officer::State::kOut;
    if (const Army* pArmy = acOne.Army ? Find(acOne.Army) : nullptr)
    {
        officer.Is = pArmy->Is == State::kMarch ? Officer::State::kOut : Officer::State::kFights;
        if (acOne.Slot < pArmy->Walk.GetPlatoons().size())
        {
            const BattleSide::Mix& mix = pArmy->Walk.GetPlatoons()[acOne.Slot].Mix;
            officer.Has = AsKinds(WarMix::IsEmpty(mix) ? pArmy->Mix : mix, officer.Men);
        }
    }
    return officer;
}

std::vector<War::Officer> War::OfficersOf(uint8_t aSide) const noexcept
{
    std::vector<Officer> all;
    War& self = const_cast<War&>(*this); // AtHome gives those who may be changed, nobody does here
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const std::vector<Named*> cHome = self.AtHome(aSide, place);
        Kinds loose{};
        const std::vector<Kinds> cHas = cHome.empty() ? std::vector<Kinds>{} : SharesAt(aSide, place, cHome, loose);
        for (size_t i = 0; i < cHome.size(); ++i)
            all.push_back(Describe(*cHome[i], cHas[i]));
    }
    for (const Named& one : m_officers)
    {
        if (one.Side == aSide && one.Army)
            all.push_back(Describe(one, {}));
    }
    return all;
}

std::optional<War::Officer> War::FindOfficer(uint32_t aId) const noexcept
{
    const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return acOne.Id == aId; });
    if (it == m_officers.end())
        return std::nullopt;
    if (it->Army)
        return Describe(*it, {});
    const std::vector<Named*> cHome = const_cast<War&>(*this).AtHome(it->Side, it->Home);
    Kinds loose{};
    const std::vector<Kinds> cHas = SharesAt(it->Side, it->Home, cHome, loose);
    for (size_t i = 0; i < cHome.size(); ++i)
    {
        if (cHome[i]->Id == aId)
            return Describe(*it, cHas[i]);
    }
    return std::nullopt;
}

uint32_t War::OfficerNumber(uint32_t aArmy, size_t aPlace, uint32_t aPlatoon) const noexcept
{
    const auto cHolder = !aArmy && aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return acOne.Slot == aPlatoon && (aArmy ? acOne.Army == aArmy : cHolder && !acOne.Army && acOne.Side == *cHolder && acOne.Home == aPlace); });
    return it == m_officers.end() ? 0u : it->Id;
}

std::string War::OfficerName(uint32_t aId) const noexcept
{
    const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return acOne.Id == aId; });
    return it == m_officers.end() ? std::string{} : RankOf(it->Side) + " " + it->Name;
}

std::optional<War::Officer> War::OfficerIn(uint32_t aArmy, uint32_t aPlatoon) const noexcept
{
    return FindOfficer(aArmy ? OfficerNumber(aArmy, BattleRoad::kPlaces, aPlatoon) : 0u);
}

std::optional<War::Officer> War::OfficerAt(size_t aPlace, uint32_t aPlatoon) const noexcept
{
    return FindOfficer(OfficerNumber(0, aPlace, aPlatoon));
}

namespace
{
// "c12"
uint32_t NumberOf(const std::string& acWho) noexcept
{
    uint32_t number = 0;
    if (acWho.size() < 2 || acWho[0] != 'c')
        return 0;
    const auto [pEnd, error] = std::from_chars(acWho.data() + 1, acWho.data() + acWho.size(), number);
    return error == std::errc{} && pEnd == acWho.data() + acWho.size() ? number : 0;
}
} // namespace

War::JoinRule War::RuleOf(const std::string& acWho) const noexcept
{
    if (const auto it = m_joins.find(acWho); it != m_joins.end())
        return it->second;
    const uint32_t cNumber = NumberOf(acWho);
    const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return cNumber && acOne.Id == cNumber; });
    if (it != m_officers.end())
        return it->Rule;
    JoinRule rule;
    rule.Most = 50;
    rule.Join = false; // nobody comes to a player who hasn't asked for it
    return rule;
}

bool War::SetRule(const std::string& acWho, const JoinRule& acRule) noexcept
{
    JoinRule rule = acRule;
    rule.Most = static_cast<uint8_t>(std::clamp<uint32_t>(InFives(rule.Most), 5u, 50u));
    rule.Accepts &= 0x1FF;
    if (!rule.Accepts)
        rule.Accepts = 0x1FF;
    for (uint16_t& want : rule.Want)
        want = std::min<uint16_t>(want, 50);
    const uint32_t cNumber = NumberOf(acWho);
    const auto it = std::find_if(m_officers.begin(), m_officers.end(), [&](const Named& acOne) { return cNumber && acOne.Id == cNumber; });
    if (it != m_officers.end())
    {
        it->Rule = rule;
        it->WasTold = true;
        return true;
    }
    // A player who isn't there any more has none, a name like that of a commander who is dead neither
    if (acWho.empty() || cNumber || acWho.find_first_of(" \t\r\n") != std::string::npos)
        return false;
    m_joins[acWho] = rule;
    return true;
}

War::Allotted War::Allot(uint8_t aSide, const Kinds& acWanted, uint32_t aMost, float aX, float aY) noexcept
{
    Allotted got;
    if (aSide >= BattleSide::All().size() || !aMost)
        return got;
    Kinds wanted = acWanted;
    if (!Whole(wanted))
        wanted.fill(std::numeric_limits<uint16_t>::max());
    double least = 0.;
    for (size_t place = 0; place < BattleRoad::kPlaces; ++place)
    {
        const BattleMuster* pPost = HolderOf(place) == aSide && !IsThreatened(place) && !IsUnderSiege(place) ? PostAt(place) : nullptr;
        if (!pPost)
            continue;
        const auto cAt = BattleRoad::Of(BattleRoad::kRounds + (pPost - BattleMuster::All().data()), 0);
        if (!cAt)
            continue;
        const auto cThere = cAt->At(0.);
        const double cFar = std::hypot(cThere.X - aX, cThere.Y - aY);
        if (got.Count && cFar >= least)
            continue;
        const Kinds cMen = PickMen(aSide, place, wanted, std::min<double>(aMost, WhoCanGo(aSide, place)));
        if (const uint32_t cCount = Whole(cMen))
            got = {cMen, place, cCount}, least = cFar;
    }
    if (got.Count)
        TakeMen(aSide, got.From, got.Count, got.Men);
    return got;
}

bool War::IsUnderSiege(size_t aPlace) const noexcept
{
    return std::any_of(m_armies.begin(), m_armies.end(), [&](const Army& acArmy) { return acArmy.To == aPlace && acArmy.Why == Purpose::kAttack && acArmy.Is == State::kSiege; });
}

bool War::TakeOut(uint8_t aSide, size_t aPlace, size_t aKind) noexcept
{
    if (aSide >= BattleSide::All().size() || aPlace >= BattleRoad::kPlaces || aKind >= WarMix::kKinds || HolderOf(aPlace) != aSide)
        return false;
    if (ReadyAt(aPlace) >= 1.)
    {
        Kinds one{};
        one[aKind] = 1;
        TakeMen(aSide, aPlace, 1, one);
        return true;
    }
    if (City* pTown = TownAt(aPlace); pTown && pTown->Guards >= 1.)
    {
        pTown->Guards -= 1.;
        return true;
    }
    return false;
}

void War::TakeIn(uint8_t aSide, size_t aPlace, const BattleSide::Mix& acMix, double aMen) noexcept
{
    if (aSide < BattleSide::All().size() && aMen >= 1.)
        GoHome(aSide, aMen, aPlace, acMix);
}

void War::Lend(uint8_t aSide, size_t aKind) noexcept
{
    if (aKind < WarMix::kKinds)
        ++m_lent[aSide][aKind];
}

bool War::Rejoin(uint32_t aArmy) noexcept
{
    Army* pArmy = Find(aArmy);
    if (!pArmy || (pArmy->Is != State::kMarch && pArmy->Is != State::kSiege) || !pArmy->Walk.Rejoin())
        return false;
    if (pArmy->Left)
        ++*pArmy->Left;
    return true;
}

void War::Unlend(uint8_t aSide, size_t aKind) noexcept
{
    if (const auto it = m_lent.find(aSide); it != m_lent.end() && aKind < WarMix::kKinds && it->second[aKind])
        --it->second[aKind];
}

void War::GiveLead(uint8_t aSide, const std::string& acAccount) noexcept
{
    if (aSide >= BattleSide::All().size() || WhoLeads(aSide) == acAccount)
        return;
    // Nobody leads two sides
    std::erase_if(m_ledBy, [&](const auto& acOne) { return acOne.first == aSide || (!acAccount.empty() && acOne.second == acAccount); });
    if (acAccount.empty())
    {
        m_news.push_back(TitleOf(aSide) + " leads " + BattleSide::All()[aSide].cpName + " again");
        return;
    }
    m_ledBy[aSide] = acAccount;
    m_commands[acAccount] = aSide;
    m_played.insert(aSide);
    m_news.push_back(acAccount + " leads " + BattleSide::All()[aSide].cpName + " now");
}

std::string War::WhoLeads(uint8_t aSide) const noexcept
{
    const auto it = m_ledBy.find(aSide);
    return it == m_ledBy.end() ? std::string{} : it->second;
}

bool War::IsPlayed(uint8_t aSide) const noexcept
{
    return m_played.count(aSide) != 0;
}

// Just these, with the men they have: nothing else of the order says how many
War::Command War::WithOfficers(const Command& acCommand) const noexcept
{
    Command command = acCommand;
    if (command.Officers.empty() || command.Side >= BattleSide::All().size())
        return command;
    std::vector<uint32_t> there;
    Kinds men{};
    for (const uint32_t cId : command.Officers)
    {
        const auto cOne = FindOfficer(cId);
        if (!cOne || cOne->Side != command.Side || cOne->Army || cOne->Home != command.From || std::find(there.begin(), there.end(), cId) != there.end())
            continue;
        there.push_back(cId);
        for (size_t i = 0; i < men.size(); ++i)
            men[i] += cOne->Has[i];
    }
    command.Officers = std::move(there);
    if (Whole(men))
    {
        command.Men = men;
        command.Count = static_cast<uint16_t>(Whole(men));
    }
    return command;
}

void War::LoseCommanders(size_t aPost, const std::vector<uint32_t>& acPlatoons) noexcept
{
    if (aPost >= BattleMuster::All().size() || acPlatoons.empty())
        return;
    const size_t cPlace = BattleMuster::All()[aPost].Hold;
    for (const uint32_t cPlatoon : acPlatoons)
        LoseCommanderAt(cPlace, cPlatoon);
}

void War::LoseCommanderAt(size_t aPlace, std::optional<uint32_t> aPlatoon) noexcept
{
    const auto cHolder = aPlace < BattleRoad::kPlaces ? HolderOf(aPlace) : std::nullopt;
    if (!cHolder)
        return;
    ++m_leaderless[aPlace];
    const std::vector<Named*> cHome = AtHome(*cHolder, aPlace);
    if (cHome.empty())
        return;
    // Where they fight for the place nobody knows which of them it was: the one who speaks for it is the last
    const auto it = std::find_if(cHome.begin(), cHome.end(), [&](const Named* apOne) { return aPlatoon && apOne->Slot == *aPlatoon; });
    Falls((it != cHome.end() ? *it : cHome.back())->Id, aPlace);
}

// ---- What is kept -------------------------------------------------------------------------------------------------------------

std::string War::OfficersAsText(const std::function<std::string(size_t)>& acWord) const noexcept
{
    const auto& sides = BattleSide::All();
    const auto cList = [](const Kinds& acMen) {
        std::string text;
        for (const uint16_t cOne : acMen)
            text += (text.empty() ? "" : ",") + std::to_string(cOne);
        return text;
    };
    const auto cRule = [&](const JoinRule& acRule) { return std::to_string(acRule.Most) + " " + std::to_string(acRule.Accepts) + (acRule.Join ? " 1 " : " 0 ") + cList(acRule.Want); };
    std::string text = "officers " + std::to_string(m_lastOfficer) + "\n";
    for (const Named& one : m_officers)
    {
        if (one.Home < BattleRoad::kPlaces)
            text += "officer " + std::to_string(one.Id) + " " + sides[one.Side].cpKey + " " + acWord(one.Home) + " " + std::to_string(one.Army) + " " + std::to_string(one.Slot) + " " + std::to_string(one.Men) + " " + cRule(one.Rule) + (one.IsCouncil ? " 1" : " 0") + (one.WasTold ? " 1 " : " 0 ") + one.Name + "\n";
    }
    for (const auto& [account, rule] : m_joins)
        text += "joins " + account + " " + cRule(rule) + "\n";
    for (const auto& [side, account] : m_ledBy)
        text += std::string("ledby ") + sides[side].cpKey + " " + account + "\n";
    for (const auto& [side, men] : m_lent)
    {
        if (Whole(men) && side < sides.size())
            text += std::string("lent ") + sides[side].cpKey + " " + cList(men) + "\n";
    }
    return text;
}

bool War::ReadOfficers(const std::vector<std::string>& acWord, const std::function<size_t(const std::string&)>& acPlace, const std::function<std::optional<uint8_t>(const std::string&)>& acSide) noexcept
{
    const auto cNumber = [](const std::string& acText) {
        uint32_t number = 0;
        std::from_chars(acText.data(), acText.data() + acText.size(), number);
        return number;
    };
    const auto cList = [&](const std::string& acText) {
        Kinds men{};
        std::istringstream text(acText);
        std::string part;
        for (size_t i = 0; i < men.size() && std::getline(text, part, ','); ++i)
            men[i] = static_cast<uint16_t>(std::min(cNumber(part), 60000u));
        return men;
    };
    const auto cRule = [&](size_t aFrom) {
        JoinRule rule;
        rule.Most = static_cast<uint8_t>(std::clamp(cNumber(acWord[aFrom]), 5u, 50u));
        rule.Accepts = static_cast<uint16_t>(cNumber(acWord[aFrom + 1]) & 0x1FF);
        rule.Accepts = rule.Accepts ? rule.Accepts : 0x1FF;
        rule.Join = acWord[aFrom + 2] == "1";
        rule.Want = cList(acWord[aFrom + 3]);
        return rule;
    };
    const std::string& what = acWord[0];
    if (what == "officers" && acWord.size() >= 2)
        m_lastOfficer = std::max(m_lastOfficer, cNumber(acWord[1]));
    else if (what == "officer" && acWord.size() >= 14)
    {
        const auto cSide = acSide(acWord[2]);
        const size_t cHome = acPlace(acWord[3]);
        if (!cSide || cHome >= BattleRoad::kPlaces)
            return true;
        Named& one = m_officers.emplace_back();
        one.Id = cNumber(acWord[1]);
        one.Side = *cSide;
        one.Home = one.At = cHome;
        one.Army = cNumber(acWord[4]);
        one.Slot = cNumber(acWord[5]);
        one.Men = std::min(cNumber(acWord[6]), 50u);
        one.Rule = cRule(7);
        one.IsCouncil = acWord[11] == "1";
        one.WasTold = acWord[12] == "1";
        for (size_t i = 13; i < acWord.size(); ++i)
            one.Name += (i > 13 ? " " : "") + acWord[i];
        m_lastOfficer = std::max(m_lastOfficer, one.Id);
    }
    else if (what == "joins" && acWord.size() >= 6)
        m_joins[acWord[1]] = cRule(2);
    else if (what == "ledby" && acWord.size() >= 3)
    {
        if (const auto cSide = acSide(acWord[1]))
            m_ledBy[*cSide] = acWord[2];
    }
    else if (what == "lent" && acWord.size() >= 3)
    {
        // Whoever was out with a player when the server went down is at home again
        const Kinds cMen = cList(acWord[2]);
        if (const auto cSide = acSide(acWord[1]); cSide && Whole(cMen))
            m_back.emplace_back(*cSide, cMen);
    }
    else
        return false;
    return true;
}

void War::AfterReading() noexcept
{
    for (const auto& [side, men] : std::exchange(m_back, {}))
        TakeIn(side, SeatOf(side), AsMix(men), Whole(men));
    // An army that wasn't there any more, or can't be read
    for (Named& one : m_officers)
    {
        const Army* pArmy = one.Army ? Find(one.Army) : nullptr;
        if (one.Army && (!pArmy || pArmy->Side != one.Side))
            one.Army = 0, one.Slot = 0xFFFF;
    }
    if (!m_rules.Posts.IsOn)
        return;
    for (Army& army : m_armies)
        NameThem(army);
    KeepOfficers();
}
