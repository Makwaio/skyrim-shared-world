#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

// What every soldier is called and how he is (1/1/2027: "every soldier gets a unique name", and at 18:00 "random Skyrim names based on
// their ethnicities"). The server hands every soldier a number, no two who are alive one that gives the same name, and every game makes the
// same name and nature of it. None of it changes how anybody fights
struct SoldierNames
{
    static constexpr size_t kSides = 13, kFirsts = 24, kLasts = 40;
    static constexpr uint32_t kMost = kFirsts * kLasts; // so many of a side at a time have a name of their own, as men and as women
    enum Rank : uint8_t
    {
        kRecruit,
        kSoldier,
        kVeteran,
        kCaptain,
        kRanks
    };

    // By the race of the body, as the game calls it. Empty for a race there are no names for: Of then names him after his side
    [[nodiscard]] static std::string OfRace(std::string_view aRace, size_t aSide, bool aIsWoman, uint32_t aNumber) noexcept
    {
        static constexpr std::array<std::pair<std::string_view, size_t>, 10> s_races{{
            {"Nord", 2}, {"Imperial", 0}, {"Argonian", 1}, {"High Elf", 5}, {"Dark Elf", 6}, {"Redguard", 7}, {"Orc", 8}, {"Breton", kSides}, {"Wood Elf", kSides + 1}, {"Khajiit", kSides + 2},
        }};
        for (const auto& [name, row] : s_races)
        {
            // Mixed, so that those who come one after the other aren't called in the order of a list. Nobody gets another's name by it
            if (aRace == name)
                return Make(row == 2 && aSide == 3 ? 3 : row, aIsWoman, (aNumber % kMost) * 397 + 131); // Whiterun's Nords keep their own
        }
        return {};
    }

