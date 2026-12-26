"""Talking NPCs: the game server hands over what a player says to an NPC, this answers like that NPC would.
py -3.12 npchelper.py [--port 8350] [--llama llama-server.exe --model gemma.gguf] [--only backup]
Player2 (the app on this PC) answers first, the small AI on the graphics card when Player2 can't.
POST /talk, form fields in, one sentence per line out. Only for programs on this PC. Only the standard library.
What an NPC remembers is in <world>/npcs/<npc>.json, so it goes wherever the world goes."""
import argparse, base64, difflib, json, logging, os, queue, re, socket, struct, subprocess, threading, time, urllib.error, urllib.parse, urllib.request, zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from npcwill import Will, first_line

HERE = Path(__file__).resolve().parent
KEEP, CONDENSE_AT = 24, 40  # lines kept word for word, and when the older ones become notes
MONTHS = ("Morning Star", "Sun's Dawn", "First Seed", "Rain's Hand", "Second Seed", "Midyear", "Sun's Height",
          "Last Seed", "Hearthfire", "Frostfall", "Sun's Dusk", "Evening Star")
log = logging.getLogger("npc")


class NoAnswer(Exception):
    pass


# ---------------------------------------------------------------- the two AIs
def stream_chat(url, headers, body, first_timeout):
    """Yields the text as it comes. The timeout is for silence, not for the whole answer."""
    request = urllib.request.Request(url + "/chat/completions", json.dumps(body).encode(), {"Content-Type": "application/json", **headers})
    try:
        with urllib.request.urlopen(request, timeout=first_timeout) as response:
            for raw in response:
                line = raw.decode("utf-8", "replace").strip()
                if not line.startswith("data:") or line.endswith("[DONE]"):
                    continue
                data = json.loads(line[5:])
                if data.get("error"):
                    raise NoAnswer(str(data["error"])[:200])
                for choice in data.get("choices", []):
                    text = (choice.get("delta") or {}).get("content")
                    if text:
                        yield text
    except urllib.error.HTTPError as e:
        raise NoAnswer(f"{e.code} {e.read()[:200].decode('utf-8', 'replace')}") from e
    except (OSError, ValueError) as e:
        raise NoAnswer(repr(e)) from e


class Player2:
    name = "Player2"

    def __init__(self):
        self.down_until = 0.0
        self.last_talk = 0.0
        threading.Thread(target=self.keep_alive, daemon=True).start()

    def url(self):
        port = Path(os.environ.get("APPDATA", "")) / "game.player2.client" / "api.port"
        return f"http://127.0.0.1:{port.read_text().strip() if port.is_file() else '4315'}/v1"

    def headers(self):
        """player2.json next to this file: {"game_id": "..."}. With our own id its free model is free."""
        try:
            settings = json.loads((HERE / "player2.json").read_text(encoding="utf-8-sig"))
        except (OSError, ValueError):
            settings = {}
        return {"player2-game-key": settings["game_id"]} if settings.get("game_id") else {}

    def keep_alive(self):  # Player2 wants to hear once a minute that the game is still being played
        while True:
            time.sleep(60)
            if time.time() - self.last_talk < 600:
                try:
                    urllib.request.urlopen(urllib.request.Request(self.url() + "/health", headers=self.headers()), timeout=5).close()
                except OSError:
                    pass

    def chat(self, messages, max_tokens):
        if time.time() < self.down_until:
            raise NoAnswer("Player2 failed a moment ago")
        self.last_talk = time.time()
        try:
            # Its models may think before they talk, and that counts too
            yield from stream_chat(self.url(), self.headers(), {"model": "player2", "stream": True, "max_tokens": max_tokens + 1200, "messages": messages}, 15)
        except NoAnswer:
            self.down_until = time.time() + 60
            raise


