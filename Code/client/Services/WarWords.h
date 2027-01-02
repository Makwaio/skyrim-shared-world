#pragma once

#include <array>
#include <cstdint>
#include <iterator>

// What commanders call out in a battle and what their people answer. Made by orders54.py from words54.json, the voices belong to it:
// Data\Sound\together\war\<voice>\<word>_<number>.tgv, VoiceCodec.h
namespace WarWords
{
enum Word : uint8_t { kJoin, kShare, kHunt, kTakeFirst, kTakeNext, kTakeLast, kHold, kBack, kBarracks, kGate, kFormUp, kMoveOut, kCharge, kWait, kMarch, kSpare, kNoMercy, kAlive, kBell, kWon, kLost, kYes, kHalt, kPass, kCaught, kBreak, kRam, kGap, kRanks, kBreach, kRegain, kLookout, kAlarm, kOrderAttack, kOrderMove, kOrderGuard, kOrderHide, kOrderHelp, kOrderHome, kOrderStop, kWords };

struct Call
{
    const char* cpFile;
    std::array<const char*, 4> Lines; // nullptr: no more. "*": the cry of their side
};
constexpr Call kCalls[] = {
    {"join", {"Your commander is down. You're with me now!", "Fall in with me! This isn't over!"}},
    {"share", {"We share our men. You there, go with him!", "Half of you, go with that commander!"}},
    {"hunt", {"Get their commander!", "There, their commander! Bring him down and they'll run!"}},
    {"takefirst", {"Take that first point! With me!", "Through here! Onto the first point, all of you!"}},
    {"takenext", {"That one is ours! On to the next!", "Keep moving! Take the next point!"}},
    {"takelast", {"One left! Give them everything!", "To their leader's door! Finish this!"}},
    {"hold", {"Hold this point! Nobody gets past!", "Stand your ground! They come to us!"}},
    {"back", {"They're on our point! Get them off it!", "They're taking the point! Back there, now!"}},
    {"barracks", {"They're in our barracks! With me, we take it back!", "Into the barracks! Throw them out!"}},
    {"gate", {"Keep them out! Hold the gate!", "To the gate, all of you!"}},
    {"formup", {"Form up!", "Into your ranks! Form up!"}},
    {"moveout", {"Move out!", "On your feet! Follow me!"}},
    {"charge", {"Charge! Break their line!", "*"}},
    {"wait", {"Halt! We wait here.", "We stop here. Rest your legs."}},
    {"march", {"Enough rest. We march!", "Up! Our orders are in, we march!"}},
    {"spare", {"Let those live who give up!", "Whoever throws down their weapon is spared!"}},
    {"nomercy", {"No mercy! Leave nobody standing!", "Show them no mercy!"}},
    {"alive", {"Take them alive! Bind their hands!", "I want prisoners! Take them alive!"}},
    {"bell", {"The bell! Everybody to your posts!", "To arms! They're coming!"}},
    {"won", {"The day is ours!", "We've won! They're beaten!"}},
    {"lost", {"Fall back! Fall back!", "We've lost this one! Get out of here!"}},
    {"yes", {"Yes, commander!", "At once!", "Right behind you!", "You heard the commander! Move!"}},
    {"halt", {"Halt! Weapon away, and slowly past us!", "You there! Slow down, let us have a look at you!"}},
    {"pass", {"Nothing. Move along!", "Go on, then. The road is yours!"}},
    {"caught", {"I know that face! That's one of theirs, get them!", "An enemy! Don't let them get away!"}},
    {"break", {"Bring that gate down!", "Axes to the gate! Break it open!"}},
    {"ram", {"Get that ram to the gate!", "Push! Keep that ram rolling!"}},
    {"gap", {"It's open! In, all of you!", "The gate is down! Through it, now!"}},
    {"ranks", {"Behind the gate! Into your ranks!", "They're at the gate! Stand behind it and wait for them!"}},
    {"breach", {"The gate is gone! Meet them in the gap!", "They're coming in! Shields up, stand together!"}},
    {"regain", {"This place was ours! Today we take it back!", "They drove us out of here. Now it's their turn!"}},
    {"lookout", {"Enemies on the road! Many of them!", "I see them! A whole band, coming this way!"}},
    {"alarm", {"Soldiers! They're coming over our border!", "They're on our land, a whole army of them! Do something!"}},
    // A courier brought orders from the War Table (orders70). Until these are recorded they call out "moveout" and "wait" instead
    {"orderattack", {"Orders are here! We attack, all of you, with me!", "You heard the courier! To arms, we take that place!"}},
    {"ordermove", {"New orders, men! Follow me!", "The courier is here! Get up, we march!"}},
    {"orderguard", {"New orders! We stand guard there. Move!", "We hold that ground from now on! Follow me!"}},
    {"orderhide", {"Into the cave with you! We jump them from there!", "Quick, and no noise! We lie in wait for them!"}},
    {"orderhelp", {"Our people need us! Run, all of you!", "They're under attack! We go and help them, now!"}},
    {"orderhome", {"We're called back! Home, men!", "Orders are to go back to the barracks! Move!"}},
    {"orderstop", {"Halt! Orders are to wait here!", "Stop, all of you! We stay right here!"}},
};
static_assert(std::size(kCalls) == kWords);

struct People // in the order of BattleSide::All
{
    const char *cpMan, *cpWoman, *cpCry;
};
constexpr People kPeople[] = {
    {"impm", "impf", "For the Empire! Forward!"},
    {"lizm", "lizf", "The Hist is with us! Forward!"},
    {"nordm1", "nordf1", "For Skyrim! Charge!"},
    {"guard1", "guardf1", "For Whiterun! Charge!"},
    {"wolf", "raven", "The Reach belongs to us! Kill them!"},
    {"helfm", "helff", "For the Dominion! Advance!"},
    {"delfm", "delff", "For Morrowind! Cut them down!"},
    {"redm", "redf", "For Hammerfell! Charge!"},
    {"orcm", "orcf", "For Malacath! Crush them!"},
    {"iron", "frost", "The night is ours! Feed!"},
    {"nordm3", "steel", "For the dawn! Leave no fang standing!"},
    {"oak", "hearth", "By Stendarr! Strike them down!"},
    {"guard2", "shield", "For the Dragonborn! Charge!"},
};
} // namespace WarWords
