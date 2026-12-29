"""The soldiers, the Jarl's words and the people's way to safety as a small plugin: TogetherBattles.esp (docs/CityBattles.md).
Everything that happens in a battle is decided by the server (Battle.cpp) and by BattleService in the game, there is no script.
py -3 plugin.py <folder>   writes the plugin, its .seq and a silent voice for every line that has none yet"""
import os, struct, sys, wave
OUT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'mod')
NAME, OWN = 'TogetherBattles.esp', 1 << 24  # Skyrim.esm is the only master
z = lambda s: s.encode('cp1252') + b'\0'
u = lambda *v: struct.pack('<%dI' % len(v), *v)
def rec(t, i, subs, flags=0):
    b = b''.join(a.encode() + struct.pack('<H', len(c)) + c for a, c in subs)
    return t.encode() + struct.pack('<IIIIHH', len(b), flags, i, 0, 44, 0) + b
def grp(label, kind, inside): return b'GRUP' + struct.pack('<I', 24 + len(inside)) + label + struct.pack('<iHHI', kind, 0, 0, 0) + inside
def when(function, a=0, value=1., op=0, either=False): return ('CTDA', struct.pack('<B3xfHHIIIIi', op | either, value, function, 0, a, 0, 0, 0, -1))
IN_FACTION, FACTION_RANK, GLOBAL = 71, 73, 74
ABOVE = 0x40

# Used by the server (BattleService.cpp there) and the game (BattleService.cpp here) by number
RAIDERS, DEFENDERS, GOALS, HOLDERS, SOLDIERS, GARRISON = (OWN | 0x800 + n for n in range(6))
IMPERIALS, ARGONIANS, STORMCLOAKS, GUARDS = OWN | 0x810, OWN | 0x818, OWN | 0x81C, OWN | 0x820
HOLDING_IMPERIALS, HOLDING_ARGONIANS, SONS_ALLIES, LEGION_ALLIES = OWN | 0x8B0, OWN | 0x8B4, OWN | 0x8B8, OWN | 0x8BA
FACES, SCALES, HIDES = OWN | 0x828, OWN | 0x830, OWN | 0x831
MARCH, FLEE, INTO_EXILE, ROOM, MARKS, SHELTER, REFUGE = OWN | 0x840, OWN | 0x850, OWN | 0x851, OWN | 0x860, OWN | 0x861, OWN | 0x869, OWN | 0x86A
QUEST, BRANCH, TOPICS, LINES, READY, HELD, ON_THE_ROAD, EXILE, BRANCH_BACK = OWN | 0x870, OWN | 0x871, OWN | 0x872, OWN | 0x880, OWN | 0x8A0, OWN | 0x8A1, OWN | 0x8A2, OWN | 0x8A8, OWN | 0x8A9
STOPS, WALK = OWN | 0x8C0, OWN | 0x8D0  # the army on its way to the city
N_GOALS, N_PEOPLE, N_STOPS = 8, 48, 16

# ---- Who is whose enemy ----
ENEMY, ALLY = 1, 2
PLAYERS = (0xDB1, 0x5A1A4, 0x5C84E, 0x84D1B, 0xA2C8D)        # the player, their allies, followers and housecarls
CITY = (0x86EEE, 0x267EA, 0x28172, 0x48362, 0x65794)         # guards, everybody under Whiterun's law, townspeople, Companions, Dragonsreach
def faction(i, name, relations): return rec('FACT', i, [('EDID', z(name)), *[('XNAM', struct.pack('<IiI', f, 0, how)) for f, how in relations], ('DATA', u(1)), ('CRVA', b'\1\1' + bytes(18)), ('VENV', bytes(12))])
factions = (faction(RAIDERS, 'TogBattleRaiders', [(RAIDERS, ALLY), (DEFENDERS, ENEMY), *[(f, ENEMY) for f in PLAYERS + CITY]])
            + faction(DEFENDERS, 'TogBattleDefenders', [(DEFENDERS, ALLY), (RAIDERS, ENEMY), *[(f, ALLY) for f in PLAYERS + CITY]])
            + faction(GOALS, 'TogBattleGoals', [])
            # In front of another city: whoever lives there and its own guards stay out of it
            + faction(HOLDERS, 'TogBattleHolders', [(HOLDERS, ALLY), (SOLDIERS, ENEMY), *[(f, ENEMY) for f in PLAYERS]])
            + faction(SOLDIERS, 'TogBattleSoldiers', [(SOLDIERS, ALLY), (HOLDERS, ENEMY), (GARRISON, ENEMY), *[(f, ALLY) for f in PLAYERS]])
            # They won and stand guard: nobody's enemy, until somebody comes to take the city back
            + faction(GARRISON, 'TogBattleGarrison', [(GARRISON, ALLY), (SOLDIERS, ENEMY)]))

