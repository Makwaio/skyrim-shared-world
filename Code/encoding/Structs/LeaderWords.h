#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// What every side's leader shouts when their city is taken and when they give up, in the order of BattleSide::All (1/1/2027: "personality
// and loud angry lines when I take their city"). Recordings, where there are any: Data\Sound\together\leader\<side key>_<number>.tgv, the
// numbers 0 to 2 for the lost city, 3 and 4 for giving up
struct LeaderWords
{
    static constexpr size_t kCount = 12, kTaken = 3, kYields = 2;

    const char* cpNature; // how they are, for whoever writes more lines
    std::array<const char*, kTaken> Taken;
    std::array<const char*, kYields> Yields;

    [[nodiscard]] static const LeaderWords& Of(size_t aSide) noexcept
    {
        static constexpr std::array<LeaderWords, kCount> s_all{{
            // Tullius
            {"clipped, disciplined, contemptuous of amateurs",
             {"You think a wall makes you a conqueror? The Legion will have it back, and your head with it!", "Fall back in order! In ORDER, damn you! This rabble won't keep what it can't hold!",
              "Enjoy your night in my city. I've buried better commanders than you!"},
             {"Enough. A dead general commands nothing. You have me.", "Tie your knots properly, at least. Somebody in your army should know how."}},
            // Scouts-Many-Marshes
            {"bitter, proud, never forgets an insult",
             {"You take our roofs as the Nords did! We remember every one who takes!", "Out! Out of here, my brothers! The marsh does not forget your face!",
              "Burn your mouth on what you stole! We will be back with the tide!"},
             {"Stop. I will live to see you lose it.", "Bind me, then. We have waited longer in worse places than your cellar."}},
            // Ulfric
            {"thunderous, proud, speaks of honor and Skyrim",
             {"THIEF! That hold is Skyrim's, and you will choke on it!", "To me, sons and daughters of Skyrim! We give ground today and take it back in blood!",
              "Sit on my seat while you can! I will shake it out from under you!"},
             {"So this is how it goes. No man of mine dies for my pride today.", "Take me, then. But look me in the eye while you do it."}},
            // Balgruuf
            {"hot-tempered, blunt, cares for his people",
             {"My city! Lay one hand on my people and no wall will keep me from you!", "Irileth's blade, you've gone too far! This is not finished, not by half!",
              "You've bought yourself a war, friend. I hope you can pay for it!"},
             {"All right! All right. No more of my men for this.", "By the Eight. Get it over with, and feed my people while I'm gone."}},
            // Madanach
            {"cold fury, a king twice robbed",
             {"The Reach was mine before your grandfather drew breath!", "Run to the hills! The hills are ours, and from the hills we come back!",
              "You'll sleep badly here. Every one of you. I promise it!"},
             {"I have worn chains before. Ask those who put them on me how they died.", "Enough. A king who lives can still be a king."}},
            // Elenwen
            {"icy, sneering, certain she is better",
             {"How very bold. The Dominion keeps lists, and you have just written yourself at the top!", "You filthy little upstart! Do you have any idea whom you're dealing with?",
              "Keep the stones. We shall collect them later, with interest!"},
             {"Very well. Touch me more than you must and your grandchildren will answer for it.", "I yield. Do try to savor it. It will be brief."}},
            // Lleril Morvayn
            {"weary dignity, then anger for his town",
             {"We dug this town out of the ash, and you walk in and take it!", "Get our people clear! I will not forgive this, not while I breathe!",
              "May the ash fill your wells! We will return for our homes!"},
             {"Hold. I have seen enough of my people fall.", "I give myself up. Deal fairly with those who could not run."}},
            // Kematu
            {"patient, precise, deadly serious",
             {"You take this today. The sands teach us to wait, and then to strike!", "Move! A hunter who is cornered is a fool, and I am no fool!",
              "Remember my face. I will certainly remember yours!"},
             {"The hunt goes to you. This time.", "I lay it down. A living man keeps his oath longer than a dead one."}},
            // Chief Burguk
            {"loud, simple, everything is a matter of strength",
             {"MY stronghold! Malacath spits on you!", "You want what's mine? Come and take ME, you soft-skinned thief!",
              "We go! We get bigger axes! Then you BLEED!"},
             {"Hah. You're stronger. Today. Orcs don't lie about that.", "Chief yields. Say it to anyone else and I bite your ear off."}},
            // Lord Harkon
            {"imperious, ancient, insulted that mortals dare",
             {"Insects! You dare set foot in what is MINE?", "Enjoy your daylight, mortals. The night is long, and it belongs to me!",
              "I have outlived empires! I will certainly outlive you!"},
             {"This body tires. My patience does not.", "Bind me, little creature. Sleep while you still dare."}},
            // Isran
            {"gruff, paranoid, sees the enemy everywhere",
             {"You idiots! While you fight me, who do you think watches the night?", "Damn you to Oblivion! I built this from nothing and I'll build it again!",
              "Pull back! Not one of you turns your back on them, they're not worth it!"},
             {"Fine. Fine! But keep your doors shut after dark, you'll need someone who knows why.", "I'm down. Don't gloat, it makes you careless."}},
            // Keeper Carcette
            {"righteous, sharp, calls down Stendarr",
             {"Stendarr sees you! There is no mercy for those who show none!", "Oathbreakers! This hall was sworn to protect the weak!",
              "Go, go! Faith is not a wall, they cannot take it from us!"},
             {"I yield to you, not to your cause. Stendarr keep my people.", "Enough blood. Stendarr's mercy, if you have any."}},
        }};
        return s_all[aSide < kCount ? aSide : 0];
    }
};
