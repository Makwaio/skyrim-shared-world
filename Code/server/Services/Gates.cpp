#include "Gates.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace
{
constexpr double kArm = 5.;      // seconds of a player's strength saved up, so a slow heavy blow counts as much as many quick ones
constexpr double kBehind = 700.; // a ram behind the one in front
constexpr double kAside = 550.;  // how far one rolls back from the open gate
constexpr double kCrew = 300.;   // seconds without anybody at work, then it goes on by itself

// Blade, greatsword, axe, blunt, arrow, spell, fire, hand
constexpr std::array<double, static_cast<size_t>(Gates::Hit::kCount)> kOnGate{0.6, 0.8, 1.2, 1.3, 0.4, 0.8, 1.0, 0.2};
constexpr std::array<double, static_cast<size_t>(Gates::Hit::kCount)> kOnRam{0.6, 0.8, 1.0, 0.9, 0.15, 0.8, 2.0, 0.2};
constexpr double kMostOnRam = 120.;

double Clean(double aValue, double aMost) noexcept
{
    return std::isfinite(aValue) ? std::clamp(aValue, 0., aMost) : 0.;
}
} // namespace

Gates::Gates(uint32_t aSeed) noexcept
    : m_gates(CityGate::All().size())
    , m_lastRam(aSeed)
{
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        if (CityGate::All()[i].IsWall) // that's how it always is
            m_gates[i].Is = State::kShut;
    }
}

const Gates::Place& Gates::At(size_t aPlace) const noexcept
{
    static const Place s_nothing{};
    const auto it = m_places.find(aPlace);
    return it == m_places.end() ? s_nothing : it->second;
}

bool Gates::Has(size_t aPlace) const noexcept
{
    const auto cGates = CityGate::Of(aPlace);
    return m_rules.IsOn && std::any_of(cGates.begin(), cGates.end(), [&](const CityGate& acGate) { return m_gates[acGate.GetIndex()].IsThere; });
}

bool Gates::IsShut(size_t aPlace) const noexcept
{
    const auto cGates = CityGate::Of(aPlace);
    const auto cWalls = CityGate::WallsOf(aPlace);
    if (std::any_of(cWalls.begin(), cWalls.end(), [&](const CityGate& acWall) { return m_gates[acWall.GetIndex()].Is == State::kBroken; }))
        return false; // there's a hole in the wall
    return Has(aPlace) && std::all_of(cGates.begin(), cGates.end(), [&](const CityGate& acGate) {
        const Gate& gate = m_gates[acGate.GetIndex()];
        return !gate.IsThere || gate.Is == State::kShut;
    });
}

double Gates::WallsOf(size_t aPlace, double aUsual) const noexcept
{
    if (!Has(aPlace))
        return aUsual;
    return IsShut(aPlace) ? m_rules.Walls : 1.;
}

void Gates::Set(size_t aGate, State aState, Whose aBy) noexcept
{
    Gate& gate = m_gates[aGate];
    const State cBefore = gate.Is;
    gate.By = aState == State::kShut ? aBy : Whose::kNobody;
    if (cBefore == aState)
        return;
    gate.Is = aState;
    gate.Since = 0.;
    const size_t cPlace = CityGate::All()[aGate].Place;
    if (aState == State::kBroken)
    {
        gate.Health = 0.;
        EndRams(aGate);
    }
    m_news.push_back({cBefore == State::kBroken ? What::kRebuilt : aState == State::kShut ? What::kShut : aState == State::kOpen ? What::kOpened : What::kBroken, cPlace, aGate, 0, aBy == Whose::kGuards});
}

bool Gates::Shut(size_t aPlace, Whose aBy) noexcept
{
    if (const auto it = m_places.find(aPlace); it != m_places.end())
        it->second.Waits = false;
    bool isAny = false;
    if (!m_rules.IsOn)
        return false;
    for (const CityGate& acGate : CityGate::Of(aPlace))
    {
        const size_t cGate = acGate.GetIndex();
        Gate& gate = m_gates[cGate];
        if (!gate.IsThere || gate.Is == State::kBroken)
            continue;
        isAny = true;
        // What the leader said counts for longer, the guards don't take that back
        Set(cGate, State::kShut, gate.Is == State::kShut && gate.By == Whose::kLeader ? Whose::kLeader : aBy);
        if (aBy == Whose::kLeader)
            gate.Since = 0.;
    }
    return isAny;
}