# ---- Soldiers: the faces are the game's own, everything else is in here ----
FLAMES, FIREBOLT, FROSTBITE, ICE_SPIKE, LIGHTNING = 0x12FCD, 0x12FD0, 0x2B96B, 0x2B96C, 0x2DD29
MELEE, BETTER, BOWMAN, MAGE = OWN | 0x8E0, OWN | 0x8E1, 0x46B9D, 0x3BE1C
def style(i, name, attacks, defends, in_group, power):  # like the game's csHumanMeleeLvl2 and 3, but they don't wait for their turn: those have 0.5 in a group and circle at 0.73
    return rec('CSTY', i, [('EDID', z(name)), ('CSGD', struct.pack('<10f', attacks, defends, in_group, 1, 1, 1, 1, 1, 1, .2)), ('CSME', struct.pack('<8f', 1, power, 1.5, 1, 1, .6, .6, .1)),
        ('CSCR', struct.pack('<4f', .1, .1, .2, .2)), ('CSLR', struct.pack('<f', .2)), ('CSFL', struct.pack('<8f', .33, 1, .5, .5, .5, .5, .5, .75)), ('DATA', u(1))])
styles = style(MELEE, 'TogBattleMelee', .75, .2, 1, .7) + style(BETTER, 'TogBattleBetter', .8, .35, 1, 1)
SWORD, DAGGER, IMPERIAL_BOW, ARROWS = 0x135B8, 0x13986, 0x13841, 0x1397F
STANDS_GUARD, AROUND_HERE = 20, 0xBFB6B  # no goal has that number, so they stay around the place they were put at
def soldier(i, name, full, side, race, faces, outfit, level, health, skill, has, spells=(), style=MELEE, magicka=50, speed=100):
    skills = bytes([skill] * 18) + bytes(18) + struct.pack('<HHHHfB3x', health, magicka, 150, 0, 0., 1)
    # looks and voice, model, attacks and keywords come from the faces
    acbs = struct.pack('<IhhHHHHHHhH', 0, magicka - 50, 100, level, 0, 0, speed, 35, 0x1841, health - 50, 0)
    brave = struct.pack('<BBBBBBBBIII', 1, 4, 50, 3, 0, 1, 0, 0, 0, 0, 0)  # attacks enemies on sight, never runs, helps allies
    return rec('NPC_', i, [('EDID', z(name)), ('OBND', bytes(12)), ('ACBS', acbs), ('SNAM', struct.pack('<Ib3x', side, 0)), ('SNAM', struct.pack('<Ib3x', GOALS, STANDS_GUARD if side == GARRISON else 0)), ('TPLT', u(faces)), ('RNAM', u(race)),
        *([('SPCT', u(len(spells))), *[('SPLO', u(s)) for s in spells]] if spells else []), *([('COCT', u(len(has))), *[('CNTO', struct.pack('<Ii', a, n)) for a, n in has]] if has else []), ('AIDT', brave),
        *([('PKID', u(WALK + n)) for n in range(N_STOPS)] if side == RAIDERS else []), *[('PKID', u(MARCH + n)) for n in range(N_GOALS)], *([('PKID', u(AROUND_HERE))] if side == GARRISON else []), ('CNAM', u(0x13176)), ('FULL', z(full)), ('DATA', b''), ('DNAM', skills), ('ZNAM', u(style)), ('NAM5', b'\xff\0'), ('NAM6', struct.pack('<f', 1)), ('NAM7', struct.pack('<f', 50)), ('NAM8', u(1)), ('DOFT', u(outfit)), ('QNAM', bytes(12))])
