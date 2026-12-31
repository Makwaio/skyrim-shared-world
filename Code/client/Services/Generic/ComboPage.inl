// The page "Combos and attacks", opened from the top row of Skyrim's Controls list: every move with the keys this player has set at the
// moment it is opened. It is drawn into the journal's own movie. The moves of the fighting style come from Services/BrawlCombos.h (the
// melee thread's table: a new row there shows up here by itself), dashes and weapon specials are listed below.
// Included by ControlsMenu.cpp inside its namespace.

enum ExtraSection : uint8_t
{
    kDodges,
    kSpecials,
    kPractice,
    kExtraSections
};

constexpr BrawlCombos::Title kExtraTitles[kExtraSections]{
    {"DASHES AND JUMP ATTACKS", "Tap sprint while you walk to dash or dodge, not while sneaking"},
    {"SPECIAL ATTACKS", "Weapon drawn, uses the special bar"},
    {"PRACTICE", "Anywhere, with anything in hand"},
};

struct ExtraRow
{
    ExtraSection In;
    const char* cpKeys;
    const char* cpName;
    const char* cpDoes;
    const char* cpNext;
};

constexpr ExtraRow kExtraRows[]{
    {kDodges, "{W} + {Sprint}", "Dash forward", "A cartwheel with the Dark Wood Grain Ring", "{L}"},
    {kDodges, "{A} or {S} or {D} + {Sprint}", "Dodge left, back or right", "Nothing hits you for a moment", ""},
    {kDodges, "{Sprint} {L}", "Dash slash", "With a weapon: a quick wide cut", ""},
    {kDodges, "{Jump} {Jump}", "Second jump", "Rolls or leaps the way you hold", "{L}"},
    {kDodges, "{Jump} {L}", "Jump attack", "With a weapon", ""},
    {kDodges, "{Jump}, hold {L}", "Leaping slash", "With a melee weapon, down into the ground", ""},
    {kDodges, "{Jump} {Jump}, hold {L}", "Ground slam", "Two-handed weapons: the ground bursts", ""},

    {kSpecials, "{Special} or {Weapon}", "Weapon special", "The one of the weapon in your right hand", ""},
    {kSpecials, "hold {Claws}", "Slice and Dice", "Dragon claws: four cuts", ""},
    {kSpecials, "{Special}", "The Judgement", "Armadyl godsword: a much harder blow", ""},
    {kSpecials, "{Special}", "Warstrike", "Bandos godsword: breaks their armor", ""},
    {kSpecials, "{Special}", "Healing Blade", "Saradomin godsword: gives you health and magicka", ""},
    {kSpecials, "{Special}", "Ice Cleave", "Zamorak godsword: knocks back and freezes", ""},
    {kSpecials, "{Special}", "Blood Sacrifice", "Ancient godsword: takes blood unless they get away", ""},
    {kSpecials, "{Special}", "Powerstab", "Dragon two-handed sword: everybody in front", ""},
    {kSpecials, "{Special}", "Smash", "Dragon maul: the ground bursts, breaks armor", ""},
    {kSpecials, "{Special}", "Quick Smash", "Granite maul: at once", ""},
    {kSpecials, "{Special}", "Sever", "Dragon scimitar: no guard and no ward for them", ""},
    {kSpecials, "{Special}", "Descent of Dragons", "Dark bow: arms your next shots with two dragons", ""},

    {kPractice, "{Partner}", "Training partner", "Can't die, takes every move, hits back weakly", ""},
    {kPractice, "{Partner} again", "Send them away", "", ""},
};

// One row of the page, from either table
struct Line
{
    const char *cpKeys, *cpName, *cpDoes, *cpNext;
};
struct Part
{
    const char *cpName, *cpWhen;
    std::vector<Line> Lines;
};

std::vector<Part> Parts() noexcept
{
    std::vector<Part> parts;
    for (uint32_t s = 0; s < BrawlCombos::kSections; ++s)
    {
        Part part{BrawlCombos::kTitles[s].cpName, BrawlCombos::kTitles[s].cpWhen, {}};
        for (const auto& cRow : BrawlCombos::kRows)
            if (cRow.In == s)
                part.Lines.push_back({cRow.cpKeys, cRow.cpName, cRow.cpDoes, cRow.cpNext});
        if (!part.Lines.empty())
            parts.push_back(std::move(part));
    }
    for (uint32_t s = 0; s < kExtraSections; ++s)
    {
        Part part{kExtraTitles[s].cpName, kExtraTitles[s].cpWhen, {}};
        for (const auto& cRow : kExtraRows)
            if (cRow.In == s)
                part.Lines.push_back({cRow.cpKeys, cRow.cpName, cRow.cpDoes, cRow.cpNext});
        parts.push_back(std::move(part));
    }
    return parts;
}