bool Gates::Open(size_t aPlace) noexcept
{
    if (const auto it = m_places.find(aPlace); it != m_places.end())
        it->second.Waits = it->second.IsManned = false; // somebody wants them open: that stands
    bool isAny = false;
    for (const CityGate& acGate : CityGate::Of(aPlace))
    {
        const size_t cGate = acGate.GetIndex();
        if (!m_gates[cGate].IsThere || m_gates[cGate].Is == State::kBroken)
            continue;
        isAny = true;
        Set(cGate, State::kOpen, Whose::kNobody);
    }
    return isAny;
}

void Gates::Ring(size_t aPlace) noexcept
{
    Place& place = m_places[aPlace];
    if (place.Rings <= 0.)
        m_news.push_back({What::kRang, aPlace, CityGate::All().size()});
    place.Rings = m_rules.Rings;
    // The soldiers come in first, the gates shut behind them
    if (!place.Waits && !CityGate::Of(aPlace).empty() && !IsShut(aPlace))
    {
        place.Waits = true;
        place.Waited = 0.;
    }
}

std::vector<size_t> Gates::Waiting() const noexcept
{
    std::vector<size_t> places;
    for (const auto& [place, one] : m_places)
        if (one.Waits)
            places.push_back(place);
    return places;
}

std::vector<size_t> Gates::Manned() const noexcept
{
    std::vector<size_t> places;
    for (const auto& [place, one] : m_places)
        if (one.IsManned)
            places.push_back(place);
    return places;
}

void Gates::ShutNow(size_t aPlace) noexcept
{
    const auto it = m_places.find(aPlace);
    if (it == m_places.end() || !it->second.Waits)
        return;
    it->second.Waits = false;
    it->second.IsManned = Shut(aPlace, Whose::kGuards);
}

void Gates::Keep(size_t aPlace) noexcept
{
    if (const auto it = m_places.find(aPlace); it != m_places.end())
        it->second.Quiet = 0.;
}

void Gates::Take(size_t aGate, double aAmount) noexcept
{
    Gate& gate = m_gates[aGate];
    if (!gate.IsThere || gate.Is != State::kShut || aAmount <= 0.)
        return;
    gate.Hurt = 0.;
    gate.Health -= aAmount / HoldsOf(aGate);
    if (gate.Health <= 1e-6)
        Set(aGate, State::kBroken, Whose::kNobody);
}

double Gates::Strike(size_t aGate, const std::string& acAccount, Hit aWith, double aDamage) noexcept
{
    if (aGate >= m_gates.size() || aWith >= Hit::kCount || !m_gates[aGate].IsThere || m_gates[aGate].Is != State::kShut)
        return 0.;
    auto [it, isNew] = m_arms.try_emplace(acAccount);
    if (isNew)
        it->second.Left = m_rules.PerPlayer * kArm;
    const double cDoes = std::min(Clean(aDamage * kOnGate[static_cast<size_t>(aWith)], m_rules.OneHit), it->second.Left);
    it->second.Left -= cDoes;
    it->second.Ago = 0.;
    m_gates[aGate].Grudges[acAccount] = 0.;
    Take(aGate, cDoes * Bites(aGate));
    return cDoes * Bites(aGate);
}

double Gates::Bites(size_t aGate) const noexcept
{
    return CityGate::All()[aGate].IsWall || (m_rules.HasRams && CityGate::NeedsRam(CityGate::All()[aGate].Place)) ? m_rules.ByHand : 1.;
}

void Gates::Hack(size_t aGate, uint32_t aMen, double aSeconds) noexcept
{
    Take(aGate, std::min(aMen, m_rules.Most) * m_rules.PerMan * aSeconds * Bites(aGate));
}

bool Gates::MayMend(size_t aGate) const noexcept
{
    const Gate& gate = m_gates[aGate];
    const Place& place = At(CityGate::All()[aGate].Place);
    return gate.IsThere && gate.Health < 1. && !place.IsFight && std::min(place.Quiet, gate.Hurt) > m_rules.Quiet;
}