IMPERIAL, ARGONIAN, LEGION, LEGION_ARMOR, WATCH, WATCH_ARMOR = 0x13744, 0x13740, 0x1FC5B, 0xAD23E, 0x1FC62, 0xD33C6
NORD, SONS, SONS_ARMOR, SONS_LEADER = 0x13746, 0x1FC5C, 0xAD244, 0xABF57
people = b''.join((
    soldier(IMPERIALS + 0, 'TogBattleImperialSword', 'Imperial Raider', RAIDERS, IMPERIAL, LEGION, LEGION_ARMOR, 10, 90, 25, [(SWORD, 1)]),
    soldier(IMPERIALS + 1, 'TogBattleImperialArcher', 'Imperial Archer', RAIDERS, IMPERIAL, LEGION, LEGION_ARMOR, 10, 70, 25, [(IMPERIAL_BOW, 1), (ARROWS, 40), (DAGGER, 1)], style=BOWMAN),
    soldier(IMPERIALS + 2, 'TogBattleImperialMage', 'Imperial Battlemage', RAIDERS, IMPERIAL, LEGION, LEGION_ARMOR, 12, 70, 25, [(DAGGER, 1)], (FIREBOLT, LIGHTNING), MAGE, 200),
    soldier(IMPERIALS + 3, 'TogBattleImperialCaptain', 'Imperial Captain', RAIDERS, IMPERIAL, LEGION, LEGION_ARMOR, 22, 260, 45, [(SWORD, 1), (0x135BA, 1)], style=BETTER),
    soldier(ARGONIANS + 0, 'TogBattleArgonianSword', 'Argonian Raider', RAIDERS, ARGONIAN, FACES, SCALES, 10, 90, 25, [(0x13989, 1)]),
    soldier(ARGONIANS + 1, 'TogBattleArgonianArcher', 'Argonian Archer', RAIDERS, ARGONIAN, FACES, HIDES, 10, 70, 25, [(0x3B562, 1), (ARROWS, 40), (DAGGER, 1)], style=BOWMAN),
    soldier(ARGONIANS + 2, 'TogBattleArgonianMage', 'Argonian Shaman', RAIDERS, ARGONIAN, FACES, HIDES, 12, 70, 25, [(DAGGER, 1)], (ICE_SPIKE, FROSTBITE), MAGE, 200),
    soldier(ARGONIANS + 3, 'TogBattleArgonianCaptain', 'Argonian Warlord', RAIDERS, ARGONIAN, FACES, SCALES, 22, 260, 45, [(0x13991, 1), (0x13914, 1)], style=BETTER),
    soldier(STORMCLOAKS + 0, 'TogBattleStormcloakSword', 'Stormcloak Defender', HOLDERS, NORD, SONS, SONS_ARMOR, 10, 90, 25, [(0x13983, 1)]),
    soldier(STORMCLOAKS + 1, 'TogBattleStormcloakArcher', 'Stormcloak Archer', HOLDERS, NORD, SONS, SONS_ARMOR, 10, 70, 25, [(0x13985, 1), (ARROWS, 40), (DAGGER, 1)], style=BOWMAN),
    soldier(STORMCLOAKS + 2, 'TogBattleStormcloakMage', 'Stormcloak Frost Mage', HOLDERS, NORD, SONS, SONS_ARMOR, 12, 70, 25, [(DAGGER, 1)], (ICE_SPIKE, FROSTBITE), MAGE, 200),
    soldier(STORMCLOAKS + 3, 'TogBattleStormcloakCaptain', 'Stormcloak Commander', HOLDERS, NORD, SONS, SONS_LEADER, 22, 260, 45, [(0x13984, 1)], style=BETTER),
    soldier(GUARDS + 2, 'TogBattleSoldierSword', 'Whiterun Soldier', SOLDIERS, NORD, WATCH, WATCH_ARMOR, 14, 170, 35, [(0x13989, 1)], style=BETTER),
    soldier(GUARDS + 3, 'TogBattleSoldierArcher', 'Whiterun Bowman', SOLDIERS, NORD, WATCH, WATCH_ARMOR, 14, 130, 35, [(0x13985, 1), (ARROWS, 60), (0x13989, 1)], style=BOWMAN),
    soldier(GUARDS + 0, 'TogBattleGuardSword', 'Whiterun Defender', DEFENDERS, NORD, WATCH, WATCH_ARMOR, 25, 320, 50, [(0x13989, 1)], style=BETTER),
    soldier(GUARDS + 1, 'TogBattleGuardArcher', 'Whiterun Archer', DEFENDERS, NORD, WATCH, WATCH_ARMOR, 25, 260, 50, [(0x13985, 1), (ARROWS, 60), (0x13989, 1)], style=BOWMAN),
    soldier(HOLDING_IMPERIALS + 0, 'TogBattleHoldImperialSword', 'Legion Guard', GARRISON, IMPERIAL, LEGION, LEGION_ARMOR, 10, 90, 25, [(SWORD, 1)]),
    soldier(HOLDING_IMPERIALS + 1, 'TogBattleHoldImperialArcher', 'Legion Archer', GARRISON, IMPERIAL, LEGION, LEGION_ARMOR, 10, 70, 25, [(IMPERIAL_BOW, 1), (ARROWS, 40), (DAGGER, 1)], style=BOWMAN),
    soldier(HOLDING_IMPERIALS + 2, 'TogBattleHoldImperialMage', 'Legion Battlemage', GARRISON, IMPERIAL, LEGION, LEGION_ARMOR, 12, 70, 25, [(DAGGER, 1)], (FIREBOLT, LIGHTNING), MAGE, 200),
    soldier(HOLDING_IMPERIALS + 3, 'TogBattleHoldImperialCaptain', 'Legion Captain', GARRISON, IMPERIAL, LEGION, LEGION_ARMOR, 22, 260, 45, [(SWORD, 1), (0x135BA, 1)], style=BETTER),
    soldier(HOLDING_ARGONIANS + 0, 'TogBattleHoldArgonianSword', 'Argonian Guard', GARRISON, ARGONIAN, FACES, SCALES, 10, 90, 25, [(0x13989, 1)]),
    soldier(HOLDING_ARGONIANS + 1, 'TogBattleHoldArgonianArcher', 'Argonian Archer', GARRISON, ARGONIAN, FACES, HIDES, 10, 70, 25, [(0x3B562, 1), (ARROWS, 40), (DAGGER, 1)], style=BOWMAN),
    soldier(HOLDING_ARGONIANS + 2, 'TogBattleHoldArgonianMage', 'Argonian Shaman', GARRISON, ARGONIAN, FACES, HIDES, 12, 70, 25, [(DAGGER, 1)], (ICE_SPIKE, FROSTBITE), MAGE, 200),
    soldier(HOLDING_ARGONIANS + 3, 'TogBattleHoldArgonianCaptain', 'Argonian Warlord', GARRISON, ARGONIAN, FACES, SCALES, 22, 260, 45, [(0x13991, 1), (0x13914, 1)], style=BETTER),
    soldier(SONS_ALLIES + 0, 'TogBattleAllySonsSword', 'Stormcloak Soldier', SOLDIERS, NORD, SONS, SONS_ARMOR, 14, 170, 35, [(0x13983, 1)], style=BETTER),
    soldier(SONS_ALLIES + 1, 'TogBattleAllySonsArcher', 'Stormcloak Bowman', SOLDIERS, NORD, SONS, SONS_ARMOR, 14, 130, 35, [(0x13985, 1), (ARROWS, 60), (DAGGER, 1)], style=BOWMAN),
    soldier(LEGION_ALLIES + 0, 'TogBattleAllyLegionSword', 'Legionary', SOLDIERS, IMPERIAL, LEGION, LEGION_ARMOR, 14, 170, 35, [(SWORD, 1)], style=BETTER),
    soldier(LEGION_ALLIES + 1, 'TogBattleAllyLegionArcher', 'Legion Bowman', SOLDIERS, IMPERIAL, LEGION, LEGION_ARMOR, 14, 130, 35, [(IMPERIAL_BOW, 1), (ARROWS, 60), (DAGGER, 1)], style=BOWMAN)))