    [[nodiscard]] static std::string Of(size_t aSide, bool aIsWoman, uint32_t aNumber) noexcept { return aSide < kSides ? Make(aSide, aIsWoman, aNumber) : std::string{}; }

private:
    [[nodiscard]] static std::string Make(size_t aRow, bool aIsWoman, uint32_t aNumber) noexcept
    {
        struct Row
        {
            std::string_view Men, Women, Lasts;
        };
        static constexpr std::array<Row, kSides + 3> s_all{{
            // imperials
            {"Gaius|Lucius|Publius|Severus|Varro|Cato|Felix|Nero|Tiberius|Drusus|Septimus|Octavius|Corvus|Maximus|Brutus|Regulus|Albus|Crispus|Fabian|Horatius|Junius|Laelius|Priscus|Valens",
             "Livia|Octavia|Claudia|Aurelia|Cornelia|Drusilla|Sabina|Valeria|Lucilla|Marcella|Fulvia|Tullia|Flavia|Julia|Antonia|Camilla|Domitia|Fausta|Horatia|Junia|Placidia|Serena|Varinia|Vibia",
             " Aquila| Balbus| Caelus| Corvinus| Dento| Fabius| Gallus| Hastus| Laurus| Lentulus| Longinus| Macer| Marius| Nasica| Nerva| Paullus| Piso| Rullus| Sabinus| Scaeva| Sulla| Taurus| Varus| Vitus| Agrippa| Bassus| Calvus| Celer| Cicatrix| Frugi| Geminus| Lepidus| Magnus| Metellus| Pulcher| Regillus| Rufinus| Silo| Strabo| Tubero"},
            // argonians
            {"Bites|Carries|Counts|Digs|Drags|Drinks|Fights|Finds|Gathers|Guards|Holds|Jumps|Keeps|Laughs|Leaps|Mends|Paddles|Rows|Seeks|Sings|Splashes|Strikes|Watches|Whistles",
             "Bathes|Blooms|Calms|Catches|Dances|Dreams|Floats|Flows|Glides|Heals|Hums|Knows|Lingers|Looks|Nests|Paints|Rests|Shines|Smiles|Soars|Tends|Weaves|Whispers|Wonders",
             "-In-Shadows|-At-Dusk|-Among-Lilies|-By-Starlight|-In-Shallows|-Beneath-Leaves|-With-The-Current|-After-Rain|-In-Fog|-On-Warm-Stones|-With-Nets|-In-Silt|-Near-Water|-Under-Branches|-In-Cold-Wind|-Without-Fear|-Past-Midnight|-Through-Marsh|-In-Tall-Reeds|-Over-Rocks|-Like-Smoke|-With-Open-Eyes|-In-Still-Pools|-Before-Dawn|-At-High-Tide|-Along-Rivers|-In-Dry-Places|-With-Sharp-Teeth|-Under-Two-Moons|-Beside-Fire|-In-Long-Grass|-On-The-Hunt|-Through-Snow|-With-Bright-Scales|-In-Deep-Roots|-Across-The-Bay|-While-Others-Sleep|-In-Early-Mist|-With-Quick-Hands|-Far-From-Home"},
            // stormcloaks
            {"Arnbjorn|Brynjar|Dag|Egil|Finnvid|Geirmund|Hakon|Ivar|Jorgen|Knut|Leif|Magnar|Njal|Oddvar|Ragnvald|Sigurd|Torsten|Ulfar|Vidar|Yngvar|Bjarke|Folke|Gorm|Hrothi",
             "Alva|Brynhild|Dagny|Eydis|Frida|Gudrun|Hilda|Ingrid|Jorunn|Kelda|Liv|Marit|Nanna|Oddny|Ragna|Sigrun|Thyra|Unn|Vigdis|Ylva|Bodil|Estrid|Gerda|Halla",
             " Rock-Breaker| Wolf-Brother| Ice-Breaker| Snow-Walker| Iron-Jaw| Red-Shield| Black-Brow| Cold-Iron| Elk-Runner| Stone-Fist| Sky-Born| Hearth-Keeper| Oath-Sworn| Quick-Axe| Tall-Pine| White-Bear| Sea-Reaver| Thunder-Step| North-Wind| Ash-Beard| Hard-Winter| Fire-Brand| Keen-Eye| Bone-Breaker| Mead-Drinker| Frost-Hammer| Free-Born| Goat-Herder| River-Son| Crow-Feeder| Deep-Snow| Glacier-Born| Horn-Blower| Lone-Pine| Night-Watch| Raven-Friend| Shield-Biter| Stout-Heart| True-Word| Young-Bear"},
            // whiterun
            {"Anders|Bram|Colm|Dunstan|Edric|Filnar|Garrick|Hadvard|Idgar|Jon|Kettil|Lars|Mikkel|Nils|Olan|Perrin|Rolf|Sten|Tormod|Wilhelm|Aksel|Brandt|Corm|Dorn",
             "Ada|Birna|Carlotte|Dagna|Elsa|Freydis|Gisli|Hanne|Ilse|Jytte|Karin|Lene|Mette|Nora|Olga|Petra|Runa|Signe|Tove|Vera|Ana|Britta|Disa|Elin",
             " Barley-Hand| Fair-Field| River-Bank| Long-Furrow| Stone-Wall| Quick-Foot| Bright-Banner| Green-Hill| Hay-Maker| Iron-Gate| Lark-Song| Miller's-Son| North-Road| Open-Sky| Plough-Share| Red-Roof| Shield-Arm| Tall-Tower| Warm-Hearth| Wheat-Crown| Blue-Brook| Cart-Wright| Dry-Well| East-Watch| Fox-Runner| Gray-Stone| High-Meadow| Low-Bridge| Mill-Race| Oak-Staff| Pine-Bow| Rye-Field| Sun-Step| Thatch-Roof| Tundra-Born| Wagon-Wheel| West-Gate| Wild-Oat| Wind-Mill| Yellow-Grass"},
            // forsworn
            {"Aed|Beccan|Cadoc|Donnach|Ewan|Fergal|Garbhan|Ioan|Keir|Lugh|Maddoc|Niall|Oran|Padraig|Ronan|Seumas|Taran|Ulric|Brude|Cillian|Diarmid|Fintan|Gartnait|Morcant",
             "Aife|Brenna|Catriona|Deirdre|Eithne|Fiona|Gwen|Isla|Keela|Liadan|Maeve|Nessa|Orla|Rhona|Saoirse|Teagan|Una|Ailsa|Blathnat|Ciara|Derbhla|Grainne|Morag|Sorcha",
             " Elk-Skull| Hag-Child| Crow-Eye| Moss-Foot| Flint-Knife| Wild-Root| Red-Hand| Bone-Charm| Night-Fern| Rock-Adder| Thistle-Born| Antler-Crown| Bitter-Leaf| Claw-Scar| Deer-Stalker| Feather-Cloak| Goat-Horn| Heath-Runner| Iron-Bark| Juniper-Smoke| Kite-Wing| Lichen-Beard| Mist-Walker| Nettle-Sting| Owl-Call| Peat-Fire| Quiet-Spear| Rain-Caller| Salmon-Leap| Tooth-Necklace| Under-Hill| Vixen-Tail| Wolf-Pelt| Yew-Bow| Ash-Paint| Bramble-Arm| Cold-Spring| Drum-Beater| Ember-Eye| Fox-Bane"},
            // thalmor
            {"Aicantar|Calion|Elandil|Faelion|Galandor|Haelion|Iriel|Lorimar|Malanar|Nelacar|Ocato|Pelidor|Rumil|Sanyon|Tandil|Urion|Vanyar|Aldaril|Cirion|Eldamar|Finwen|Gwaering|Ilmaren|Quarion",
             "Alawen|Brelina|Celaena|Earana|Faralda|Galadhel|Hirienne|Ilwen|Laurelin|Mirwen|Nimriel|Ondolwe|Runil|Silmarwen|Tauriel|Vanime|Aranwe|Cirwen|Elenna|Lirien|Melwasul|Niranwe|Sirilonde|Yavanna",
             " of Lorchaven| of Silsailen| of Torinaan| of Alaxon| of Ebon Stadmont| of Windhelm's Bane| of Tanzelwil| of Welenkin Cove| of Vulkwasten| of Marbruk| of Velyn Harbor| of Haven| of Eldenroot| of Elinhir| of Anvil| of Iliac| of Arenthia| of Greenheart| of Woodhearth| of Rellenthil| of Mathiisen| of Shattered Grove| of Wansalen| of Salas En| of Ceporah| of Eton Nir| of Crystal Tower| of Artaeum| of Summerset| of Graddun| of Tor-Hame-Khard| of Bewan| of Heart's Vigil| of Hollow City| of Glister Vale| of Karnwasten| of King's Haven| of Lower Yorgrim| of Moridunon| of Quendeluun"},
            // darkelves
            {"Adril|Balen|Dalos|Eris|Faryl|Galdrus|Ildras|Llandras|Mirisa|Neloth|Orvas|Ravyn|Savos|Talvas|Tirith|Uvren|Velas|Varon|Aryon|Brelo|Drovas|Fethis|Gadayn|Hleras",
             "Alds|Brara|Dinara|Elynea|Ervine|Felise|Geldis|Hlenna|Ienna|Llari|Mavsa|Nelyn|Ralsa|Sadri|Tirela|Ulyn|Vala|Varona|Aphia|Beleth|Dreyla|Fanari|Idesa|Revyn",
             " Arano| Belvayn| Dalomar| Dren| Favel| Girith| Helseri| Ienith| Llaren| Marys| Nerethi| Omoren| Quarra| Rendas| Salobar| Teloth| Uveran| Vendu| Athram| Baro| Dareleth| Feran| Gilnith| Hlervu| Indaren| Lleran| Moryon| Nalyon| Ranosa| Sendu| Telvanni| Ulen-Dar| Vilur| Alor| Berel| Daren| Faran| Helvi| Nevan| Orethi"},
            // redguards
            {"Amaund|Basim|Cirdan|Dahl|Fahim|Ghalib|Hamza|Ismail|Jabir|Karim|Latif|Mansur|Nasir|Qasim|Rashid|Sabir|Talib|Umar|Wasim|Yasin|Zahir|Anwar|Dawud|Faris",
             "Amira|Basma|Dalia|Fatima|Ghada|Hala|Iman|Jamila|Karima|Layla|Maryam|Nadia|Rana|Safiya|Tahira|Yasmin|Zahra|Aisha|Dunya|Farah|Huda|Lubna|Nour|Salma",
             " at-Sunforge| al-Satakal| af-Yokuda| at-Kozanset| al-Skaven| af-Tava| at-Elinhir| al-Belkarth| af-Onsi| at-Dragonstar| al-Hew| af-Sep| at-Stros| al-Helstar| af-Leki| at-Cespar| al-Dakfron| af-Corten| at-Volenfell| al-Rourken| af-Satak| at-Herne| al-Kirkbride| af-Morwha| at-Abah| al-Riverhold| af-Ruptga| at-Chasepoint| al-Myr| af-Diagna| at-Hubalajad| al-Ojwa| af-Zeht| at-Sandy| al-Dwennen| af-Hunding| at-Lyrezi| al-Nimalten| af-Makela| at-Antiphyllos"},
            // orcs
            {"Azuk|Borgakh|Dulug|Ghak|Gorbash|Grat|Khargol|Larak|Mauhul|Mogdurz|Nagoth|Olur|Shamob|Snagbor|Thaz|Urag|Ushat|Yamorz|Bagrak|Dushnamub|Gadnor|Lorbash|Moth|Ogmash",
             "Atub-Ra|Bolga|Dulasha|Ghamorz|Gluronk|Grazda|Kharag|Lash|Mazoga|Mul|Murbul|Sharamph|Shel|Shuftharz|Ugak|Urzoga|Yatul|Arob|Borba|Gharol|Lagra|Orzuk|Ramash|Umurn",
             " gro-Mashog| gro-Lumbuk| gro-Agol| gro-Bharg| gro-Dul| gro-Ghoruz| gro-Gatuk| gro-Ironhand| gro-Khazgur| gro-Logdum| gro-Moghakh| gro-Nargol| gro-Olurga| gro-Shatur| gro-Ugdush| gro-Urgak| gro-Yargul| gro-Buzgash| gro-Drom| gro-Fakal| gro-Gular| gro-Hagard| gro-Kharbuk| gro-Lazgar| gro-Muzgob| gro-Orgak| gro-Ruzgrod| gro-Sgrul| gro-Torg| gro-Ulfimph| gro-Vortag| gro-Zunlog| gro-Bashnag| gro-Dunath| gro-Gurakh| gro-Kush| gro-Mazgar| gro-Nash| gro-Rulfim| gro-Shakh"},
            // vampires
            {"Alaric|Bartholomew|Cosimo|Dragos|Evander|Florian|Gregor|Horatiu|Ilie|Justus|Kazimir|Lazarus|Mircea|Nikolas|Orsino|Petru|Quillan|Rainer|Sorin|Tiberiu|Vlad|Anton|Emil|Sebastian",
             "Anca|Belladonna|Carmilla|Desdemona|Elisabeta|Feodora|Genevra|Helena|Ileana|Juliska|Katarina|Lenore|Morwenna|Nadja|Ophelia|Paraskeva|Rosalind|Sanda|Theodora|Valeria-Noir|Ysolde|Zamfira|Lilias|Mircalla",
             " Bloodworth| Nightfall| Thorne| Mourner| Ravenscar| Gloam| Vesper| Sable| Morrow| Lachrymose| Carrion| Dusk-Born| Ebonhart| Frostvein| Grimsby| Hemlock| Ivory| Nocturne| Obsidian| Pallor| Quietus| Rime| Shroud| Tallow| Umber| Wraith| Blackwood| Coldwell| Darkmere| Eventide| Feverfew| Greymalkin| Hollowell| Lamentis| Moonless| Nevermore| Redthirst| Silverbane| Tenebris| Wormwood"},
            // dawnguard
            {"Agmund|Beric|Cedric|Darvin|Everard|Florentin|Gerrit|Harald|Ingolf|Jasper|Konrad|Leofric|Milo|Norbert|Osmer|Piers|Quentin|Randal|Sigmar|Torvald|Ulfric-Ward|Vantus|Warin|Yorick",
             "Agna|Bertha|Clemence|Damaris|Edda|Frieda|Griselda|Hedda|Isolde|Jenna|Katrin|Liesel|Margery|Nell|Odile|Philippa|Rosamund|Sunniva|Thea|Ursula|Vivienne|Wenna|Ysmay|Brunhild",
             " Ashby| Bolt| Cleaver| Dayward| Emberly| Flint| Garrow| Hale| Ironwood| Kettle| Lantern| Mallet| Nettles| Oakes| Pike| Quarrel| Rook| Steadman| Tinder| Underhill| Vigil| Warden| Yardley| Amsel| Brightwater| Crane| Dunmoor| Fairweather| Greyson| Hollow-Bane| Longwatch| Morningstar| Nightbane| Penn| Redfern| Saltmarsh| Thistlewood| Vance| Whitlock| Wrenfield"},
            // vigil
            {"Abel|Benedek|Cyprian|Dominic|Elias|Fabrice|Gregory|Hiram|Isidor|Jerome|Kilian|Lucius-Pius|Micah|Nicolas|Obadiah|Paulus|Quirin|Remy|Simeon|Thaddeus|Uriel|Valentin|Wendel|Zachary",
             "Agathe|Benedicta|Cecily|Dorothea|Elspeth|Felicity|Gertrude|Hester|Ismene|Judith|Keziah|Lucia|Mercy|Naomi|Orabel|Prudence|Quiteria|Ruth|Sabeth|Tamsin|Ursel|Verity|Winifred|Zillah",
             " of Stendarr| the Humble| the Devout| the Constant| the Sober| the Plain| the Unsleeping| the Fasting| the Barefoot| the Earnest| the Loyal| the Lamplit| the Prayerful| the Upright| the Solemn| the Tireless| of the Chapel| of the Vow| of the Candle| of the Cross-Road| of the North Shrine| of the Ford| of the Bell| of the Book| of the Hearth| of the Dawn Office| of the Night Watch| of the Poor| of Silver| of the Long Fast| the Lame| the Tall| the Young| the Old| the Scarred| the Hopeful| the Stubborn| the Soft-Spoken| the Wanderer| the Healer"},
            // dragonborn
            {"Aren|Bjorn|Corran|Davin|Erlend|Fenn|Garet|Hakan|Iven|Joric|Kael|Lorn|Madis|Niko|Orin|Perric|Roke|Soren|Taric|Vigo|Wyn|Arlo|Bastian|Cael",
             "Aela-Ren|Brisa|Cora|Delia|Eira|Fenna|Greta|Hollis-Ann|Iona|Juna|Kaia|Lark|Mira|Nessa-Lin|Orla-May|Pia|Rhea|Sanna|Tamra|Vanna|Wren|Anwyn|Bryn|Celia",
             " Lampbearer| Way-Finder| Oathkeeper| Shout-Heard| Sky-Reader| Road-Warden| Ember-Hand| Scale-Breaker| Wing-Watcher| Stone-Reader| Hearth-Guard| Far-Walker| Bright-Vow| Storm-Caller| Cloud-Step| Peak-Born| Voice-Bound| Fire-Tender| Gate-Holder| Moon-Watch| Path-Maker| Rune-Carver| Star-Guide| Thunder-Ear| Truth-Seeker| Wind-Singer| Ash-Walker| Book-Keeper| Horn-Bearer| Iron-Word| Lantern-Wick| Night-Reader| Oak-Root| Rain-Friend| River-Vow| Snow-Lamp| Tall-Flame| Vale-Born| White-Quill| Young-Wing"},
            // bretons
            {"Alain|Benoit|Corentin|Damien|Etienne|Fabien|Gaspard|Henri|Ivo|Julien|Lucan|Marc|Nicolas-Roux|Olivier|Perceval|Quentin-Marr|Remi|Sylvain|Thibault|Ulric-Vay|Valere|Yves|Aubin|Bertrand",
             "Adele|Blanche|Celine|Delphine|Elodie|Fleur|Genevieve|Helene|Isabeau|Josette|Liliane|Margaux|Noemie|Odette|Perrine|Rosalie|Solene|Therese|Vienne|Ysabel|Amelie|Brigitte|Coralie|Manon",
             " Aubert| Bellamy| Carvain| Delorme| Estienne| Fournier| Gautier| Hubert| Jolivet| Lambert| Marchant| Noirel| Ormond| Parent| Quenneville| Renard| Sauvage| Tessier| Vaillant| Arnaud| Beaumont| Chastain| Durand| Escoffier| Faucher| Girard| Lacroix| Mallory| Normand| Pelletier| Roche| Sorel| Thierry| Valmont| Aumont| Bresson| Courval| Dufresne| Lenoir| Montclair"},
            // wood elves
            {"Aenor|Berwen|Cirthir|Dandrel|Eldin|Faeril|Glinor|Hathil|Indril|Ladrin|Mindor|Nairon|Orlen|Pellan|Ravion|Sarthil|Thandor|Ulwen|Varlon|Arvin|Bregor|Caedrel|Dirion|Elthen",
             "Aniel|Brennith|Cirlas|Daeneth|Elanwe|Fariel|Gwillin|Halwen|Ithiel|Lirael|Mirel|Nimwen|Orwen|Pirel|Rilwen|Sarniel|Thilwen|Vanael|Arwel|Beriel|Celwyn|Dawen|Eirwen|Finael",
             " Oakleaf| Fernstride| Rootwalker| Boughrest| Quiverfull| Mossfoot| Thornsong| Leafwhisper| Branchrunner| Duskarrow| Greenshade| Hollowbark| Willowmere| Ashbough| Briarstep| Cedarhand| Elmshadow| Fawnfriend| Hazelbrook| Ivystring| Larchwind| Maplefall| Nightbranch| Pinedew| Reedbow| Rowanheart| Sapling| Sorrelglen| Tanglewood| Vineclimb| Yewdraw| Alderbend| Birchsong| Catkin| Deerpath| Foxglade| Galewood| Honeythorn| Lichenroot| Mirewalk"},
            // khajiit
            {"Dro'Zan|J'dir|Ra'jirr|M'aruk|Ri'hadan-Do|S'rava|Khemba-Ri|Ma'vesh-Ja|Do'karth|Ja'fazir|Dar'vesh|Qa'sir|Zaraz|Vashad|Akhari|Tsavran|Jo'rhan|Ra'kheem|Abhur|Harrazh|Inzhir|Kesh|Ma'zhan|Shavir",
             "Ahjara|Bhirati|Dahla|Ezzari|Fasha|Hadira|Inari|Jazira|Kaziri|Lurani|Mirzha|Nisha|Ohrani|Prasha|Rabina|Shivani|Tsani|Urjira|Vasha|Zahrani|Anahbi|Kirasha|Sharada|Tavani",
             " Sweet-Paw| Moon-Eye| Sand-Walker| Quick-Claw| Soft-Step| Bright-Whisker| Long-Tail| Night-Dancer| Sugar-Tooth| Dune-Born| Silk-Tongue| Warm-Fur| Road-Singer| Star-Gazer| Two-Coins| Swift-Pounce| Copper-Ear| Velvet-Foot| Keen-Nose| Lucky-Toss| Sun-Sleeper| Tale-Teller| Reed-Purr| Grey-Stripe| Amber-Glance| Far-Caravan| High-Leap| Jade-Charm| Little-Bell| Merry-Blade| Pale-Paw| Red-Scarf| Salt-Road| Spice-Seller| Still-Water| Thin-Shadow| Tin-Kettle| White-Mitten| Wind-Reader| Gold-Ring"},
        }};
        const auto cPick = [](std::string_view aList, size_t aIndex) {
            for (; aIndex; --aIndex)
                aList.remove_prefix(aList.find('|') + 1);
            return aList.substr(0, aList.find('|'));
        };
        const uint32_t cNumber = aNumber % kMost;
        // Neighbours get different first and last names: the numbers are handed out in a row
        const size_t cFirst = cNumber % kFirsts, cLast = (cNumber / kFirsts + cFirst * 7) % kLasts;
        std::string name(cPick(aIsWoman ? s_all[aRow].Women : s_all[aRow].Men, cFirst));
        name += cPick(s_all[aRow].Lasts, cLast);
        return name;
    }

public:

