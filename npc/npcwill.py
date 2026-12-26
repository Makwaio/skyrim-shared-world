"""What an NPC wants: who likes weed, what the law says where they are, what they can do and what they decide. For npchelper.py."""
import hashlib, json, re
from pathlib import Path

from npcerrand import Errand

KINDS = ("joint", "blunt", "bong", "gourd pipe", "long pipe", "bone pipe")
WIZARDS = ("farengar", "savos aren", "mirabelle", "tolfdir", "faralda", "colette", "drevis", "phinis", "sergius", "urag", "ancano", "j'zargo", "brelyna", "onmund", "enthir",
           "nelacar", "wylandriah", "sybille", "calcelmo", "aicantar", "wuunferth", "falion", "neloth", "talvas", "madena", "wizard", "mage", "sorcerer")
IMPERIALS = ("imperial soldier", "imperial guard", "legate", "general tullius", "legionnaire", "captain aldis", "penitus")
LAWS = {  # the first place in here that is part of where they are. laws.json next to this file changes or adds
    "Whiterun": [1, "Weed is legal in Whiterun and people here are relaxed about it. Smoking in the street or the inn is normal."],
    "Winterhold": [1, "Weed is legal in Winterhold: the College has always smoked, and the few people left in town are used to it."],
    "Riften": [1, "Weed is officially frowned on in Riften, but nobody cares and half the town sells it."],
    "Morthal": [1, "Weed is legal in Morthal. It grows well in the marsh."],
    "Raven Rock": [1, "Weed is legal on Solstheim, the Dunmer see it as an old custom."],
    "Falkreath": [1, "Weed is tolerated in Falkreath, as long as nobody makes trouble."],
    "Dawnstar": [1, "Weed is tolerated in Dawnstar, miners and sailors smoke it after work."],
    "Solitude": [0, "Weed is illegal in Solitude and all of Haafingar. The Imperial Legion fines people for it."],
    "Haafingar": [0, "Weed is illegal in Haafingar. The Imperial Legion fines people for it."],
    "Windhelm": [0, "Weed is illegal in Windhelm. Ulfric's guards are strict about it."],
    "Eastmarch": [0, "Weed is illegal in Eastmarch, though far from Windhelm few people care."],
    "Markarth": [0, "Weed is illegal in Markarth, and the guards take bribes about it."],
    "The Reach": [0, "Weed is illegal in the Reach, though out in the hills few people care."],
}
ACTION = re.compile(r"^[\W_]*(?:ACTION\W+)?(SMOKE|TAKE|REFUSE|FOLLOW|COME|STAY|FIGHT|ARREST|WORK|DONE|NONE)\b([^\n]*)")

ASKS_ALONG = re.compile(r"\b(come (with|along)|follow|join (me|us)|travel|at my side|go with)\b", re.I)
SENDS_AWAY = re.compile(r"\b(part ways|go home|leave me|stop following|you can go|we're done|dismissed)\b", re.I)


def law(place):
    laws = dict(LAWS)
    try:
        laws.update(json.loads((Path(__file__).resolve().parent / "laws.json").read_text(encoding="utf-8-sig")))
    except (OSError, ValueError):
        pass
    return next((laws[name] for name in laws if name.lower() in place.lower()), [1, "Out here there is no law about weed."])


def openness(key, name, race, traits, place):
    """How much someone likes the idea of smoking, 0 to 100. The same every time for the same person."""
    dice = int(hashlib.sha256(key.lower().encode()).hexdigest()[:8], 16)
    low = name.lower()
    if "wizard" in traits or any(w in low for w in WIZARDS):
        return 90 + dice % 10  # all wizards smoke
    if "imperial" in traits or any(w in low for w in IMPERIALS) or ("guard" in traits and "Solitude" in place):
        return 3 + dice % 18
    if "guard" in traits:
        return 12 + dice % 40
    score = 18 + dice % 60 + {"khajiit": 18, "dark elf": 8, "high elf": -10}.get(race.lower(), 0)
    return max(0, min(100, score + (8 if law(place)[0] else -12)))