LIZARDS = (0x106118, 0x105561, 0x105554, 0x105552, 0xC3C9F, 0xC3CA1, 0xC3CA3, 0xC3CA5, 0xC3CA7, 0xC3CA9)
faces = rec('LVLN', FACES, [('EDID', z('TogBattleArgonianFaces')), ('OBND', bytes(12)), ('LVLD', b'\0'), ('LVLF', b'\3'), ('LLCT', bytes([len(LIZARDS)])), *[('LVLO', struct.pack('<IIHH', 1, n, 1, 0)) for n in LIZARDS]])
outfits = rec('OTFT', SCALES, [('EDID', z('TogBattleScales')), ('INAM', u(0x1B3A3, 0x1B39F, 0x1B3A0, 0x1B3A1))]) + rec('OTFT', HIDES, [('EDID', z('TogBattleHides')), ('INAM', u(0x13911, 0x13910, 0x13912))])

# ---- Where they go: every goal is a marker that the game puts where the server's ground says ----
PREFERS_SPEED, IGNORES_COMBAT, WEAPON_DRAWN, NO_ALARM = 0x2000, 0x100000, 0x800000, 0x8000000
WALKS, RUNS, WALKS_FAST = 0, 2, 3
def travel(i, name, flags, marker, radius, conditions=(), speed=RUNS):
    b = [x for _ in range(2) for x in (('ANAM', z('Bool')), ('CNAM', b'\0'))]
    end = [x for t in ('POBA', 'POEA', 'POCA') for x in ((t, b''), ('INAM', u(0)), ('PDTO', bytes(8)))]
    return rec('PACK', i, [('EDID', z(name)), ('PKDT', struct.pack('<IBBBBHH', flags, 0x12, 0, speed, 0, 0, 0)), ('PSDT', bytes.fromhex('ffff00ffff00000000000000')), *conditions, ('PKCU', u(3, 0x16FAA, 3)),
        ('ANAM', z('Location')), ('PLDT', u(0, marker, radius)), *b, *[('UNAM', bytes([v])) for v in (0, 2, 4)], ('XNAM', b'\5'), *end])