    // How they are (2/1/2027: the characters of Skyrim's own soldiers and guards, by faction and race): how their side's people are,
    // what their race brings, how somebody of their standing carries themselves, and one thing of their own. No commas: they are taken out
    // on the way to the talk
    [[nodiscard]] static std::string Nature(size_t aSide, std::string_view aRace, Rank aRank, uint32_t aNumber) noexcept
    {
        static constexpr const char* kBySide[kSides][4] = {
            // imperials
            {"you believe the Empire is what keeps the peace and you say so without shouting", "a legionary through and through: orders and drill and a clean blade",
             "you're tired of this war but you'd rather end it than walk away from it", "fair to civilians and hard on anyone who breaks the law of the Empire"},
            // argonians
            {"you've been looked down on in Skyrim and you answer it with patience", "you fight for your own people who nobody else fought for",
             "you trust slowly and you remember every kindness", "you speak of Black Marsh and the Hist as somewhere you still belong"},
            // stormcloaks
            {"you say Skyrim belongs to her own people and you mean it", "you swear by Talos and resent anyone who forbids it",
             "you're loyal to Ulfric and warm to anyone who fights beside you", "you have kin who fought for the Empire once and it still hurts"},
            // whiterun
            {"a city guard at heart: you watch for thieves and you've heard every excuse", "neighbourly and fond of gossip from the market and the mead hall",
             "you'd rather keep Whiterun out of the war than win it for anyone", "proud of the walls and the plains and the old hall on the hill"},
            // forsworn
            {"you say the Reach was stolen from your people and you will have it back", "you keep to the old gods and the old ways of the hills",
             "few words and a long grudge against the city folk of Markarth", "you know every crag of the Reach and trust nothing built of stone"},
            // thalmor
            {"cold and exact and certain that the Dominion knows best", "you watch everyone for forbidden worship and make notes of it",
             "courteous in a way that sounds like a warning", "you find Skyrim crude and you let it show"},
            // darkelves
            {"wry and bitter about what your people lost to ash and war", "loyal to your House first and to Morrowind always",
             "you mock hardship because you've had plenty of it", "you know what it is to be unwelcome and you stand up for newcomers"},
            // redguards
            {"direct and proud of your sword arm and the schools that taught it", "you remember that Hammerfell threw off the Dominion and you'd do it again",
             "honour matters more to you than pay", "you've crossed a desert and a sea and the cold is the worst of it"},
            // orcs
            {"blunt and you answer to the code of your stronghold", "you respect strength and a well forged blade and little else",
             "you don't boast before the deed", "you judge people by what they do and never by what they say"},
            // vampires
            {"courtly and mocking and very patient", "you speak of mortals as if they were a passing season",
             "you keep your hunger under manners that sometimes slip", "you love the night and make no secret of disliking the sun"},
            // dawnguard
            {"a hunter: you check shadows and you check your bolts twice", "you joined after vampires took somebody from you",
             "grim and practical with no patience for fine talk", "you trust anyone who keeps watch through the night"},
            // vigil
            {"devout to Stendarr: merciful to the weak and stern with the unnatural", "you suspect daedra worship in anything strange",
             "you speak quietly and pray before you eat", "you've given up comforts and don't pretend you never miss them"},
            // dragonborn
            {"you came to serve the Dragonborn and still can't quite believe it", "you've seen what a dragon can do and you'd follow whoever can kill one",
             "you left your old home and this company is your home now", "hopeful: you think this war can leave something better behind"},
        };
        static constexpr std::pair<std::string_view, const char*> s_byRace[]{
            {"Nord", "a hearty Nord who likes mead and a good tale and shrugs at the cold"},
            {"Imperial", "an Imperial who talks smoothly and minds coin and procedure"},
            {"Argonian", "an Argonian: watchful with a dry sense of humour and happiest near water"},
            {"High Elf", "a High Elf: precise and a little proud with a very long memory"},
            {"Dark Elf", "a Dark Elf: sharp tongued and practical"},
            {"Redguard", "a Redguard who judges a fighter by their footwork"},
            {"Orc", "an Orc who says exactly what they think"},
            {"Breton", "a Breton: quick witted and curious about magic and bargains"},
            {"Wood Elf", "a Wood Elf with a hunter's eyes and a sly lightness"},
            {"Khajiit", "a Khajiit: warm and cunning who sometimes says this one instead of I and misses warm sands"},
        };
        static constexpr const char* kByRank[kRanks][4] = {
            {"eager and nervous and new to all this", "trying hard to sound braver than you feel", "full of questions and quick to obey", "homesick and proud to be picked"},
            {"steady with a dry sense of humour", "practical: food and boots and sleep come first", "loyal to the others in your unit", "tired of marching but not of the cause"},
            {"a veteran who has seen worse and says so", "calm and blunt and patient with new recruits", "proud of your scars and your stories", "watchful and slow to trust good news"},
            {"an officer: short and clear and responsible for your people", "formal and careful what you promise", "protective of your soldiers", "thinking two days ahead of everyone"},
        };
        static constexpr const char* kQuirk[] = {"you keep bringing up your home village", "you're superstitious and touch wood or iron", "you love a wager", "you sing when you think nobody listens",
                                                 "you count your coins", "you're wary of mages", "you have a dog waiting at home", "you always think about the next meal",
                                                 "you write letters to somebody you miss", "you laugh at your own jokes", "you say little and notice much", "you're sure your luck has run out"};
        std::string out = kByRank[std::min<size_t>(aRank, kRanks - 1)][aNumber % 4];
        if (aSide < kSides)
            out = std::string(kBySide[aSide][(aNumber / 7) % 4]) + "; " + out;
        for (const auto& [race, how] : s_byRace)
        {
            if (race == aRace)
            {
                out = std::string(how) + "; " + out;
                break;
            }
        }
        return out + "; " + kQuirk[(aNumber / 4) % std::size(kQuirk)];
    }