void Gates::Mend(size_t aGate, double aPart) noexcept
{
    Gate& gate = m_gates[aGate];
    m_places[CityGate::All()[aGate].Place].Crew = 0.;
    if (gate.Health >= 1. || aPart <= 0.)
        return;
    gate.Health = std::min(1., gate.Health + aPart);
    if (gate.Is == State::kBroken && gate.Health >= 1. - 1e-6)
    {
        gate.Health = 1.;
        Set(aGate, CityGate::All()[aGate].IsWall ? State::kShut : State::kOpen, Whose::kNobody);
    }
}

bool Gates::MayPass(size_t aGate, const std::string& acAccount, bool aIsInside, bool aIsEnemy) const noexcept
{
    if (aGate >= m_gates.size() || m_gates[aGate].Is != State::kShut)
        return false;
    return aIsInside || (!aIsEnemy && !m_gates[aGate].Grudges.count(acAccount));
}

uint32_t Gates::Bring(size_t aPlace, uint8_t aSide, int aTo) noexcept
{
    if (!m_rules.HasRams)
        return 0;
    // To the gate the road leads to. Where there's a weak stretch of wall every third ram goes for that, and so does the second of two
    const auto cCanCome = [&](const CityGate& acGate) { const Gate& gate = m_gates[acGate.GetIndex()]; return acGate.Way.size() > 1 && gate.IsThere && gate.Is != State::kBroken; };
    const auto cComeTo = [&](const CityGate& acGate) { return std::count_if(m_rams.begin(), m_rams.end(), [&](const Ram& acRam) { return acRam.Gate == acGate.GetIndex() && acRam.Is < Ram::Doing::kDone; }); };
    const auto cGates = CityGate::Of(aPlace), cWalls = CityGate::WallsOf(aPlace);
    const auto cGateHere = std::find_if(cGates.begin(), cGates.end(), cCanCome);
    const CityGate* pTo = cGateHere == cGates.end() ? nullptr : &*cGateHere;
    const auto cTheirs = std::find_if(cGates.begin(), cGates.end(), [&](const CityGate& acGate) { return acGate.Number == aTo; });
    for (const CityGate& acGate : cTheirs == cGates.end() ? std::span<const CityGate>{} : cGates)
    {
        const auto cOff = [&](const CityGate& acOther) { return std::hypot(acOther.At.X - cTheirs->At.X, acOther.At.Y - cTheirs->At.Y); };
        if (cCanCome(acGate) && cOff(acGate) < cOff(*pTo))
            pTo = &acGate;
    }
    for (const CityGate& acWall : cWalls)
    {
        if (cCanCome(acWall) && !cComeTo(acWall) && (!pTo || !pTo->IsWall) && (!pTo || cComeTo(*pTo) || (m_lastRam + 1) % 3 == 0))
            pTo = &acWall;
    }
    if (pTo)
    {
        const size_t cGate = pTo->GetIndex();
        Ram& ram = m_rams.emplace_back();
        ram.Id = ++m_lastRam;
        ram.Side = aSide;
        ram.Gate = cGate;
        ram.Next = m_rules.Every / 2.;
        m_places[aPlace].Quiet = 0.;
        return ram.Id;
    }
    return 0;
}

Gates::Ram* Gates::FindRam(uint32_t aId) noexcept
{
    const auto it = std::find_if(m_rams.begin(), m_rams.end(), [&](const Ram& acRam) { return acRam.Id == aId; });
    return it == m_rams.end() ? nullptr : &*it;
}

void Gates::SetHands(uint32_t aRam, uint32_t aHands) noexcept
{
    Ram* pRam = FindRam(aRam);
    if (!pRam)
        return;
    pRam->Hands = aHands;
    if (aHands)
        m_places[CityGate::All()[pRam->Gate].Place].Quiet = 0.;
}

void Gates::Roll(uint32_t aRam, double aWay) noexcept
{
    if (Ram* pRam = FindRam(aRam); pRam && pRam->Is == Ram::Doing::kRolls)
        pRam->Way = std::clamp(aWay, 0., pRam->IsIn ? CityGate::All()[pRam->Gate].Whole() : CityGate::All()[pRam->Gate].Length());
}