packages = b''.join(travel(MARCH + n, f'TogBattleMarch{n}', PREFERS_SPEED | WEAPON_DRAWN, MARKS + n, 350, [when(FACTION_RANK, GOALS, n)]) for n in range(N_GOALS))
# From their own home to the city on foot, from one stop of the road to the next. The game moves the markers along (BattleService::WalkRoad)
packages += b''.join(travel(WALK + n, f'TogBattleWalk{n:02d}', PREFERS_SPEED, STOPS + n, 200, [when(GLOBAL, ON_THE_ROAD, 1.), when(FACTION_RANK, GOALS, n)], WALKS_FAST) for n in range(N_STOPS))
packages += travel(FLEE, 'TogBattleFlee', PREFERS_SPEED | IGNORES_COMBAT | NO_ALARM, SHELTER, 200)
packages += travel(INTO_EXILE, 'TogBattleIntoExile', 0, REFUGE, 150)
place = lambda n: struct.pack('<6f', 0, 64 * n, 0, 0, 0, 0)
marks = b''.join(rec('REFR', MARKS + n, [('EDID', z(f'TogBattleMark{n}')), ('NAME', u(0x3B)), ('DATA', place(n))], 0x400) for n in range(N_GOALS + 2))
marks += b''.join(rec('REFR', STOPS + n, [('EDID', z(f'TogBattleStop{n:02d}')), ('NAME', u(0x3B)), ('DATA', place(n + 12))], 0x400) for n in range(N_STOPS))
light = struct.pack('<IIIffiiff', 0x404040, 0x303030, 0, 0., 0., 0, 0, 1., 0.); light += bytes(92 - len(light))
room = rec('CELL', ROOM, [('EDID', z('TogBattleRoom')), ('DATA', struct.pack('<H', 1)), ('XCLL', light), ('LTMP', u(0)), ('XCLW', struct.pack('<f', -2147483648.))]) + grp(u(ROOM), 6, grp(u(ROOM), 8, marks))
i = ROOM & 0xFFFFFF; cells = grp(u(i % 10), 2, grp(u(i // 10 % 10), 3, room))

# ---- The quest: it always runs and has no stages. The game puts whoever is fleeing into its roles, those have the way to safety ----
OPTIONAL, REUSED, DEAD_TOO, DISABLED_TOO, RESERVED_TOO = 2, 8, 0x10, 0x80, 0x200
roles = [x for n in range(N_PEOPLE) for x in (('ALST', u(n)), ('ALID', z(f'Fleeing{n:02d}')), ('FNAM', u(OPTIONAL | REUSED | DEAD_TOO | DISABLED_TOO | RESERVED_TOO)), ('ALPC', u(FLEE)), ('VTCK', u(0)), ('ALED', b''))]
quest = rec('QUST', QUEST, [('EDID', z('TogBattles')), ('FULL', z('Battles')), ('DNAM', struct.pack('<HBBII', 0x11, 90, 0, 0, 0)), ('NEXT', b''), ('ANAM', u(N_PEOPLE)), *roles])
# The Jarl without a city. Less important than any story he has a part in (60 and up), more than his days at court (30)
exile = [('ALST', u(0)), ('ALID', z('Exile')), ('FNAM', u(OPTIONAL | REUSED | DEAD_TOO | DISABLED_TOO | RESERVED_TOO)), ('ALPC', u(INTO_EXILE)), ('VTCK', u(0)), ('ALED', b'')]
quest += rec('QUST', EXILE, [('EDID', z('TogBattleExile')), ('FULL', z('Exile')), ('DNAM', struct.pack('<HBBII', 0x11, 55, 0, 0, 0)), ('NEXT', b''), ('ANAM', u(1)), *exile])
ready = rec('GLOB', READY, [('EDID', z('TogBattleReady')), ('FNAM', b's'), ('FLTV', struct.pack('<f', 0))])  # 1 while the server would let one begin
ready += rec('GLOB', HELD, [('EDID', z('TogBattleHeld')), ('FNAM', b's'), ('FLTV', struct.pack('<f', 0))])  # 0 while Whiterun is its own, 1 the Legion has it, 2 the Argonians
ready += rec('GLOB', ON_THE_ROAD, [('EDID', z('TogBattleOnTheRoad')), ('FNAM', b's'), ('FLTV', struct.pack('<f', 0))])  # 1 while an army walks to the city around here

# ---- The Jarl. The game tells the server which line was said (BattleService::OnLine) ----
JARL = [when(IN_FACTION, 0x50920), when(IN_FACTION, 0x3662A), when(IN_FACTION, 0x28172)]
ASK, IMPERIAL_RAID, ARGONIAN_RAID, MARCH_OUT, NOT_NOW, WINDHELM, BACK, WITH_SONS, WITH_OWN, WITH_LEGION, LATER = range(11)
GONE = (IMPERIAL_RAID, ARGONIAN_RAID)  # the Jarl once called for a raid. They come by themselves now, the numbers stay free
TALK = [  # name, what the player says, what the Jarl says, whether that's the end of it
    ('TogBattleAsk', 'Is anyone threatening Whiterun?', ['Every day. The Legion eyes our gates, and there are Argonian raiders gathering on the plains.', 'Nobody will tell us the day. When they come, they come on foot: the Legion on the road from Solitude, the Argonians from the northern coast. If you are here then, get my people up to Dragonsreach.'], False),
    ('TogBattleImperi', 'Let the Imperials come. We will hold the city. (Battle)', ['Then sound the horns! Get everyone up to Dragonsreach!'], True),
    ('TogBattleArgoni', 'Let the Argonians come. We will hold the city. (Battle)', ['Then sound the horns! Get everyone up to Dragonsreach!'], True),
    ('TogBattleMarch', 'I would rather march on another city.', ['Windhelm, then. One long bridge, one gate, and behind it every sword the Stormcloaks have left.', 'Two hundred of my men would follow you there. Say the word.'], False),
    ('TogBattleNotNow', 'Not today.', ['Come back when you are ready. They will still be out there.'], True),
    ('TogBattleWindhe', 'We march on Windhelm. (Battle)', ['So be it. My men will wait for you in front of the bridge. Bring home as many as you can.'], True),
    # In his refuge
    ('TogBattleBack', 'Whiterun has fallen. What now?', ['They came over the walls and we could not hold them. My people live under their boots now, and I sit in an inn.', 'I will not leave it at that. Two hundred men can be ready outside the city. Tell me whose.'], False),
    ('TogBattleSons', 'Send word to the Stormcloaks. We take it back. (Battle)', ['Stormcloaks, for my own gate. So be it. They will wait for you outside the city.'], True),
    ('TogBattleOwnMen', 'Your own men will do. We take it back. (Battle)', ['They know every stone of it. Go, they will wait for you outside the city.'], True),
    ('TogBattleLegion', 'Send for the Legion. We take it back. (Battle)', ['The Legion owes me that much. They will wait for you outside the city.'], True),
    ('TogBattleLater', 'Not today.', ['Do not wait too long. They dig in deeper every day.'], True)]
topic_id = lambda n: TOPICS + n if n < BACK else (OWN | 0x890) + n
def topic(n, name, says, answers, ends):
    starts, afterwards = n in (ASK, WINDHELM, BACK, WITH_SONS, WITH_OWN, WITH_LEGION), n >= BACK
    conditions = JARL + ([when(GLOBAL, READY)] if starts else []) + [when(GLOBAL, HELD, 2.) if n == WITH_LEGION else when(GLOBAL, HELD, 0., ABOVE) if afterwards else when(GLOBAL, HELD, 0.)]
    choices = [MARCH_OUT, NOT_NOW] if n == ASK else [WITH_SONS, WITH_OWN, WITH_LEGION, LATER] if n == BACK else [] if ends else [WINDHELM, NOT_NOW]
    said = [x for r, text in enumerate(answers) for x in (('TRDT', struct.pack('<IIIB3xIB3x', 0, 50, 0, r + 1, 0, 1)), ('NAM1', z(text)), ('NAM2', b'\0'), ('NAM3', b'\0'))]
    info = rec('INFO', LINES + n, [('ENAM', struct.pack('<HH', 1 if ends else 0, 0)), ('CNAM', b'\0'), *[('TCLT', u(topic_id(c))) for c in choices], *said, *conditions])
    return rec('DIAL', topic_id(n), [('EDID', z(name)), ('FULL', z(says)), ('PNAM', struct.pack('<f', 60)), ('BNAM', u(BRANCH_BACK if afterwards else BRANCH)), ('QNAM', u(QUEST)), ('DATA', bytes(4)), ('SNAM', b'CUST'), ('TIFC', u(1))]) + grp(u(topic_id(n)), 7, info)
topics = b''.join(topic(n, *t) for n, t in enumerate(TALK) if n not in GONE)
branch = rec('DLBR', BRANCH, [('EDID', z('TogBattleBranch')), ('QNAM', u(QUEST)), ('TNAM', u(0)), ('DNAM', u(1)), ('SNAM', u(TOPICS + ASK))]) + rec('DLBR', BRANCH_BACK, [('EDID', z('TogBattleBranchBack')), ('QNAM', u(QUEST)), ('TNAM', u(0)), ('DNAM', u(1)), ('SNAM', u(topic_id(BACK)))])

groups = [(b'GLOB', ready), (b'FACT', factions), (b'NPC_', people), (b'LVLN', faces), (b'CELL', cells), (b'DIAL', topics), (b'QUST', quest), (b'PACK', packages), (b'DLBR', branch), (b'CSTY', styles), (b'OTFT', outfits)]
body = b''.join(grp(t, 0, b) for t, b in groups)

def walk(raw, i, end, seen, deep=0):  # the way the game reads it
    while i < end:
        n, = struct.unpack_from('<I', raw, i + 4)
        if raw[i:i + 4] == b'GRUP': seen.append(('GRUP', 0, deep, [])); walk(raw, i + 24, i + n, seen, deep + 1); i += n
        else:
            j, e, subs = i + 24, i + 24 + n, []
            while j < e: l, = struct.unpack_from('<H', raw, j + 4); subs.append((raw[j:j + 4].decode(), raw[j + 6:j + 6 + l])); j += 6 + l
            assert j == e; seen.append((raw[i:i + 4].decode(), struct.unpack_from('<I', raw, i + 12)[0], deep, subs)); i = e
    assert i == end
    return seen
seen = walk(body, 0, len(body), [])
ids = [k for t, k, _, _ in seen if t != 'GRUP']; assert len(ids) == len(set(ids)) and all(k >> 24 == 1 and 0x800 <= k & 0xFFFFFF < 0xFFF for k in ids)
head = rec('TES4', 0, [('HEDR', struct.pack('<fII', 1.7, len(seen), 0x900)), ('CNAM', z('Skyrim Together')), ('SNAM', z('Battles for Whiterun. The server decides what happens.')), ('MAST', z('Skyrim.esm')), ('DATA', bytes(8))])
os.makedirs(os.path.join(OUT, 'Seq'), exist_ok=True)
open(os.path.join(OUT, NAME), 'wb').write(head + body)
open(os.path.join(OUT, 'Seq', NAME[:-4] + '.seq'), 'wb').write(u(QUEST, EXILE))

# Without a voice the game skips a line at once: a silent one keeps it on the screen as long as it takes to read
silent = 0
VOICES = ('MaleNord', 'MaleOldGrumpy')  # of Balgruuf and Vignar
for n, (name, _, answers, _) in enumerate(TALK):
    if n in GONE: continue
    for r, text in enumerate(answers):
        for voice in VOICES:
            path = os.path.join(OUT, 'Sound', 'Voice', NAME, voice, f'TogBattles_{name}_{LINES + n & 0xFFFFFF:08X}_{r + 1}.wav')
            if os.path.exists(path) or os.path.exists(path[:-3] + 'fuz'): continue
            os.makedirs(os.path.dirname(path), exist_ok=True); silent += 1
            with wave.open(path, 'wb') as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(22050); w.writeframes(bytes(2 * int(22050 * (1.2 + len(text) / 16))))
print(NAME, len(head + body), 'bytes,', len(ids), 'records,', silent, 'silent lines')