    // What they say when their own commander walks up to them outside a fight: half of it as anybody of their standing would, half as
    // somebody of their side would
    static constexpr size_t kGreets = 6, kSideGreets = 3;
    [[nodiscard]] static const char* Greet(size_t aSide, Rank aRank, uint32_t aNumber) noexcept
    {
        static constexpr const char* kLines[kRanks][kGreets] = {
            {"Commander! I mean... sir. Ready. I think.", "Is it true you've fought a dragon?", "I've been practising. Mostly on a post.",
             "Do we march today? Only asking.", "My mother thinks I'm a cook here.", "I won't run. I've decided."},
            {"Commander. All quiet.", "These boots have marched further than I have.", "Give the word and we go.",
             "Any chance of hot food tonight?", "The lads are with you.", "Quiet day. I don't trust it."},
            {"Seen worse days, and worse commanders.", "The young ones watch you. Stand tall.", "I've an old wound that says rain.",
             "We hold what we take, if we're clever.", "Ask me before you charge. Just a thought.", "Still standing. Still with you."},
            {"My people are ready when you are.", "Reporting. Nothing you need to worry about.", "I'll see that they eat and sleep.",
             "Give me the ground and I'll hold it.", "Your orders, Commander?", "We'll not let you down."},
        };
        static constexpr const char* kSideLines[kSides][kSideGreets] = {
            {"For the Empire. And for a hot meal.", "The Legion stands ready, Commander.", "Order first. Then the fighting."},
            {"We stand with you. We remember who asked us.", "Cold morning. We will manage.", "This one watches the water for you."},
            {"For Skyrim, Commander.", "Talos guard us today.", "Better to die free. Better still to live."},
            {"All quiet in the ranks. Mostly.", "Watch the market thieves while we're gone.", "Whiterun behind us. Let's keep it that way."},
            {"The hills are ours. Lead us to them.", "The old gods are watching.", "The Reach does not forget."},
            {"The Dominion expects precision.", "I have noted who was late.", "Proceed. I am listening."},
            {"Ash and grit, Commander. Ready.", "House and blade. Say the word.", "Warmer than this where I come from."},
            {"My blade is yours while the cause holds.", "Walk tall. Strike once.", "I have marched on sand. Snow is worse."},
            {"Point. I'll hit it.", "Good steel today.", "Deeds later. Talk less."},
            {"Such a bright morning. How tiresome.", "The night suits us better.", "Patience. They all sleep in the end."},
            {"Bolts counted. Twice.", "Nothing gets past the watch.", "Keep a torch near, Commander."},
            {"Stendarr's mercy on us all.", "I prayed for you this morning.", "Something unnatural is about. It always is."},
            {"It's an honour, Dragonborn's own.", "We heard you shout from the back ranks.", "Wherever you go we go."},
        };
        const size_t cRank = std::min<size_t>(aRank, kRanks - 1);
        if (aSide < kSides && aNumber % 2)
            return kSideLines[aSide][(aNumber / 2) % kSideGreets];
        return kLines[cRank][(aNumber / 2) % kGreets];
    }
};