void Gates::TakeRam(uint32_t aRam, double aAmount) noexcept
{
    Ram* pRam = FindRam(aRam);
    if (!pRam || pRam->Is == Ram::Doing::kWreck || aAmount <= 0.)
        return;
    pRam->Health -= aAmount / m_rules.Ram;
    if (pRam->Health > 1e-6)
        return;
    pRam->Health = 0.;
    pRam->Speed = 0.;
    pRam->Is = Ram::Doing::kWreck;
    pRam->Since = 0.;
    m_news.push_back({What::kRamLost, CityGate::All()[pRam->Gate].Place, pRam->Gate, pRam->Side});
}

double Gates::StrikeRam(uint32_t aRam, Hit aWith, double aDamage) noexcept
{
    const Ram* pRam = FindRam(aRam);
    if (!pRam || aWith >= Hit::kCount || pRam->Is == Ram::Doing::kWreck)
        return 0.;
    const double cDoes = Clean(aDamage * kOnRam[static_cast<size_t>(aWith)], kMostOnRam);
    TakeRam(aRam, cDoes);
    return cDoes;
}

bool Gates::GoesIn(size_t aGate) const noexcept
{
    const CityGate& cGate = CityGate::All()[aGate];
    return !cGate.On.empty() && At(cGate.Place).HasHouse;
}

// It has done its work, or the gate stands open anyway. When there's a barracks behind it, it goes on to that
void Gates::EndRams(size_t aGate) noexcept
{
    if (GoesIn(aGate))
        return;
    for (Ram& ram : m_rams)
    {
        if (ram.Gate != aGate || ram.Is == Ram::Doing::kWreck || ram.Is == Ram::Doing::kDone)
            continue;
        ram.Is = Ram::Doing::kDone;
        ram.Since = 0.;
    }
}

void Gates::Watch(size_t aPlace, double aComesIn, bool aIsFight) noexcept
{
    if (!Has(aPlace))
        return;
    Place& place = m_places[aPlace];
    place.IsFight = aIsFight;
    if (aComesIn > m_rules.ShutsAt && !aIsFight)
        return;
    place.Quiet = 0.;
    // Once for every threat. Whoever has them opened again in the middle of it has his reasons
    if (std::exchange(place.IsWarned, true))
    {
        // Still coming in, and the enemy is here now: no more waiting
        if (place.Waits && (aIsFight || aComesIn < m_rules.AtOnce))
            ShutNow(aPlace);
        return;
    }
    Ring(aPlace);
    if (aIsFight || aComesIn < m_rules.AtOnce)
    {
        place.Waits = false;
        Shut(aPlace, Whose::kGuards);
    }
}