def loyalty(key, name, traits):
    """How well someone has to know a player before they'd leave everything behind for them, 0 to 100."""
    dice = int(hashlib.sha256(("follow" + key.lower()).encode()).hexdigest()[:8], 16)
    text = (name + " " + traits).lower()
    if "lydia" in text or "housecarl" in text or "mercenary" in text:
        return 0
    if any(w in text for w in ("guard", "jarl", "imperial", "stormcloak", "legate", "steward")):
        return 60 + dice % 35  # sworn to something else
    if any(w in text for w in ("warrior", "ranger", "scout", "knight", "barbarian", "thief", "assassin", "bandit", "wizard")):
        return 10 + dice % 35
    return 30 + dice % 45


class Will:
    """What this NPC could do right now, and how they feel about it."""

    def __init__(self, f, data):
        self.f, self.data = f, data
        self.more = []  # lines for the game besides the action
        self.traits = [t for t in f.get("traits", "").split(",") if t]
        self.name, self.player, self.place = f["npc"], f["player"], f.get("place", "")
        self.is_child = "child" in self.traits
        self.offered = [] if self.is_child else [k for k in f.get("carries", "").split(",") if k in KINDS]
        self.legal, self.law = law(self.place)
        self.score = openness(f["key"], self.name, f.get("race", ""), self.traits, self.place)
        self.swayed = data.setdefault("swayed", {})  # by player
        self.mood = self.score + self.swayed.get(self.player, 0)
        self.bond = data.setdefault("bond", {})  # how much they've come to like each player
        self.would_follow = self.bond.get(self.player, 0) >= loyalty(f["key"], self.name, f.get("traits", ""))
        self.would_smoke = self.mood >= 45
        self.stash = data.setdefault("stash", {})
        self.errand = Errand(f, self.now(), self.traits)
        self.own = [] if self.is_child else [k for k in KINDS if self.stash.get(k, 0) > 0] or (["long pipe"] if self.score >= 90 else [])

        # Someone could see it, and that would get them in trouble
        self.can_come = bool({"watched", "unseen"} & set(self.traits)) and not self.is_child and self.would_smoke and bool(self.offered or self.own) and not {"follows", "hascompanion"} & set(self.traits)
        risky = not self.legal or bool({"guard", "imperial"} & set(self.traits))
        self.not_here = "watched" in self.traits and risky and (self.can_come or "follows" in self.traits)
        self.is_there = f.get("event") == "1" and "quiet place" in f["text"] and data.get("outing", {}).get("player") == self.player

    def choices(self):
        out = []
        if self.can_come:
            out.append(f"COME: you go along with {self.player} to a quiet place nearby where nobody sees you, and smoke there" + ("" if self.not_here else ", only when they ask you to go somewhere quiet or private"))
        if self.not_here:
            pass
        elif self.offered and self.would_smoke:
            out += [f"SMOKE and which ({', '.join(self.offered)}): you smoke what {self.player} has with them, only when they offer it to you or agree to share",
                    "TAKE and which: they give it to you and you keep it for later"]
        if self.own and self.would_smoke and not self.not_here:
            out.append(f"SMOKE OWN: you smoke your own {self.own[0]}")
        if self.offered or self.own:
            out.append("REFUSE: they ask you something and you turn it down")
        if "follows" in self.traits:
            out.append(f"STAY: you stop travelling with {self.player}")
        elif self.would_follow and "hascompanion" not in self.traits:
            out.append(f"FOLLOW: you leave with {self.player} as their companion and fight at their side, only when they ask you to come along and you agree")
        out += self.errand.choices()
        out.append("FIGHT: you attack them, only after a serious threat or insult and if you are the type")
        if "guard" in self.traits:
            out.append("ARREST: you put a fine on them, only for a real crime" + ("" if self.legal else " or for weed"))
        return out + ["NONE: you just talk, the usual choice"]

    def prompt(self):
        if self.is_child:
            return "You are a child. If anyone talks about weed, alcohol or anything else for adults, you want nothing to do with it and change the subject."
        if self.mood >= 65:
            feeling = f"You like weed. When {self.player} offers you some, or wants to smoke with you, you say yes and do it."
        elif self.mood >= 45:
            feeling = "You're curious about weed but unsure. One good reason, a bit of friendly pushing or a nice moment is enough and you do it."
        elif self.mood >= 20:
            feeling = "Weed isn't really your thing and you refuse this time, in your own way. A really good argument, a favour or friendship can bring you a little closer, and you can let that show."
        else:
            feeling = "You're against weed and you refuse this time, clearly and in your own way."
        job = next((t[4:] for t in self.traits if t.startswith("job:")), "")
        return "\n\n".join(p for p in (
            f"Your kind of work or training: {job}." if job else "",
            "You are a guard on duty." if "guard" in self.traits else "",
            f"You travel with {self.player} as their companion." if "follows" in self.traits else "",
            self.law, feeling,
            f"{self.player} just broke the law about weed in front of you, and you or another guard warned them before. Fine them now: ARREST." if self.must_fine() else
            f"If {self.player} smokes here, you warn them this once." if "guard" in self.traits and not self.legal else "",
            f"You and {self.player} went off together to smoke where nobody can see you, and this is the place. You smoke now: SMOKE." if self.is_there else
            f"Other people can see you here and you could get in trouble, so you don't smoke on this spot, whatever they say. If {self.player} offers or wants to smoke with you, say it has to be somewhere quiet"
            + (" and that they should lead the way: COME." if self.can_come else ", out of sight, and that you'll smoke there.") if self.not_here else
            f"If {self.player} would rather smoke somewhere quiet or private with you, you're happy to go there with them: COME." if self.can_come else "",
            "" if {"follows", "hascompanion"} & set(self.traits) or self.not_here else
            f"You've come to trust {self.player}. If they ask you to come along or travel with them, you say yes and go: FOLLOW." if self.would_follow else
            f"You have your own life, work and duties here. If {self.player} asks you to come along, you turn that down for now and say why: you don't know them well enough to leave all that behind.",
            self.errand.prompt(),
            "You smoked not long ago and you're high right now: slower, warmer, easily amused." if self.is_high() else "",
            f"{self.player} has with them: {', '.join('a ' + k for k in self.offered)}." if self.offered else f"{self.player} has nothing to smoke with them.",
            "You decide for yourself what you do. Start your answer with one line that holds only what you do and a number, then on the next line the words you say. "
            "The number is how much the last words of the other person moved you: 0 not at all, 1 a little, 2 quite, 3 a lot. What you can do:\n- " + "\n- ".join(self.choices()),
            "Example:\nNONE 1\nThat's kind of you to say.") if p)

    def smokes_illegally(self):
        return self.f.get("event") == "1" and "smokes weed" in self.f["text"] and not self.legal and "guard" in self.traits

    def must_fine(self):
        return self.smokes_illegally() and self.now() - self.data.get("warned", {}).get(self.player, -999) < 72

    def now(self):
        return int(self.f.get("month", 8)) * 31 * 24 + int(self.f.get("day", 1)) * 24 + int(self.f.get("hour", 12))

    def is_high(self):
        return 0 <= self.now() - self.data.get("smoked", -99) < 2

    def sway(self, amount):
        self.swayed[self.player] = min(100, self.swayed.get(self.player, 0) + amount)

    def decide(self, line):
        """From the first line of the AI to (what the game should do, what to remember)."""
        m = ACTION.match(line or "")
        if self.is_child:
            return "", ""
        if self.must_fine():  # the law isn't a matter of taste
            return "arrest", f"({self.name} fined {self.player})"
        if self.smokes_illegally() and "smoked" not in self.data:
            self.data.setdefault("warned", {})[self.player] = self.now()
        if "follows" in self.traits and SENDS_AWAY.search(self.f["text"]):  # a player can always send them home
            return "stay", f"({self.name} stopped travelling with {self.player})"
        if self.is_there:  # what they came for
            wanted = self.data.pop("outing").get("kind", "")
            if wanted in self.offered:  # what they agreed on
                self.offered = [wanted]
            if not self.offered and not self.own:
                return "stay", f"({self.name} went back, there was nothing to smoke)"
            m = ACTION.match(line) if m and m[1] == "SMOKE" else ACTION.match("SMOKE 1" if self.offered else "SMOKE OWN 1")
        if self.is_child or not m:
            return "", ""
        word, rest, me, player = m[1], m[2].lower(), self.name, self.player
        if word in ("WORK", "DONE"):
            self.more, happened = self.errand.decide(word)
            if word == "DONE" and happened:
                self.bond[player] = min(100, self.bond.get(player, 0) + 12)
            return "", happened
        moved = min(3, int((re.findall(r"\d", rest) or ["0"])[0]))
        self.bond[player] = min(100, self.bond.get(player, 0) + 3 * moved)
        if word == "REFUSE" and ASKS_ALONG.search(self.f["text"]):
            self.bond[player] = min(100, self.bond[player] + 4)
            return "", f"({me} didn't come along)"
        if word == "REFUSE":  # every try counts a little, good words count more
            self.sway(4 + 7 * moved)
            return "", f"({me} turned it down)"
        if word == "SMOKE" and self.not_here:
            if not self.can_come:
                return "", ""
            word = "COME"
        if word == "COME":
            if not self.can_come:
                return "", ""
            said = self.f["text"].lower()
            self.data["outing"] = {"player": player, "at": self.now(), "kind": next((k for k in KINDS if k in rest or k in said), "")}
            self.bond[player] = min(100, self.bond[player] + 5)
            return "come", f"({me} went along with {player} to find a quiet place to smoke)"
        if word in ("SMOKE", "TAKE"):
            if not self.would_smoke:
                return "", ""
            is_own = word == "SMOKE" and (bool(re.search(r"\bown\b", rest)) or not self.offered)
            have = self.own if is_own else self.offered
            if not have:
                return "", ""
            kind = next((k for k in have if k in rest), "") or max(have, key=lambda k: self.f["text"].lower().rfind(k))  # what they talked about
            if word == "TAKE":
                self.stash[kind] = self.stash.get(kind, 0) + 1
                return f"take {kind}", f"({me} took {player}'s {kind} to keep)"
            if is_own and self.stash.get(kind, 0) > 0:
                self.stash[kind] -= 1
            self.data["smoked"] = self.now()
            self.sway(10)
            self.bond[player] = min(100, self.bond[player] + 10)
            return f"smoke {'own' if is_own else 'theirs'} {kind}", f"({me} smoked {'their own' if is_own else player + chr(39) + 's'} {kind})"
        if word == "FOLLOW" and self.would_follow and not {"follows", "hascompanion"} & set(self.traits):
            return "follow", f"({me} went along with {player})"
        if word == "STAY" and "follows" in self.traits:
            return "stay", f"({me} stopped travelling with {player})"
        if word == "FIGHT":
            return "fight", f"({me} attacked {player})"
        if word == "ARREST" and "guard" in self.traits:
            return "arrest", f"({me} fined {player})"
        return "", ""


def first_line(pieces):
    """The line with the decision, then everything after it. Without one everything is talk."""
    rest, pieces = "", iter(pieces)
    for piece in pieces:
        rest += piece
        if "\n" in rest.lstrip() or len(rest) > 120:
            break
    line, _, after = rest.lstrip().partition("\n")
    if not ACTION.match(line):
        line, after = "", rest
    elif len(line) > 30 and (m := re.match(r"^(\W*[A-Z]{4,6}(?: OWN)?(?: (?:" + "|".join(KINDS) + r"))?(?: \d)?)\W+(.+)", line)):
        line, after = m[1], m[2] + "\n" + after  # it forgot the new line
    yield line
    yield after
    yield from pieces