// Skyrim's own keys that moves are made of, as its list says they are set
struct GameKey
{
    const char* cpToken;
    const char* cpRow;
    const char* cpUsual; // the picture's name, when the row can't be found
    uint32_t Button;     // the number of a key on the keyboard, for the page's own turning
    std::string Art;
};
GameKey s_gameKeys[]{{"L", "Right Attack/Block", "Mouse1", 0, {}}, {"R", "Left Attack/Block", "Mouse2", 0, {}}, {"Jump", "Jump", "Space", 0, {}},
                     {"Sprint", "Sprint", "L-Alt", 0, {}},         {"W", "Forward", "W", 0x11, {}},             {"S", "Back", "S", 0x1F, {}},
                     {"A", "Strafe Left", "A", 0x1E, {}},          {"D", "Strafe Right", "D", 0x20, {}}};

// A row's mouse buttons are numbered like the first keys of the keyboard, only the picture's name ("buttonName") tells them apart
void ReadGameKeys(void* apMovie) noexcept
{
    for (GameKey& key : s_gameKeys)
        key.Art = key.cpUsual;
    GFxValue name{}, art{}; // one each for all of them: the movie lets go of what was in one when it writes the next
    for (uint32_t i = 0; i < s_ahead + s_first; ++i)
    {
        const std::string cRow = std::string(kList) + "." + std::to_string(i);
        if (!GetVariable(apMovie, cRow + ".text", name) || !name.IsString() || !name.GetString())
            continue;
        for (GameKey& key : s_gameKeys)
        {
            if (std::strcmp(name.GetString(), key.cpRow))
                continue;
            key.Art = GetVariable(apMovie, cRow + ".buttonName", art) && art.IsString() && art.GetString() ? art.GetString() : "";
            GFxValue button{};
            if (GetVariable(apMovie, cRow + ".buttonID", button) && button.GetType() == GFxValue::kNumber && key.Art.rfind("Mouse", 0) != 0)
                key.Button = static_cast<uint32_t>(button.value.number);
        }
    }
}

std::string ShortName(const std::string& acArt) noexcept
{
    if (acArt.empty() || acArt == "???")
        return "not set";
    if (acArt == "Mouse1")
        return "LMB";
    if (acArt == "Mouse2")
        return "RMB";
    if (acArt.rfind("Mouse", 0) == 0)
        return "Mouse " + acArt.substr(5);
    if (acArt == "L-Shift" || acArt == "R-Shift")
        return "Shift";
    if (acArt == "L-Ctrl")
        return "Ctrl";
    if (acArt == "L-Alt")
        return "Alt";
    return acArt;
}

// What stands between { and } in the tables
std::string KeyOf(std::string_view aToken) noexcept
{
    for (const GameKey& cKey : s_gameKeys)
        if (aToken == cKey.cpToken)
            return ShortName(cKey.Art);
    struct Own
    {
        std::string_view Token;
        ModKeys::Action Of;
    };
    static constexpr Own s_own[]{{"Kick", ModKeys::kKick},   {"Upper", ModKeys::kUpper}, {"Flip", ModKeys::kFlip},       {"Spin", ModKeys::kSpin},
                                 {"Grab", ModKeys::kGrab},   {"Sweep", ModKeys::kSweep}, {"Palm", ModKeys::kPalm},       {"Body", ModKeys::kBody},       {"Style", ModKeys::kStyle},
                                 {"Special", ModKeys::kSpecial}, {"Claws", ModKeys::kClaws}, {"Weapon", ModKeys::kWeapon}, {"Bind", ModKeys::kShackle}, {"Partner", ModKeys::kPartner}};
    for (const Own& cOwn : s_own)
        if (aToken == cOwn.Token)
            return ShortName(ArtOf(ModKeys::Button(ModKeys::Code(cOwn.Of))));
    return std::string(aToken);
}

// A table's text with the keys written out, for the columns that are plain words
std::string Spell(std::string_view aText) noexcept
{
    std::string out;
    for (size_t i = 0; i < aText.size(); ++i)
    {
        const size_t cEnd = aText[i] == '{' ? aText.find('}', i) : std::string_view::npos;
        if (cEnd == std::string_view::npos)
            out += aText[i];
        else
        {
            out += KeyOf(aText.substr(i + 1, cEnd - i - 1));
            i = cEnd;
        }
    }
    return out;
}

