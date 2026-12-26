"""Small jobs that NPCs give to players: bring something, or take a message to someone in another part of town. What
counts as done is decided here from what the player's game says is in their bag, never by the AI. For npchelper.py."""
import hashlib, json, threading
from pathlib import Path

# number in Skyrim.esm: (one, more than one, gold for each)
THINGS = {
    "34C5D": ("bottle of Nord mead", "bottles of Nord mead", 12), "34C5E": ("bottle of ale", "bottles of ale", 10), "3133B": ("bottle of Alto wine", "bottles of Alto wine", 18),
    "5ACE4": ("iron ingot", "iron ingots", 14), "5ACE5": ("steel ingot", "steel ingots", 30), "5AD93": ("corundum ingot", "corundum ingots", 55), "71CF3": ("chunk of iron ore", "chunks of iron ore", 8),
    "33760": ("piece of charcoal", "pieces of charcoal", 8), "DB5D2": ("piece of leather", "pieces of leather", 18), "800E4": ("leather strip", "leather strips", 8),
    "3AD74": ("wolf pelt", "wolf pelts", 20), "3AD75": ("ice wolf pelt", "ice wolf pelts", 28), "6F993": ("piece of firewood", "pieces of firewood", 7),
    "77E1C": ("blue mountain flower", "blue mountain flowers", 8), "77E1D": ("red mountain flower", "red mountain flowers", 8), "77E1E": ("purple mountain flower", "purple mountain flowers", 8),
    "4B0BA": ("bundle of wheat", "bundles of wheat", 8), "34D22": ("string of garlic", "strings of garlic", 8), "34CDF": ("pile of salt", "piles of salt", 9),
    "3AD5E": ("measure of fire salts", "measures of fire salts", 75), "3AD76": ("measure of vampire dust", "measures of vampire dust", 45), "3AD64": ("giant's toe", "giant's toes", 60),
    "2E4E2": ("petty soul gem", "petty soul gems", 25), "64B3D": ("sweetroll", "sweetrolls", 12), "64B3F": ("cabbage", "cabbages", 6), "64B41": ("potato", "potatoes", 5),
    "64B40": ("carrot", "carrots", 5),
    "1D4EC": ("torch", "torches", 8), "A": ("lockpick", "lockpicks", 9),
}
WANTS = (  # words in who they are: what they'd ask for and how many
    (("smith", "forge"), {"5ACE4": 5, "5ACE5": 3, "71CF3": 6, "33760": 4, "DB5D2": 4, "5AD93": 2, "6F993": 6}),
    (("apothecary", "alchemist", "arcadia", "healer", "priest"), {"77E1C": 5, "77E1D": 5, "77E1E": 5, "34D22": 4, "3AD64": 1, "3AD76": 1, "4B0BA": 5}),
    (("wizard", "mage", "sorcerer", "farengar"), {"2E4E2": 3, "3AD5E": 1, "3AD76": 2, "77E1E": 4, "34CDF": 4}),
    (("innkeeper", "hulda", "bard", "food"), {"34C5D": 4, "34C5E": 5, "3133B": 2, "64B41": 6, "6F993": 6}),
    (("guard", "soldier", "legate", "warrior"), {"34C5D": 2, "64B3D": 1, "3AD74": 3, "1D4EC": 3, "DB5D2": 3}),
    (("thief", "assassin", "pickpocket"), {"A": 6, "34C5D": 2, "3133B": 2}),
    (("",), {"6F993": 5, "64B3F": 4, "34C5E": 3, "34D22": 3, "34CDF": 3, "3AD74": 2, "64B3D": 2, "4B0BA": 4}),
)
PEOPLE = {
    "Whiterun": ("Hulda", "Adrianne Avenicci", "Belethor", "Carlotta Valentia", "Heimskr", "Farengar Secret-Fire", "Eorlund Gray-Mane", "Danica Pure-Spring"),
    "Riverwood": ("Gerdur", "Alvor", "Lucan Valerius", "Orgnar"),
    "Solitude": ("Corpulus Vinius", "Angeline Morrard", "Beirand", "Sayma", "Jala", "Noster Eagle-Eye"),
    "Windhelm": ("Elda Early-Dawn", "Oengul War-Anvil", "Sadri", "Nurelion", "Niranye"),
    "Riften": ("Keerava", "Balimund", "Haelga", "Marise Aravel", "Elgrim"),
    "Markarth": ("Kleppr", "Ghorza gra-Bagol", "Bothela", "Lisbet", "Hogni Red-Arm"),
    "Falkreath": ("Valga Vinicia", "Lod", "Zaria", "Solaf"),
    "Dawnstar": ("Thoring", "Rustleif", "Frida"),
    "Morthal": ("Jonna", "Lami", "Falion"),
    "Winterhold": ("Dagur", "Birna", "Tolfdir", "Urag gro-Shub"),
}
MESSAGES = ("the thing they talked about last week is settled, and there's no need to worry anymore", "what was borrowed has to come back before the week is over",
            "there's a place at the table for them tomorrow evening", "a letter has come that they'll want to read for themselves", "they were right about it all along, and an apology is owed",
            "a delivery is late and won't be here before Morndas", "someone has been asking questions about them in the inn")
LASTS, REST, MOST = 7 * 24, 24, 5  # hours in the game that a job stays open and that someone needs before the next one, jobs per player