void Gates::Tick(double aSeconds) noexcept
{
    const auto cGates = CityGate::All();
    for (const size_t cPlace : Waiting())
    {
        if ((m_places[cPlace].Waited += aSeconds) >= m_rules.ComeIn) // whoever isn't in by now stays out
            ShutNow(cPlace);
    }
    for (auto& [_, place] : m_places)
    {
        place.Rings = std::max(0., place.Rings - aSeconds);
        place.Quiet = std::min(kNever, place.Quiet + aSeconds);
        place.Crew = std::min(kNever, place.Crew + aSeconds);
        if (place.Quiet > m_rules.OpensAfter)
            place.IsWarned = false;
    }
    for (auto& [_, arm] : m_arms)
    {
        arm.Left = std::min(m_rules.PerPlayer * kArm, arm.Left + m_rules.PerPlayer * aSeconds);
        arm.Ago += aSeconds;
    }
    std::erase_if(m_arms, [](const auto& acArm) { return acArm.second.Ago > 2. * kArm; });
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        Gate& gate = m_gates[i];
        const Place& place = At(cGates[i].Place);
        gate.Since += aSeconds;
        gate.Hurt = std::min(kNever, gate.Hurt + aSeconds);
        for (auto& [_, ago] : gate.Grudges)
            ago += aSeconds;
        std::erase_if(gate.Grudges, [&](const auto& acOne) { return acOne.second > m_rules.Grudge; });
        // Somebody who hits it keeps it shut as well as an army does
        const double cQuiet = std::min(place.Quiet, gate.Hurt);
        if (!cGates[i].IsWall && gate.Is == State::kShut && cQuiet > m_rules.OpensAfter && (gate.By == Whose::kLeader ? gate.Since > m_rules.Obeys && cQuiet > m_rules.Obeys : gate.Since > m_rules.OpensAfter))
            Set(i, State::kOpen, Whose::kNobody);
        if (gate.Health < 1. && !place.IsFight && cQuiet > m_rules.Quiet && place.Crew > kCrew)
        {
            Mend(i, aSeconds / m_rules.Rebuilds);
            m_places[cGates[i].Place].Crew = kNever;
        }
    }
    if (!m_rules.HasRams)
        m_rams.clear(); // switched off with some still on the road
    std::map<size_t, double> ahead; // where the one in front stands, by gate
    for (Ram& ram : m_rams)
    {
        ram.Since += aSeconds;
        const CityGate& cGate = cGates[ram.Gate];
        if (ram.Is < Ram::Doing::kDone && !ram.IsIn && ram.Way >= cGate.Length() - 1. && m_gates[ram.Gate].Is != State::kShut && GoesIn(ram.Gate))
        {
            ram.IsIn = true;
            ram.Next = m_rules.Every / 2.;
        }
        if (ram.Is < Ram::Doing::kDone && ram.IsIn && !GoesIn(ram.Gate)) // that's in ruins, or theirs
        {
            ram.Is = Ram::Doing::kDone;
            ram.Since = 0.;
        }
        const double cEnd = ram.IsIn ? cGate.Whole() : cGate.Length();
        if (ram.Is == Ram::Doing::kWreck)
            continue;
        if (ram.Is == Ram::Doing::kDone)
        {
            const double cBack = std::max(0., cEnd - (ram.IsIn ? kAside / 2. : kAside));
            ram.Speed = ram.Way > cBack ? -m_rules.Slow : 0.;
            if (ram.Speed < 0.) // one that never got there stays where it is
                ram.Way = std::max(cBack, ram.Way + ram.Speed * aSeconds);
            continue;
        }
        const auto it = ahead.find(ram.Gate);
        const double cTo = it == ahead.end() ? cEnd : std::clamp(it->second - kBehind, 0., cEnd);
        const double cPart = m_rules.Best > m_rules.Pushers ? std::clamp((static_cast<double>(ram.Hands) - m_rules.Pushers) / (m_rules.Best - m_rules.Pushers), 0., 1.) : 1.;
        const bool cMoves = ram.Hands >= m_rules.Pushers;
        ram.Speed = cMoves && ram.Way < cTo ? m_rules.Slow + (m_rules.Fast - m_rules.Slow) * cPart : 0.;
        ram.Way = std::max(ram.Way, std::min(cTo, ram.Way + ram.Speed * aSeconds));
        ahead[ram.Gate] = ram.Way;
        const auto cHead = [&]
        {
            constexpr double kHeadAhead = 320.; // from its middle
            float turn = 0.f;
            CityGate::Point head = cGate.Along(ram.Way, &turn);
            head.X += static_cast<int32_t>(std::sin(turn) * kHeadAhead);
            head.Y += static_cast<int32_t>(std::cos(turn) * kHeadAhead);
            return head;
        };
        if (ram.Speed > 0.)
            m_rolled.push_back({cGate.Place, ram.Side, 0., cHead()});
        const bool cIsAtGate = ram.Way >= cEnd - 1.;
        ram.Is = cIsAtGate ? Ram::Doing::kStrikes : Ram::Doing::kRolls;
        if (!cIsAtGate)
            continue;
        ram.Speed = 0.;
        if (ram.IsIn)
        {
            if (cMoves)
                ram.Next -= aSeconds;
            while (cMoves && ram.Next <= 0.)
            {
                ram.Next += m_rules.Every;
                ++ram.Blows;
                m_houseBlows.push_back({cGate.Place, ram.Side, m_rules.Blow, cHead()});
            }
            continue;
        }
        if (m_gates[ram.Gate].Is != State::kShut)
        {
            if (m_gates[ram.Gate].Is == State::kBroken)
                ram.Is = Ram::Doing::kDone, ram.Since = 0.;
            continue;
        }
        if (cMoves)
            ram.Next -= aSeconds;
        while (cMoves && ram.Next <= 0.)
        {
            ram.Next += m_rules.Every;
            ++ram.Blows;
            Take(ram.Gate, m_rules.Blow); // may end it
        }
    }
    std::erase_if(m_rams, [&](const Ram& acRam) {
        const Place& place = At(cGates[acRam.Gate].Place);
        if (acRam.Is == Ram::Doing::kWreck)
            return acRam.Since > m_rules.Leaves;
        const bool cIsLeft = !place.IsFight && place.Quiet > m_rules.Quiet / 2.;
        if (cIsLeft)
            m_news.push_back({What::kRamLeft, cGates[acRam.Gate].Place, acRam.Gate, acRam.Side});
        return cIsLeft;
    });
}

