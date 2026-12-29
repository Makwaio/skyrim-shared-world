"""The roads the two armies take to Whiterun (docs/CityBattles.md), written into encoding/Structs/BattleRoad.cpp.

    python roads.py <roads.pickle> <BattleRoad.cpp>

roads.pickle holds the walkways of Skyrim.esm: a list of nodes (x, y, z, kind: 0 open ground, 1 road, 2 water) and for each the
numbers of its neighbours. The way there is the cheapest one: roads count once, open ground three times, water eight times and
steep pieces more. Then straight pieces lose their middle nodes.
"""
import heapq
import math
import pickle
import re
import sys

GATE = (18313, -10665)  # Whiterun's stables
ARMIES = [  # list in BattleRoad.cpp, where they set out, whether that's on a road
    ('kFromSolitude', (-66500, 102500), True),
    ('kFromTheCoast', (29656, 108332), False),
]
FLAT, HIGH, MOST = 70., 30., 1300.  # how far a node may be off a straight piece, and the longest piece


def flat(a, b):
    return math.hypot(b[0] - a[0], b[1] - a[1])


class Map:
    def __init__(self, path):
        with open(path, 'rb') as file:
            self.nodes, self.links = pickle.load(file)

    def near(self, x, y, on_road):
        return min((math.hypot(n[0] - x, n[1] - y), i) for i, n in enumerate(self.nodes) if (n[3] == 1 or not on_road) and len(self.links[i]) > 1)[1]

    def cost(self, a, b):
        a, b = self.nodes[a], self.nodes[b]
        way, up, kinds = flat(a, b), abs(b[2] - a[2]), (a[3], b[3])
        return (way + up) * (1 if kinds == (1, 1) else 8 if 2 in kinds else 3) + (3 * up if up > way * .6 else 0)

    def way(self, start, end):
        best, before, queue = {start: 0}, {}, [(0, start)]
        while queue:
            cost, node = heapq.heappop(queue)
            if cost > best.get(node, 1e18):
                continue
            if node == end:
                break
            for other in self.links[node]:
                total = cost + self.cost(node, other)
                if total < best.get(other, 1e18):
                    best[other], before[other] = total, node
                    heapq.heappush(queue, (total, other))
        path = [end]
        while path[-1] != start:
            path.append(before[path[-1]])
        return [self.nodes[n] for n in reversed(path)]


def off(p, a, b):
    """1 is as far off the straight line from a to b as a node may be"""
    dx, dy = b[0] - a[0], b[1] - a[1]
    square = dx * dx + dy * dy
    k = max(0., min(1., ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / square)) if square else 0.
    return max(math.hypot(p[0] - a[0] - k * dx, p[1] - a[1] - k * dy) / FLAT, abs(p[2] - a[2] - k * (b[2] - a[2])) / HIGH)


def thin(p, i, j):
    """The nodes between i and j that have to stay"""
    if j - i < 2:
        return []
    worst, k = max((off(p[n], p[i], p[j]), n) for n in range(i + 1, j))
    if worst <= 1.:
        if flat(p[i], p[j]) <= MOST:
            return []
        k = min(range(i + 1, j), key=lambda n: abs(flat(p[i], p[n]) - flat(p[i], p[j]) / 2))
    return thin(p, i, k) + [k] + thin(p, k, j)


def rows(points):
    out, line = [], '   '
    for point in points:
        text = ' {%d, %d, %d},' % point
        if len(line) + len(text) > 170:
            out.append(line)
            line = '   '
        line += text
    return '\n'.join(out + [line])


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    world, target = Map(sys.argv[1]), sys.argv[2]
    with open(target, encoding='utf-8') as file:
        text = file.read()
    gate = world.near(*GATE, True)
    for name, start, on_road in ARMIES:
        path = world.way(world.near(*start, on_road), gate)
        path = [n for i, n in enumerate(path) if not i or flat(path[i - 1], n) > 1]
        points = [tuple(round(v) for v in path[k][:3]) for k in [0] + thin(path, 0, len(path) - 1) + [len(path) - 1]]
        text, found = re.subn(name + r'\[\] = \{\n.*?\};', lambda _: f'{name}[] = {{\n{rows(points)}\n}};', text, flags=re.S)
        assert found == 1, name
        print(name, len(path), 'nodes,', len(points), 'points, length', round(sum(flat(a, b) for a, b in zip(points, points[1:]))))
    with open(target, 'w', encoding='utf-8', newline='\n') as file:
        file.write(text)


main()