class Errands:
    def __init__(self):
        self.lock, self.books = threading.Lock(), {}

    def book(self, world):
        path = Path(world) / "npcs" / "errands.json"
        if str(path) not in self.books:
            try:
                self.books[str(path)] = json.loads(path.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                self.books[str(path)] = {}
        return path, self.books[str(path)]

    def save(self, path, book):
        path.parent.mkdir(exist_ok=True)
        temporary = path.with_suffix(".tmp")
        temporary.write_text(json.dumps(book, ensure_ascii=False, indent=1), encoding="utf-8")
        temporary.replace(path)


ERRANDS = Errands()


def bag(text):
    """'34C5D:4,A:2' from the player's game"""
    out = {}
    for part in text.split(","):
        number, _, count = part.partition(":")
        if count.isdigit():
            out[number.upper()] = out.get(number.upper(), 0) + int(count)
    return out


def describe(job):
    if job["kind"] == "bring":
        one, more, _ = THINGS[job["item"]]
        return f"bring {job['by']} {job['count']} {one if job['count'] == 1 else more}"
    return f"tell {job['to']} in {job['town']} that {job['message']}"


class Errand:
    """Between one NPC and one player, for one conversation."""

    def __init__(self, f, now, traits):
        self.f, self.now = f, now
        self.npc, self.player = f["npc"], f["player"]
        self.key = f["key"].lower()
        self.can = "child" not in traits and f.get("combat") != "1" and not self.key.startswith("temp") and f.get("event") != "1"
        self.offer = self.open = self.message = None
        self.has_it = False
        if not self.can:
            return
        with ERRANDS.lock:
            path, book = ERRANDS.book(f["world"])
            mine = book.setdefault(self.player, [])
            before = len(mine)
            mine[:] = [j for j in mine if abs(now - j["at"]) < (REST if j.get("done") else LASTS)]
            if len(mine) != before:
                ERRANDS.save(path, book)
            jobs = [dict(j) for j in mine]
        self.open = next((j for j in jobs if j["key"] == self.key and not j.get("done")), None)
        self.message = next((j for j in jobs if j["kind"] == "tell" and j["to"] == self.npc and not j.get("done")), None)
        if not any(j["key"] == self.key for j in jobs) and sum(not j.get("done") for j in jobs) < MOST:
            self.offer = self.think(" ".join(traits).lower() + " " + self.npc.lower())
        self.has_it = bool(self.open and self.open["kind"] == "bring" and bag(f.get("has", "")).get(self.open["item"], 0) >= self.open["count"])

    def think(self, who):
        """What they need today. The same all day, however often they're asked."""
        dice = int(hashlib.sha256(f"{self.key}{self.now // 24}".encode()).hexdigest()[:12], 16)
        place = self.f.get("place", "")
        town = next((t for t in PEOPLE if t.lower() in place.lower()), "")
        others = [p for p in PEOPLE.get(town, ()) if p != self.npc and p not in self.f.get("nearby", "")]
        job = {"by": self.npc, "key": self.key, "at": self.now}
        if others and dice % 3 == 0:
            return {**job, "kind": "tell", "to": others[dice // 7 % len(others)], "town": town, "message": MESSAGES[dice // 91 % len(MESSAGES)], "gold": 25 + dice // 13 % 4 * 5}
        wants = next(w for words, w in WANTS if any(x in who for x in words))
        item = sorted(wants)[dice // 7 % len(wants)]
        count = max(1, wants[item] - dice // 91 % 2)
        return {**job, "kind": "bring", "item": item, "count": count, "gold": min(150, 10 + count * THINGS[item][2])}

    def prompt(self):
        out = []
        if self.message:
            out.append(f"{self.player} comes with a message for you from {self.message['by']}: {self.message['message']}. React to it, and thank them for coming, you give them {self.message['gold']} gold for it.")
        if self.open:
            out.append(f"You asked {self.player} to {describe(self.open)}. " + (f"They have everything with them right now. If they give it to you or say they have it, take it: DONE. You pay {self.open['gold']} gold."
                       if self.has_it else "They haven't done it yet." if self.open["kind"] == "bring" else f"They still have to go to {self.open['to']}, who pays them."))
        elif self.offer:
            out.append(f"There is a small thing you need someone for: {describe(self.offer)}, for {self.offer['gold']} gold. If {self.player} asks for work or wants to help you, ask them to do exactly this and name the reward: WORK. Otherwise you may leave it unsaid.")
        return "\n".join(out)

    def choices(self):
        out = []
        if self.offer:
            out.append(f"WORK: you give {self.player} the small job described above, and say what it is and what you pay")
        if self.has_it:
            out.append(f"DONE: you take what {self.player} brought you and pay them")
        return out

    def change(self, job, **values):
        with ERRANDS.lock:
            path, book = ERRANDS.book(self.f["world"])
            for j in book.setdefault(self.player, []):
                if j["key"] == job["key"] and j["at"] == job["at"]:
                    j.update(values)
            ERRANDS.save(path, book)

    def arrive(self):
        """Before the AI says anything: a message is brought by saying hello."""
        if not self.message:
            return []
        job = self.message
        self.change(job, done=True, at=self.now)
        return [f"!paid {job['gold']}", f"#Done: the message from {job['by']} to {self.npc}. You got {job['gold']} gold."]

    def decide(self, word):
        """(lines for the game, what to remember)"""
        if word == "WORK" and self.offer:
            with ERRANDS.lock:
                path, book = ERRANDS.book(self.f["world"])
                book.setdefault(self.player, []).append(self.offer)
                ERRANDS.save(path, book)
            what = describe(self.offer)
            return [f"#New errand: {what}. Reward {self.offer['gold']} gold."], f"({self.npc} asked {self.player} to {what}, for {self.offer['gold']} gold)"
        if word == "DONE" and self.has_it:
            job = self.open
            self.change(job, done=True, at=self.now)
            return [f"!trade {job['item']} {job['count']} {job['gold']}", f"#Done: {describe(job)}. You got {job['gold']} gold."], f"({self.player} brought it, {self.npc} paid {job['gold']} gold)"
        return [], ""