std::vector<Gates::News> Gates::TakeNews() noexcept
{
    return std::exchange(m_news, {});
}

// Only what isn't as it always is. Gates go by their place and number, the table may get longer
std::string Gates::Write() const noexcept
{
    std::ostringstream text;
    text << std::setprecision(6);
    for (size_t i = 0; i < m_gates.size(); ++i)
    {
        const Gate& gate = m_gates[i];
        if (gate.Is == (CityGate::All()[i].IsWall ? State::kShut : State::kOpen) && gate.Health >= 1.)
            continue;
        const CityGate& cGate = CityGate::All()[i];
        text << "gate " << +cGate.Place << ' ' << +cGate.Number << ' ' << static_cast<int>(gate.Is) << ' ' << static_cast<int>(gate.By) << ' ' << gate.Health << ' ' << std::min(gate.Since, 1e6) << '\n';
    }
    for (const size_t cPlace : m_raised)
        text << "raised " << cPlace << '\n';
    for (const Ram& ram : m_rams)
    {
        const CityGate& cGate = CityGate::All()[ram.Gate];
        if (ram.Is < Ram::Doing::kDone)
            text << "ram " << ram.Id << ' ' << +ram.Side << ' ' << +cGate.Place << ' ' << +cGate.Number << ' ' << ram.Health << ' ' << ram.Way << '\n';
    }
    return text.str();
}

void Gates::Read(const std::string& acText) noexcept
{
    std::istringstream text(acText);
    std::string line;
    const auto cFind = [](size_t aPlace, size_t aNumber) {
        const CityGate* pGate = CityGate::Find(aPlace, aNumber);
        return pGate ? std::optional(pGate->GetIndex()) : std::nullopt;
    };
    while (std::getline(text, line))
    {
        std::istringstream words(line);
        std::string what;
        words >> what;
        if (what == "gate")
        {
            size_t place = 0, number = 0;
            int is = 0, by = 0;
            double health = 1., since = 0.;
            const auto cGate = words >> place >> number >> is >> by >> health >> since ? cFind(place, number) : std::nullopt;
            if (!cGate || is < 0 || is > 2 || by < 0 || by > 2)
                continue;
            Gate& gate = m_gates[*cGate];
            gate.Is = static_cast<State>(is);
            gate.By = static_cast<Whose>(by);
            gate.Health = Clean(health, 1.);
            gate.Since = Clean(since, 1e6);
        }
        else if (what == "raised")
        {
            if (size_t place = 0; words >> place)
                Raise(place);
        }
        else if (what == "ram")
        {
            uint32_t id = 0;
            int side = 0;
            size_t place = 0, number = 0;
            double health = 1., way = 0.;
            const auto cGate = words >> id >> side >> place >> number >> health >> way ? cFind(place, number) : std::nullopt;
            if (!cGate || health <= 0. || side < 0 || side > 254)
                continue;
            Ram& ram = m_rams.emplace_back();
            ram.Id = id;
            ram.Side = static_cast<uint8_t>(side);
            ram.Gate = *cGate;
            ram.Health = Clean(health, 1.);
            ram.Way = Clean(way, CityGate::All()[*cGate].Whole());
            ram.IsIn = ram.Way > CityGate::All()[*cGate].Length() + 1.;
            ram.Next = m_rules.Every;
            m_lastRam = std::max(m_lastRam, id);
            m_places[place].Quiet = 0.; // whoever pushes it isn't back yet
        }
    }
}