// ---- drawing

struct Canvas
{
    void* pMovie;
    uint32_t Depth = 1;

    bool Call(const std::string& acMethod, std::initializer_list<GFxValue> aArgs) noexcept
    {
        const std::string cPath = "_root.tgCombos." + acMethod;
        return Invoke(pMovie, cPath, aArgs.begin(), static_cast<uint32_t>(aArgs.size()));
    }

    void Box(float aX, float aY, float aWidth, float aHeight, uint32_t aColor, double aAlpha, uint32_t aEdge = 0, bool aHasEdge = false) noexcept
    {
        if (aHasEdge)
            Call("lineStyle", {Number(1), Number(aEdge), Number(100)});
        else
            Call("lineStyle", {});
        Call("beginFill", {Number(aColor), Number(aAlpha)});
        Call("moveTo", {Number(aX), Number(aY)});
        Call("lineTo", {Number(aX + aWidth), Number(aY)});
        Call("lineTo", {Number(aX + aWidth), Number(aY + aHeight)});
        Call("lineTo", {Number(aX), Number(aY + aHeight)});
        Call("lineTo", {Number(aX), Number(aY)});
        Call("endFill", {});
    }

    void Write(float aX, float aY, float aWidth, const std::string& acText, int aSize, const char* acpColor, const char* acpFont = "$EverywhereMediumFont", const char* acpAlign = "left") noexcept
    {
        const std::string cName = "t" + std::to_string(Depth);
        Call("createTextField", {Text(cName.c_str()), Number(Depth++), Number(aX), Number(aY), Number(aWidth), Number(aSize + 10)});
        const std::string cField = "_root.tgCombos." + cName;
        SetVariable(pMovie, cField + ".selectable", Yes(false));
        SetVariable(pMovie, cField + ".embedFonts", Yes(true));
        SetVariable(pMovie, cField + ".html", Yes(true));
        std::string safe;
        for (const char c : acText)
        {
            if (c == '<')
                safe += "&lt;";
            else if (c == '>')
                safe += "&gt;";
            else if (c == '&')
                safe += "&amp;";
            else
                safe += c;
        }
        const std::string cHtml = std::string("<p align='") + acpAlign + "'><font face='" + acpFont + "' size='" + std::to_string(aSize) + "' color='" + acpColor + "'>" + safe + "</font></p>";
        SetVariable(pMovie, cField + ".htmlText", Text(cHtml.c_str()));
        SetVariable(pMovie, cField + ".textAutoSize", Text("shrink")); // what is too long for its column gets smaller
    }
};

constexpr float kKeysAt = 36.f, kKeysWide = 356.f, kNameAt = 400.f, kNameWide = 300.f, kDoesAt = 706.f, kDoesWide = 356.f, kNextAt = 1068.f, kNextWide = 190.f;
constexpr float kTop = 92.f, kBottom = 668.f, kRow = 27.f, kHead = 34.f;

// "{L} {L} {R}" from left to right: a box for each key, the words between them as they are
float Wide(const std::string& acKey) noexcept
{
    return std::max(24.f, 14.f + 8.6f * static_cast<float>(acKey.size()));
}

void Chain(Canvas& aCanvas, float aY, std::string_view aKeys) noexcept
{
    float needed = 0.f;
    for (size_t at = aKeys.find('{'); at != std::string_view::npos; at = aKeys.find('{', at + 1))
    {
        const size_t cEnd = aKeys.find('}', at);
        if (cEnd != std::string_view::npos)
            needed += Wide(KeyOf(aKeys.substr(at + 1, cEnd - at - 1))) + 13.f;
    }
    const float cFit = needed > kKeysWide ? kKeysWide / needed : 1.f;
    float x = kKeysAt;
    bool wasKey = false;
    size_t i = 0;
    while (i < aKeys.size())
    {
        if (aKeys[i] == ' ')
        {
            ++i;
            continue;
        }
        if (aKeys[i] == '{')
        {
            const size_t cEnd = aKeys.find('}', i);
            if (cEnd == std::string_view::npos)
                break;
            const std::string cKey = KeyOf(aKeys.substr(i + 1, cEnd - i - 1));
            i = cEnd + 1;
            if (wasKey)
            {
                aCanvas.Write(x - 3, aY + 2, 14, ">", 13, "#8C8470", "$EverywhereMediumFont", "center");
                x += 10;
            }
            const float cWide = Wide(cKey) * cFit;
            aCanvas.Box(x, aY + 2, cWide, 21, 0x2E2A20, 100, 0xB4A572, true);
            aCanvas.Write(x - 3, aY + 1, cWide + 6, cKey, 14, "#FFF3CC", "$EverywhereBoldFont", "center");
            x += cWide + 3;
            wasKey = true;
            continue;
        }
        const size_t cEnd = std::min(aKeys.find_first_of(" {", i), aKeys.size());
        std::string word(aKeys.substr(i, cEnd - i));
        i = cEnd;
        const bool cComma = !word.empty() && word.back() == ',';
        if (cComma)
            word.pop_back();
        if (cComma && word.empty()) // "{Jump}, hold {L}": a comma is one after the other too
        {
            aCanvas.Write(x - 3, aY + 2, 14, ">", 13, "#8C8470", "$EverywhereMediumFont", "center");
            x += 10;
            wasKey = false;
            continue;
        }
        const float cWide = 8.f + 7.4f * static_cast<float>(word.size());
        aCanvas.Write(x, aY + 2, cWide + 4, word, 14, "#C9C2AE");
        x += cWide + 2;
        wasKey = false;
    }
}