class Backup:
    """llama.cpp with a small model. Starts when it's needed and stops after ten quiet minutes, to leave the game its graphics memory."""
    name = "backup"

    def __init__(self, program, model, port=8351):
        self.program, self.model, self.port = program, model, port
        self.process = None
        self.last_talk = 0.0
        self.lock = threading.Lock()
        threading.Thread(target=self.stop_when_quiet, daemon=True).start()

    def is_up(self):
        try:
            with urllib.request.urlopen(f"http://127.0.0.1:{self.port}/health", timeout=2) as r:
                return r.status == 200
        except OSError:
            return False

    def start(self):
        with self.lock:
            self.last_talk = time.time()
            if self.process and self.process.poll() is None and self.is_up():
                return
            if not Path(self.program).is_file() or not Path(self.model).is_file():
                raise NoAnswer("the backup isn't installed")
            if not self.process or self.process.poll() is not None:
                log.info("starting the backup")
                self.process = subprocess.Popen(
                    [str(self.program), "-m", str(self.model), "--host", "127.0.0.1", "--port", str(self.port), "-ngl", "99", "-c", "16384", "-np", "4", "--jinja"],
                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            end = time.time() + 60
            while time.time() < end and self.process.poll() is None:
                if self.is_up():
                    return
                time.sleep(0.3)
            raise NoAnswer("the backup didn't start")

    def stop(self):
        if self.process and self.process.poll() is None:
            log.info("stopping the backup")
            self.process.terminate()
        self.process = None

    def stop_when_quiet(self):
        while True:
            time.sleep(30)
            with self.lock:
                if self.process and time.time() - self.last_talk > 600:
                    self.stop()

    def chat(self, messages, max_tokens):
        self.start()
        yield from stream_chat(f"http://127.0.0.1:{self.port}/v1", {}, {"model": "local", "stream": True, "max_tokens": max_tokens, "temperature": 0.8,
                               "chat_template_kwargs": {"enable_thinking": False}, "messages": messages}, 60)


def right_names(text, names):
    """Irelith, standing next to Irileth, is Irileth."""
    known = {w for w in re.findall(r"[A-Za-z'-]{4,}", names) if w[0].isupper()}

    def fix(match):
        word = match.group()
        if word in known:
            return word
        close = difflib.get_close_matches(word, known, 1, 0.7)
        return close[0] if close and close[0][0] == word[0] else word

    return re.sub(r"\b[A-Z][A-Za-z'-]{3,}", fix, text)


class Ears:
    """Writes out what players say: whisper.cpp with a small English model, on the processor. Starts when somebody first
    speaks and stops after half an hour without."""

    def __init__(self, program, model, port):
        self.program, self.model, self.port = Path(program), Path(model), port
        self.process = None
        self.last = 0.0
        self.lock = threading.Lock()  # one at a time, it uses several processor cores
        threading.Thread(target=self.stop_when_quiet, daemon=True).start()

    def is_up(self):
        try:
            with socket.create_connection(("127.0.0.1", self.port), 1):
                return True
        except OSError:
            return False

    def start(self):
        if self.process and self.process.poll() is None and self.is_up():
            return
        if not self.program.is_file() or not self.model.is_file():
            raise NoAnswer("whisper isn't installed")
        log.info("starting whisper")
        self.process = subprocess.Popen(
            [str(self.program), "-m", str(self.model), "--host", "127.0.0.1", "--port", str(self.port), "-t", "6", "-l", "en", "-nt"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        end = time.time() + 30
        while time.time() < end and self.process.poll() is None:
            if self.is_up():
                return
            time.sleep(0.1)
        raise NoAnswer("whisper didn't start")

    def stop(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
        self.process = None

    def stop_when_quiet(self):
        while True:
            time.sleep(60)
            with self.lock:
                if self.process and time.time() - self.last > 1800:
                    log.info("stopping whisper")
                    self.stop()

    def hear(self, samples, names):
        """Samples: 16000 per second, 16 bit, one channel. The words, without what whisper makes up for silence."""
        began = time.time()
        seconds = len(samples) / 32000
        header = b"RIFF" + struct.pack("<I", 36 + len(samples)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 16000, 32000, 2, 16) + b"data" + struct.pack("<I", len(samples))
        hint = f"Talking to someone in Skyrim. {names}." if names else "Talking to someone in Skyrim."
        # It always looks at 30 seconds, most of them empty: only as much as was said, and a bit
        frames = min(1500, int(seconds * 50) + 128)
        fields = {"response_format": "json", "temperature": "0.0", "prompt": hint, "audio_ctx": str(frames)}
        edge = "npc-helper-edge-7d1f"
        body = b"".join(f'--{edge}\r\nContent-Disposition: form-data; name="{k}"\r\n\r\n{v}\r\n'.encode() for k, v in fields.items())
        body += f'--{edge}\r\nContent-Disposition: form-data; name="file"; filename="a.wav"\r\nContent-Type: audio/wav\r\n\r\n'.encode() + header + samples + f"\r\n--{edge}--\r\n".encode()
        with self.lock:
            self.last = time.time()
            self.start()
            try:
                request = urllib.request.Request(f"http://127.0.0.1:{self.port}/inference", body, {"Content-Type": f"multipart/form-data; boundary={edge}"})
                with urllib.request.urlopen(request, timeout=45) as response:
                    text = json.loads(response.read().decode("utf-8", "replace")).get("text", "")
            except (OSError, ValueError) as e:
                raise NoAnswer(repr(e)) from e
        text = " ".join(re.sub(r"\[[^\]]*\]|\([^)]*\)|\*[^*]*\*", " ", text).split())
        if not re.search(r"[A-Za-z0-9]", text) or text.lower().strip(" .!") == "you":  # what it writes for silence
            text = ""
        text = right_names(text, names)
        log.info("heard %.1f s of speech in %.1f s: %s", seconds, time.time() - began, text)
        return text

class Mouth:
    """Speaks what NPCs say, with npcvoice.py in a Python of its own. voices.json says who sounds like what, it's read
    again when it changes. Without it, or while it's starting, NPCs only have subtitles."""

    def __init__(self, python, port):
        self.python, self.port = Path(python), port
        self.process = None
        self.up = False
        self.last = 0.0
        self.lock = threading.Lock()
        self.cast, self.cast_time = {}, None
        threading.Thread(target=self.stop_when_quiet, daemon=True).start()

    def wake(self):
        """Starts it in the background, it needs about ten seconds."""
        with self.lock:
            self.last = time.time()
            if self.process and self.process.poll() is None or not self.python.is_file():
                return
            log.info("starting the voices")
            self.up = False
            home = self.python.parents[2]
            env = {**os.environ, "HF_HOME": str(home / "hf")}
            if (home / "hf" / "all-voices").is_file():
                env["HF_HUB_OFFLINE"] = "1"  # everything is here, no need to ask the internet
            self.process = subprocess.Popen([str(self.python), str(HERE / "npcvoice.py"), "--port", str(self.port), "--parent", str(os.getpid())], env=env,
                                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))

    def stop(self):
        if self.process and self.process.poll() is None:
            self.process.terminate()
        self.process, self.up = None, False

    def stop_when_quiet(self):
        while True:
            time.sleep(60)
            with self.lock:
                if self.process and time.time() - self.last > 1800:
                    log.info("stopping the voices")
                    self.stop()

    def who(self, f):
        """The voice and pitch of this NPC: by name, else one that fits, always the same one."""
        file = HERE / "voices.json"
        try:
            if file.stat().st_mtime != self.cast_time:
                self.cast, self.cast_time = json.loads(file.read_text(encoding="utf-8-sig")), file.stat().st_mtime
        except (OSError, ValueError) as e:
            log.warning("voices.json: %s", e)
        cast = self.cast
        chosen = cast.get("npcs", {}).get(f["npc"])
        number = zlib.crc32(f["key"].encode())
        traits = f.get("traits", "").split(",")
        if not chosen:
            kinds = [k for k in ("child", "guard") if k in traits] + [f.get("race", "")]
            sex = "women" if f.get("sex") == "female" else "men"
            pool = next((cast[k][sex] for k in kinds if cast.get(k, {}).get(sex)), None) or cast.get("anyone", {}).get(sex) or ["javert"]
            chosen = pool[number % len(pool)]
        name, _, pitch = chosen.partition(" ")
        # A little different for everyone, so two people with the same voice aren't the same person
        return name, float(pitch or 1) * (1 + ((number >> 8) % 7 - 3) * 0.012 * (0 if pitch and f["npc"] in cast.get("npcs", {}) else 1))

    def speak(self, text, f):
        """Speech in base64, or nothing."""
        self.wake()
        url = f"http://127.0.0.1:{self.port}/"
        try:
            if not self.up:
                urllib.request.urlopen(url, timeout=0.3).close()
                self.up = True
            began = time.time()
            voice, pitch = self.who(f)
            query = urllib.parse.urlencode({"voice": voice, "pitch": f"{pitch:.3f}"})
            with urllib.request.urlopen(urllib.request.Request(f"{url}speak?{query}", text.encode()), timeout=8) as response:
                data = response.read()
            log.info("%s speaks %.1f s after %.1f s, %s %.2f", f["npc"], len(data) / 8000, time.time() - began, voice, pitch)
            return base64.b64encode(data).decode()
        except (OSError, ValueError) as e:
            log.info("no voice for %s: %r", f["npc"], e)
            return ""

PATIENCE = 4.0  # seconds without a word before the next AI is asked as well
SLOW_FOR = 180.0  # and that long the next one is asked almost at once
slow_until = {}


def answer(ais, messages, max_tokens=300, patience=PATIENCE):
    """From the first AI that says anything. The next one is asked too when one fails or takes long, and the
    first to talk is the one that is heard. Once it has started talking it isn't replaced."""
    heard, winner, problems = queue.Queue(), [], []

    def ask(ai):
        try:
            for text in ai.chat(messages, max_tokens):
                heard.put((ai, text, None))
                if winner and winner[0] is not ai:
                    return
            heard.put((ai, None, "said nothing"))
        except NoAnswer as e:
            heard.put((ai, None, str(e)))
        except Exception as e:  # a surprise in one must not silence the other
            log.exception("%s", ai.name)
            heard.put((ai, None, repr(e)))

    waiting, asked = list(ais), 0
    began, at = {}, 0.0
    while True:
        if waiting and time.monotonic() >= at:
            ai = waiting.pop(0)
            asked += 1
            began[ai.name] = time.monotonic()
            at = began[ai.name] + (min(patience, 0.5) if slow_until.get(ai.name, 0.0) > time.monotonic() else patience)
            threading.Thread(target=ask, args=(ai,), daemon=True).start()
        try:
            ai, text, problem = heard.get(timeout=max(0.01, at - time.monotonic()) if waiting else 90)
        except queue.Empty:
            if waiting:
                log.warning("%s takes long, asking %s too", ai.name, waiting[0].name)
                slow_until[ai.name] = time.monotonic() + SLOW_FOR
                continue
            raise NoAnswer("; ".join(problems) or "nobody answered in time") from None
        if winner:
            if ai is not winner[0]:
                continue
            if text is None:
                return
            yield text
        elif text is not None:
            winner.append(ai)
            waiting = []
            if time.monotonic() - began[ai.name] < patience:
                slow_until.pop(ai.name, None)
            log.info("answered by %s", ai.name)
            yield text
        else:
            problems.append(f"{ai.name}: {problem}")
            log.warning("%s: %s", ai.name, problem)
            asked -= 1
            at = 0.0
            if not waiting and not asked:
                break
    raise NoAnswer("; ".join(problems))


# ---------------------------------------------------------------- what NPCs remember
class Npc:
    def __init__(self, path):
        self.path = path  # None: made up by the game for a moment, forgotten when this stops
        self.lock = threading.Lock()  # one conversation at a time
        self.data = {"notes": "", "lines": []}
        if path and path.is_file():
            try:
                self.data.update(json.loads(path.read_text(encoding="utf-8")))
            except ValueError:
                path.replace(path.with_suffix(".broken"))
                log.error("%s can't be read, put aside", path.name)

    def save(self):
        if not self.path:
            return
        self.path.parent.mkdir(exist_ok=True)
        temporary = self.path.with_suffix(".tmp")
        temporary.write_text(json.dumps(self.data, ensure_ascii=False, indent=1), encoding="utf-8")
        temporary.replace(self.path)

    def condense(self, ais, name):
        """Old lines become notes, so an NPC still knows after months what someone told it."""
        with self.lock:
            if len(self.data["lines"]) < CONDENSE_AT:
                return
            old = self.data["lines"][:-KEEP]
            talk = "\n".join(f"[{line['when']}] {line['who']}: {line['text']}" for line in old)
            notes = self.data["notes"]
            prompt = (f"These are the notes of {name}, a person in Skyrim, about what others said and did.\n\nNotes so far:\n{notes or '(none)'}\n\nNew talk:\n{talk}\n\n"
                      "Write the new notes: at most 200 words, short plain lines. Always say which person told or did what. "
                      "Keep names, promises, secrets, feelings about each person and anything likely to matter later. Drop small talk. Only the notes.")
            try:
                text = "".join(answer(ais, [{"role": "user", "content": prompt}], 500, 20.0)).strip()
            except NoAnswer:
                return  # next time
            if text:
                self.data["notes"] = text[:3000]
                self.data["lines"] = self.data["lines"][-KEEP:]
                self.save()


class Npcs:
    def __init__(self):
        self.known, self.lock = {}, threading.Lock()

    def get(self, world, key):
        folder = Path(world)
        if not folder.is_absolute() or not folder.is_dir():
            raise ValueError("no such world")
        safe = re.sub(r"[^a-z0-9_-]", "_", key.lower())[:80]
        path = None if key.startswith("temp") else folder / "npcs" / f"{safe}.json"
        with self.lock:
            if (str(folder), safe) not in self.known:
                self.known[(str(folder), safe)] = Npc(path)
            return self.known[(str(folder), safe)]


# ---------------------------------------------------------------- talking
def time_of_day(hour):
    for until, name in ((5, "night"), (8, "early morning"), (12, "morning"), (14, "midday"), (18, "afternoon"), (22, "evening")):
        if hour < until:
            return name
    return "night"


def system_prompt(f, notes, others, will):
    hour, minute = int(f.get("hour", 12)), int(f.get("minute", 0))
    month = MONTHS[(int(f.get("month", 8)) - 1) % 12]
    parts = [
        f"You are {f['npc']}, a {f.get('sex', '')} {f.get('race', '')} living in Skyrim, in the year 4E 201. You are a real person with your own work, worries, moods and opinions, not an assistant. "
        "If you are someone known from Skyrim, be exactly that person: your job, family, friends, enemies and way of speaking. If not, be an ordinary person who fits your name and this place.",
        f"Now: {time_of_day(hour)}, {hour:02d}:{minute:02d} on {f.get('day', '?')} {month}. Place: {f.get('place') or 'somewhere in Skyrim'}." + (f" Nearby: {f['nearby']}." if f.get("nearby") else ""),
        f"{f['player']} ({f.get('player_sex', '')} {f.get('player_race', '')}) is talking to you." + (f" You have also talked with {', '.join(others)}. Never mix them up." if others else ""),
        f"What you remember from before:\n{notes}" if notes else "",
        will.prompt(),
        "You are in a fight right now." if f.get("combat") == "1" else "",
        "Answer the way a person talks: one to three short sentences, only the words you say out loud. No described gestures, no asterisks, no quotation marks, no name in front. "
        "You may be curt, joke, refuse, lie or change the subject if that fits you, and you may ask something back. Don't greet someone you're already talking to. "
        "You only know what a person like you would know in this world: nothing about games, computers or our world. Only claim to have done something if you did. "
        "In the talk below, each line from others starts with the time and who says it, and what someone does is between brackets.",
    ]
    return "\n\n".join(p for p in parts if p)


def clean(text, name):
    text = text.replace("\u2011", "-").replace("\u202f", " ")
    text = re.sub(r"\*[^*]*\*|\[[^\]]*\]|\([^)]*\)", " ", text).replace("*", "")
    text = re.sub(rf"^\s*(?:{re.escape(name)})\s*:\s*", "", text, flags=re.I)
    return re.sub(r"\s+", " ", text).strip().strip('"\u201c\u201d').strip()


def sentences(pieces):
    """Whole sentences, as soon as they're there."""
    rest = ""
    for piece in pieces:
        rest += piece
        while m := re.match(r"\s*(.{12,}?[.!?\u2026]+[\"\u201d*']*)\s+(?=\S)", rest, re.S):
            if rest[:m.end()].count("*") % 2:  # in the middle of *something it does*
                break
            yield m.group(1)
            rest = rest[m.end():]
    if rest.strip():
        yield rest


def readable(text, most=130):
    """A long sentence in pieces that fit on the screen, cut where someone would take a breath."""
    while len(text) > most:
        cut = max((m.end() for m in re.finditer(r"[,;:\u2014\u2013]\s", text[:most]) if m.end() > 40), default=0) or text.rfind(" ", 0, most) + 1 or most
        yield text[:cut].strip()
        text = text[cut:]
    if text.strip():
        yield text.strip()


def talk(npcs, ais, f, say):
    npc = npcs.get(f["world"], f["key"])
    name, player = f["npc"], f["player"]
    when = f"{f.get('day', '?')} {MONTHS[(int(f.get('month', 8)) - 1) % 12]}, {int(f.get('hour', 12)):02d}:{int(f.get('minute', 0)):02d}"
    with npc.lock:
        lines = npc.data["lines"]
        others = sorted({line["who"] for line in lines} - {name, player})
        will = Will(f, npc.data)
        heard = f["text"] if f.get("event") != "1" else f"({player} {f['text']})"
        messages = [{"role": "system", "content": system_prompt(f, npc.data["notes"], others, will)}]
        for line in lines + [{"who": player, "text": heard, "when": when}]:
            mine = line["who"] == name
            content = line["text"] if mine and will.is_child else f"{line.get('act') or 'NONE 0'}\n{line['text']}" if mine else f"[{line['when']}] {line['who']}: {line['text']}"
            if len(messages) > 1 and messages[-1]["role"] == ("assistant" if mine else "user"):
                messages[-1]["content"] += "\n" + content
            else:
                messages.append({"role": "assistant" if mine else "user", "content": content})
        said = []
        for line in will.errand.arrive():
            say(line)
        started = time.perf_counter()
        pieces = first_line(answer(ais, messages))
        act = next(pieces, "")
        action, happened = will.decide(act)
        log.info("%s to %s: %r, openness %d, now %d: %s", name, player, act, will.score, will.mood, action or "just talks")
        if action:
            say("!" + action)
        for line in will.more:
            say(line)
        for sentence in sentences(pieces):
            sentence = clean(sentence, name).lstrip("!~#")
            if sentence:
                if not said:
                    log.info("%s to %s: first sentence after %.1f s", name, player, time.perf_counter() - started)
                said.append(sentence)
                for piece in readable(sentence):
                    say(piece)
        if not said and not action:
            raise NoAnswer("nothing usable")
        lines += [{"who": player, "text": heard, "when": when}, {"who": name, "text": " ".join(said + [happened] if happened else said), "when": when, "act": act}]
        npc.save()
        long = len(lines) >= CONDENSE_AT
    if long:
        threading.Thread(target=npc.condense, args=(ais, name), daemon=True).start()


class Handler(BaseHTTPRequestHandler):
    npcs, ais, ears, mouth = Npcs(), [], None, None

    def log_message(self, *_):
        pass

    def reply(self, code, text=""):
        self.send_response(code)
        self.send_header("Content-Type", "text/plain; charset=utf-8")
        self.end_headers()
        self.wfile.write(text.encode())

    def do_GET(self):
        self.reply(200 if self.path == "/health" else 404, "ok\n")

    def do_POST(self):
        size = int(self.headers.get("Content-Length") or 0)
        # A web page open in a browser can post forms to this PC too, the server never sends an Origin
        path, _, query = self.path.partition("?")
        if path == "/hear" and self.ears and size <= 32000 * 25 and not self.headers.get("Origin"):
            try:
                names = urllib.parse.parse_qs(query).get("names", [""])[0]
                return self.reply(200, self.ears.hear(self.rfile.read(size), names))
            except NoAnswer as e:
                log.error("can't understand speech: %s", e)
                return self.reply(503, str(e))
        if path != "/talk" or size > 65536 or self.headers.get("Origin"):
            return self.reply(404)
        f = {k: v[0] for k, v in urllib.parse.parse_qs(self.rfile.read(size).decode("utf-8", "replace")).items()}
        started = False

        def say(sentence):
            nonlocal started
            voice = self.mouth.speak(sentence, f) if self.mouth and sentence[0] not in "!#" else ""
            if not started:
                started = True
                self.send_response(200)
                self.send_header("Content-Type", "text/plain; charset=utf-8")
                self.end_headers()
            if voice:  # first, so it's there when the words are
                self.wfile.write(f"~{voice}\n".encode())
            self.wfile.write((sentence + "\n").encode())
            self.wfile.flush()

        try:
            missing = [k for k in ("world", "key", "npc", "player", "text") if not f.get(k)]
            if missing:
                return self.reply(400, f"missing {missing}")
            if self.mouth:
                self.mouth.wake()
            talk(self.npcs, self.ais, f, say)
        except NoAnswer as e:
            log.error("no answer for %s: %s", f.get("npc"), e)
            if not started:
                self.reply(503, str(e))
        except ConnectionError:
            pass
        except Exception:
            log.exception("talk")
            if not started:
                self.reply(500)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--port", type=int, default=8350)
    p.add_argument("--llama", default=str(HERE / "llama" / "llama-server.exe"))
    p.add_argument("--model", default=str(HERE / "gemma.gguf"))
    p.add_argument("--llama-port", type=int, default=8351)
    p.add_argument("--whisper", default=str(HERE / "whisper" / "whisper-server.exe"))
    p.add_argument("--whisper-model", default=str(HERE / "ggml-small.en.bin"))
    p.add_argument("--whisper-port", type=int, default=8352)
    p.add_argument("--voice-python", default=str(HERE / "voice" / "venv" / "Scripts" / "python.exe"))
    p.add_argument("--voice-port", type=int, default=8353)
    p.add_argument("--only", choices=("player2", "backup"))
    a = p.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s", handlers=[logging.FileHandler(HERE / "npchelper.log", encoding="utf-8")])
    backup = Backup(a.llama, a.model, a.llama_port)
    Handler.ears = Ears(a.whisper, a.whisper_model, a.whisper_port)
    Handler.mouth = Mouth(a.voice_python, a.voice_port)
    Handler.ais = ([Player2()] if a.only != "backup" else []) + ([backup] if a.only != "player2" else [])
    server = ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    log.info("ready on port %d, %s", a.port, " then ".join(ai.name for ai in Handler.ais))
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        backup.stop()
        Handler.ears.stop()
        Handler.mouth.stop()


if __name__ == "__main__":
    main()