// Which parts stand on which page: a part is never cut in two unless it is longer than a page
std::vector<std::vector<Part>> Pages() noexcept
{
    std::vector<std::vector<Part>> pages(1);
    float y = kTop;
    for (Part& part : Parts())
    {
        const float cNeeds = kHead + kRow * static_cast<float>(part.Lines.size());
        if (y > kTop && y + cNeeds > kBottom)
            pages.emplace_back(), y = kTop;
        Part piece{part.cpName, part.cpWhen, {}};
        y += kHead;
        for (const Line& cLine : part.Lines)
        {
            if (y + kRow > kBottom)
            {
                pages.back().push_back(std::move(piece));
                pages.emplace_back(), y = kTop + kHead;
                piece = {part.cpName, part.cpWhen, {}};
            }
            piece.Lines.push_back(cLine);
            y += kRow;
        }
        pages.back().push_back(std::move(piece));
        y += 6;
    }
    return pages;
}

void RemovePage(void* apMovie) noexcept
{
    Invoke(apMovie, "_root.tgCombos.removeMovieClip", nullptr, 0);
}

void DrawPage(void* apMovie, uint32_t& aPage) noexcept
{
    const auto cPages = Pages();
    const uint32_t cCount = static_cast<uint32_t>(cPages.size());
    aPage = (aPage + cCount) % cCount;
    RemovePage(apMovie);
    const GFxValue cClip[]{Text("tgCombos"), Number(16000)};
    if (!Invoke(apMovie, "_root.createEmptyMovieClip", cClip, 2))
        return spdlog::warn("Combos: the journal can't be drawn on");
    Canvas canvas{apMovie};
    canvas.Box(0, 0, 1280, 720, 0x0B0A08, 100);
    canvas.Write(kKeysAt, 30, 700, "COMBOS AND ATTACKS", 28, "#FFFFFF", "$EverywhereBoldFont");
    canvas.Write(760, 40, 496, "Page " + std::to_string(aPage + 1) + " of " + std::to_string(cCount), 18, "#C9C2AE", "$EverywhereMediumFont", "right");
    canvas.Box(kKeysAt, 74, 1208, 1, 0xB4A572, 70);
    float y = kTop;
    for (const Part& cPart : cPages[aPage])
    {
        canvas.Write(kKeysAt, y + 4, 364, cPart.cpName, 17, "#E8D48A", "$EverywhereBoldFont");
        canvas.Write(kNameAt, y + 6, 856, Spell(cPart.cpWhen), 14, "#9C9584");
        canvas.Box(kKeysAt, y + kHead - 5, 1208, 1, 0x55503F, 80);
        y += kHead;
        for (const Line& cLine : cPart.Lines)
        {
            Chain(canvas, y, cLine.cpKeys);
            canvas.Write(kNameAt, y + 1, kNameWide, Spell(cLine.cpName), 15, "#FFFFFF");
            canvas.Write(kDoesAt, y + 2, kDoesWide, Spell(cLine.cpDoes), 14, "#B9B4A6");
            if (*cLine.cpNext)
                canvas.Write(kNextAt, y + 2, kNextWide, "then " + Spell(cLine.cpNext), 14, "#A9C48B");
            y += kRow;
        }
        y += 6;
    }
    canvas.Write(kKeysAt, 682, 1208, "Left click, " + KeyOf("D") + " or wheel down: next page      " + KeyOf("A") + " or wheel up: page back      Esc or right click: close", 15, "#C9C2AE", "$EverywhereMediumFont", "center");
}
