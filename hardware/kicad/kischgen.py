"""
Minimal KiCad (8/9) schematic writer used by gen_sch.py.

Style: every connected pin gets a short wire stub ending in a net label (or a
power symbol for power nets). Unconnected pins get a no-connect flag. Symbols
are copied from the installed KiCad libraries (and the project library) into
the schematic's lib_symbols section, with derived ("extends") symbols
flattened, exactly as eeschema stores them.
"""
import os
import re
import uuid

GRID = 1.27
KICAD_SYMBOLS = "/usr/share/kicad/symbols"


# ---------------------------------------------------------------------------
# S-expressions
# ---------------------------------------------------------------------------

# references fitted with a footprint but no part ("do not populate"); set by gen_sch.py
DNP = set()

class Sym(str):
    """An unquoted atom."""


_tok = re.compile(r'\s*(?:(\()|(\))|"((?:[^"\\]|\\.)*)"|([^\s()"]+))')


def parse(text):
    stack = [[]]
    pos = 0
    while True:
        m = _tok.match(text, pos)
        if not m or m.end() == pos:
            break
        pos = m.end()
        if m.group(1):
            stack.append([])
        elif m.group(2):
            item = stack.pop()
            stack[-1].append(item)
        elif m.group(3) is not None:
            stack[-1].append(re.sub(r'\\(.)', lambda e: "\n" if e.group(1) == "n" else e.group(1), m.group(3)))
        else:
            stack[-1].append(Sym(m.group(4)))
    return stack[0][0]


def dump(x, indent=0):
    if isinstance(x, list):
        if not x:
            return "()"
        simple = all(not isinstance(e, list) for e in x)
        if simple or len(x) <= 2 and not any(isinstance(e, list) and any(isinstance(g, list) for g in e) for e in x):
            return "(" + " ".join(dump(e) for e in x) + ")"
        out = "(" + dump(x[0])
        for e in x[1:]:
            out += "\n" + "\t" * (indent + 1) + dump(e, indent + 1)
        return out + "\n" + "\t" * indent + ")"
    if isinstance(x, Sym):
        return str(x)
    if isinstance(x, bool):
        return "yes" if x else "no"
    if isinstance(x, (int, float)):
        return fmt(x)
    return '"' + str(x).replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'


def fmt(v):
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def find(node, key):
    return [e for e in node if isinstance(e, list) and e and e[0] == key]


def first(node, key):
    r = find(node, key)
    return r[0] if r else None


# ---------------------------------------------------------------------------
# symbol libraries
# ---------------------------------------------------------------------------
class Library:
    def __init__(self, extra=None):
        self.paths = {}  # nickname -> file
        for fn in os.listdir(KICAD_SYMBOLS):
            if fn.endswith(".kicad_sym"):
                self.paths[fn[:-10]] = os.path.join(KICAD_SYMBOLS, fn)
        for nick, path in (extra or {}).items():
            self.paths[nick] = path
        self._cache = {}

    def _lib(self, nick):
        if nick not in self._cache:
            with open(self.paths[nick], encoding="utf-8") as fh:
                tree = parse(fh.read())
            self._cache[nick] = {s[1]: s for s in find(tree, "symbol")}
        return self._cache[nick]

    def get(self, lib_id):
        """Flattened symbol, renamed to lib_id, as stored in a schematic."""
        nick, name = lib_id.split(":", 1)
        lib = self._lib(nick)
        sym = lib[name]
        ext = first(sym, "extends")
        if ext:
            parent = self.get(nick + ":" + ext[1])
            pname = ext[1]
            body = [e for e in parent[2:] if not (isinstance(e, list) and e[0] in ("property",))]
            body = [_rename_units(e, pname, name) for e in body]
            props = find(sym, "property")
            others = [e for e in sym[2:] if isinstance(e, list) and e[0] not in ("property", "extends", "symbol")]
            flat = [Sym("symbol"), lib_id] + [e for e in body if isinstance(e, list) and e[0] != "symbol"
                                              and e[0] not in [o[0] for o in others]] + others + props + \
                   [e for e in body if isinstance(e, list) and e[0] == "symbol"]
            return flat
        out = [Sym("symbol"), lib_id] + [e for e in sym[2:]]
        return out


def _rename_units(e, old, new):
    if isinstance(e, list) and e and e[0] == "symbol" and isinstance(e[1], str) and e[1].startswith(old + "_"):
        return [e[0], new + e[1][len(old):]] + e[2:]
    return e


def pins_of(symdef, unit=1, body=1):
    """{number: (x, y, angle, length, name, type)} in library coordinates."""
    pins = {}
    name = symdef[1].split(":", 1)[1]
    for sub in find(symdef, "symbol"):
        m = re.match(re.escape(name) + r"_(\d+)_(\d+)$", sub[1])
        if not m:
            continue
        u, b = int(m.group(1)), int(m.group(2))
        if u not in (0, unit) or b not in (0, body):
            continue
        for p in find(sub, "pin"):
            at = first(p, "at")
            ln = first(p, "length")
            nm = first(p, "name")[1]
            num = first(p, "number")[1]
            pins[num] = (float(at[1]), float(at[2]), int(float(at[3]) if len(at) > 3 else 0),
                         float(ln[1]), nm, str(p[1]))
    return pins


# ---------------------------------------------------------------------------
# geometry
# ---------------------------------------------------------------------------
def snap(v):
    return round(round(v / GRID) * GRID, 4)


def xform(px, py, rot):
    """Library point -> schematic offset for a symbol placed with rotation
    `rot` (degrees, as written in the file). Library y points up, schematic
    y points down. Verified against kicad-cli netlists (see selftest)."""
    x, y = px, -py
    r = rot % 360
    if r == 0:
        return x, y
    if r == 90:
        return y, -x
    if r == 180:
        return -x, -y
    if r == 270:
        return -y, x
    raise ValueError(rot)


_DIR = {0: (-1, 0), 90: (0, 1), 180: (1, 0), 270: (0, -1)}  # outward, schematic, unrotated


def outward(pin_angle, rot):
    """Unit vector pointing away from the symbol body at a pin."""
    dx, dy = _DIR[pin_angle % 360]
    # rotate the schematic vector like xform does for points
    r = rot % 360
    for _ in range(r // 90):
        dx, dy = dy, -dx
    return dx, dy


# ---------------------------------------------------------------------------
# schematic
# ---------------------------------------------------------------------------
def uid(*parts):
    return str(uuid.uuid5(uuid.NAMESPACE_URL, "nuts-sch/" + "/".join(str(p) for p in parts)))


POWER_NETS = {"GND": "power:GND", "+3V3": "power:+3V3", "+5V": "power:+5V"}


class Sheet:
    def __init__(self, project, name, filename, paper="A3", title="", page=1):
        self.project = project
        self.name = name
        self.filename = filename
        self.paper = paper
        self.title = title
        self.page = page
        self.uuid = uid(filename)
        self.items = []
        self.lib_ids = set()
        self.parts = []  # (ref, lib_id, x, y, rot, nets{pin:net}, fields)
        self.notes = []
        self.extra = []  # free items (pwr flags...)

    # parts ----------------------------------------------------------------
    def add(self, ref, lib_id, x, y, nets, value=None, footprint=None, rot=0, fields=None, stub=2.54, bus=False):
        """bus: on left/right sides, gather a power net whose pins sit between
        signal labels onto one vertical bar beyond the labels, with one symbol."""
        self.parts.append(dict(ref=ref, lib_id=lib_id, x=snap(x), y=snap(y), rot=rot, nets=dict(nets),
                               value=value, footprint=footprint, fields=fields or {}, stub=stub, bus=bus))

    def flag(self, net, x, y, rot=0):
        """PWR_FLAG on a net, drawn at (x, y) with a label/power symbol."""
        self.extra.append(("flag", net, snap(x), snap(y), rot))

    def text(self, s, x, y, size=1.27):
        self.notes.append((s, snap(x), snap(y), size))


class Project:
    def __init__(self, name, libs):
        self.name = name
        self.lib = Library(libs)
        self.sheets = []
        self.root_uuid = uid("root", name)
        self.pwr_n = 0
        self.flg_n = 0

    def sheet(self, *a, **k):
        s = Sheet(self, *a, **k)
        self.sheets.append(s)
        return s

    # nets used on more than one sheet become global labels
    def _global_nets(self):
        where = {}
        for s in self.sheets:
            for p in s.parts:
                for n in p["nets"].values():
                    if n:
                        where.setdefault(n, set()).add(s.filename)
            for e in s.extra:
                where.setdefault(e[1], set()).add(s.filename)
        return {n for n, ss in where.items() if len(ss) > 1}

    def _instances(self, sheet, ref):
        path = "/" + self.root_uuid + "/" + sheet.uuid
        return [Sym("instances"), [Sym("project"), self.name, [Sym("path"), path, [Sym("reference"), ref], [Sym("unit"), 1]]]]

    def _symbol_inst(self, sheet, lib_id, ref, x, y, rot, value, footprint, fields, symdef, key, hide_ref=False):
        props = {pr[1]: pr for pr in find(symdef, "property")}
        dflt = lambda k: props[k][2] if k in props else ""
        out = [Sym("symbol"), [Sym("lib_id"), lib_id], [Sym("at"), x, y, rot], [Sym("unit"), 1],
               [Sym("exclude_from_sim"), Sym("no")],
               # bare test pads are not parts: out of the BOM, like their footprint
               [Sym("in_bom"), Sym("no") if ref.startswith("TP") or ref in DNP else Sym("yes")],
               [Sym("on_board"), Sym("yes")],
               [Sym("dnp"), Sym("yes") if ref in DNP else Sym("no")], [Sym("uuid"), uid(sheet.filename, key)]]
        vals = {"Reference": ref, "Value": value if value is not None else dflt("Value"),
                "Footprint": footprint if footprint is not None else dflt("Footprint"),
                "Datasheet": dflt("Datasheet"),
                "Description": dflt("Description")}
        vals.update(fields)
        pins = pins_of(symdef)
        two_pin_rotated = len(pins) == 2 and rot % 180 == 90 and not ref.startswith("#")
        small_vertical = lib_id.split(":")[-1] in ("R_Small", "C_Small", "L_Small", "FerriteBead_Small") \
            and rot % 180 == 0
        for i, (k, v) in enumerate(vals.items()):
            base = props.get(k)
            just = None
            fang = 0
            if base is not None and first(base, "at"):
                bx, by = float(first(base, "at")[1]), float(first(base, "at")[2])
                at0 = first(base, "at")
                fang = int(float(at0[3])) if len(at0) > 3 else 0
                ox, oy = xform(bx, by, rot)
                eff0 = first(base, "effects")
                j = first(eff0, "justify") if eff0 else None
                if j and rot % 360 == 0:
                    just = [e for e in j[1:]]
            else:
                ox, oy = 0, 0
            if two_pin_rotated and k in ("Reference", "Value"):
                # fields turn with the symbol: 90 here reads level on the sheet
                ox, oy = 0, (-2.54 if k == "Reference" else 2.54)
                just = None
                fang = 90
            if small_vertical and k in ("Reference", "Value"):
                # both fields to the right of the body, reading level
                ox, oy = 1.524, (-0.762 if k == "Reference" else 1.016)
                just = [Sym("left")]
                fang = 0
            hidden = k not in ("Reference", "Value") or (k == "Reference" and hide_ref)
            if base is not None and k in ("Reference", "Value"):
                hidden = hidden or any(isinstance(e, list) and e[0] == "hide" for e in base) or \
                    any(isinstance(e, list) and e[0] == "effects" and Sym("hide") in e for e in base)
            eff = [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]]]
            if just:
                eff.append([Sym("justify")] + just)
            if hidden:
                eff.append([Sym("hide"), Sym("yes")])
            out.append([Sym("property"), k, v, [Sym("at"), snap(x + ox), snap(y + oy), fang], eff])
        for num in pins_of(symdef):
            out.append([Sym("pin"), num, [Sym("uuid"), uid(sheet.filename, key, "pin", num)]])
        out.append(self._instances(sheet, ref))
        return out

    def _power(self, sheet, net, x, y, direction, key):
        """Power symbol whose pin sits at (x, y), body pointing `direction`."""
        lib_id = POWER_NETS[net]
        sheet.lib_ids.add(lib_id)
        self.pwr_n += 1
        default_up = net != "GND"  # +3V3/+5V draw upwards, GND downwards
        dx, dy = direction
        if default_up:
            rot = {(0, -1): 0, (0, 1): 180, (-1, 0): 90, (1, 0): 270}[(dx, dy)]
        else:
            rot = {(0, 1): 0, (0, -1): 180, (-1, 0): 270, (1, 0): 90}[(dx, dy)]
        symdef = self.lib.get(lib_id)
        return self._symbol_inst(sheet, lib_id, f"#PWR{self.pwr_n:03d}", x, y, rot, net, "", {}, symdef, key,
                                 hide_ref=True)

    def _label(self, sheet, net, x, y, direction, is_global, key):
        ang = {(-1, 0): 180, (1, 0): 0, (0, -1): 90, (0, 1): 270}[direction]
        just = "right" if ang in (180, 270) else "left"
        if is_global:
            return [Sym("global_label"), net, [Sym("shape"), Sym("passive")], [Sym("at"), x, y, ang],
                    [Sym("fields_autoplaced"), Sym("yes")],
                    [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("justify"), Sym(just)]],
                    [Sym("uuid"), uid(sheet.filename, key)],
                    [Sym("property"), "Intersheetrefs", "${INTERSHEET_REFS}", [Sym("at"), x, y, 0],
                     [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("hide"), Sym("yes")]]]]
        return [Sym("label"), net, [Sym("at"), x, y, ang], [Sym("fields_autoplaced"), Sym("yes")],
                [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("justify"), Sym(just), Sym("bottom")]],
                [Sym("uuid"), uid(sheet.filename, key)]]

    def _wire(self, sheet, x0, y0, x1, y1, key):
        return [Sym("wire"), [Sym("pts"), [Sym("xy"), x0, y0], [Sym("xy"), x1, y1]],
                [Sym("stroke"), [Sym("width"), 0], [Sym("type"), Sym("default")]], [Sym("uuid"), uid(sheet.filename, key)]]

    def build_sheet(self, sheet, glob):
        items = []
        lib_ids = set(sheet.lib_ids)
        ends = []  # one per connection point: dict(net, x, y, d, key)
        occupied = set()  # every pin point and stub end on the sheet
        for p in sheet.parts:
            symdef = self.lib.get(p["lib_id"])
            lib_ids.add(p["lib_id"])
            items.append(self._symbol_inst(sheet, p["lib_id"], p["ref"], p["x"], p["y"], p["rot"], p["value"],
                                           p["footprint"], p["fields"], symdef, p["ref"]))
            pins = pins_of(symdef)
            unknown = set(p["nets"]) - set(pins)
            assert not unknown, (p["ref"], unknown)
            # connection points, stacked pins merged
            pts = {}
            for num, (px, py, pa, ln, nm, typ) in pins.items():
                ox, oy = xform(px, py, p["rot"])
                x, y = snap(p["x"] + ox), snap(p["y"] + oy)
                net = p["nets"].get(num)
                d = outward(pa, p["rot"])
                if (x, y) in pts:
                    assert pts[(x, y)][0] == net, (p["ref"], num, "stacked pins on different nets", pts[(x, y)][0], net)
                    continue
                pts[(x, y)] = (net, d, typ, num)
                occupied.add((x, y))
            # group by side, ordered along it
            sides = {}
            for (x, y), (net, d, typ, num) in pts.items():
                sides.setdefault(d, []).append(((y, x) if d[0] else (x, y), x, y, net, typ, num))
            for d, lst in sides.items():
                lst.sort()
                bus_nets, bus_pts, bus_stub = set(), {}, None
                if p["bus"] and d[0] != 0:
                    sig = [n for (_, _, _, n, _, _) in lst if n is not None and n not in POWER_NETS]
                    for n in {n for (_, _, _, n, _, _) in lst if n in POWER_NETS}:
                        ys = [y for (_, _, y, nn, _, _) in lst if nn == n]
                        if any(nn not in (None, n) and min(ys) < y < max(ys) for (_, _, y, nn, _, _) in lst):
                            bus_nets.add(n)
                    longest = max([len(n) for n in sig] or [0])
                    bus_stub = snap(p["stub"] + 1.0 * longest + 6.35)
                run = []
                prev_power_len = None
                for i, (_, x, y, net, typ, num) in enumerate(lst + [(None, None, None, "\0end", None, None)]):
                    if run and (net != run[0][2] or net is None):
                        # flush the run: stubs, a joining bar, one label/power symbol
                        rn = run[0][2]
                        stub = p["stub"]
                        if rn in bus_nets:
                            stub = bus_stub
                        elif rn in POWER_NETS and d[0] != 0 and len(run) == 1 and prev_power_len == stub:
                            stub = 3 * p["stub"]  # stagger sideways power symbols
                        pe = []
                        for (rx, ry, _, rnum) in run:
                            ex, ey = snap(rx + d[0] * stub), snap(ry + d[1] * stub)
                            items.append(self._wire(sheet, rx, ry, ex, ey, (p["ref"], rnum, "w")))
                            pe.append((ex, ey))
                            occupied.add((ex, ey))
                        for (ax, ay), (bx, by) in zip(pe, pe[1:]):
                            items.append(self._wire(sheet, ax, ay, bx, by, (p["ref"], run[0][3], "bar", bx, by)))
                        if rn in bus_nets:
                            bus_pts.setdefault(rn, []).extend(pe)
                        else:
                            ends.append(dict(net=rn, x=pe[0][0], y=pe[0][1], d=d, key=(p["ref"], run[0][3]), ref=p["ref"]))
                        prev_power_len = stub if (rn in POWER_NETS and len(run) == 1) else None
                        run = []
                    elif not run:
                        prev_power_len = prev_power_len if net is None or net in POWER_NETS else None
                    if net == "\0end":
                        break
                    if net is None:
                        if typ != "no_connect":
                            items.append([Sym("no_connect"), [Sym("at"), x, y], [Sym("uuid"), uid(sheet.filename, p["ref"], num, "nc")]])
                        prev_power_len = None
                        continue
                    run.append((x, y, net, num))
                for bn, pe in bus_pts.items():
                    pe.sort(key=lambda q: q[1])
                    for (ax, ay), (bx, by) in zip(pe, pe[1:]):
                        items.append(self._wire(sheet, ax, ay, bx, by, (p["ref"], bn, "bus", by)))
                    tail = pe[-1] if bn == "GND" else pe[0]
                    for (jx, jy) in pe[1:-1] + [tail]:
                        items.append([Sym("junction"), [Sym("at"), jx, jy], [Sym("diameter"), 0],
                                      [Sym("color"), 0, 0, 0, 0], [Sym("uuid"), uid(sheet.filename, p["ref"], bn, "j", jy)]])
                    # one symbol off the end of the bar: down for GND, up for supplies
                    ex, ey = tail
                    dy = 2.54 if bn == "GND" else -2.54
                    items.append(self._wire(sheet, ex, ey, ex, snap(ey + dy), (p["ref"], bn, "bustail")))
                    items.append(self._power(sheet, bn, ex, snap(ey + dy), (0, 1 if dy > 0 else -1), (p["ref"], bn, "busp")))
        # ends of one net that face each other in line, with nothing between:
        # join them with a wire and keep a single label
        by_net = {}
        for e in ends:
            by_net.setdefault(e["net"], []).append(e)
        direct = set()  # nets fully drawn as one wire (two local ends)
        quiet = set()  # ids of ends whose label is no longer needed

        def facing(a, b):
            if a["y"] == b["y"] and a["d"][1] == 0 and b["d"][1] == 0:
                lo, hi = (a, b) if a["x"] < b["x"] else (b, a)
                if lo["d"] == (1, 0) and hi["d"] == (-1, 0) and not any(
                        o[1] == a["y"] and lo["x"] < o[0] < hi["x"] for o in occupied):
                    return lo, hi
            if a["x"] == b["x"] and a["d"][0] == 0 and b["d"][0] == 0:
                lo, hi = (a, b) if a["y"] < b["y"] else (b, a)
                if lo["d"] == (0, 1) and hi["d"] == (0, -1) and not any(
                        o[0] == a["x"] and lo["y"] < o[1] < hi["y"] for o in occupied):
                    return lo, hi
            return None

        for net, es in by_net.items():
            if net in POWER_NETS:
                continue
            used = set()
            for i in range(len(es)):
                for j in range(i + 1, len(es)):
                    if i in used or j in used:
                        continue
                    f2 = facing(es[i], es[j])
                    if not f2:
                        continue
                    lo, hi = f2
                    used |= {i, j}
                    items.append(self._wire(sheet, lo["x"], lo["y"], hi["x"], hi["y"], ("direct", net, lo["x"], lo["y"])))
                    quiet.add(id(hi))
                    if len(es) == 2 and net not in glob:
                        # keep the name: a small label on the wire, reading along it
                        quiet.add(id(lo))
                        items.append(self._label(sheet, net, lo["x"], lo["y"], (1, 0) if lo["d"] == (1, 0) else (0, -1),
                                                 False, ("direct", net, "l")))
                        direct.add(net)
        for e in ends:
            if id(e) in quiet:
                continue
            if e["net"] in POWER_NETS:
                items.append(self._power(sheet, e["net"], e["x"], e["y"], e["d"], e["key"] + ("p",)))
            else:
                items.append(self._label(sheet, e["net"], e["x"], e["y"], e["d"], e["net"] in glob, e["key"] + ("l",)))
        for kind, net, x, y, rot in sheet.extra:
            lib_ids.add("power:PWR_FLAG")
            self.flg_n += 1
            sd = self.lib.get("power:PWR_FLAG")
            items.append(self._symbol_inst(sheet, "power:PWR_FLAG", f"#FLG{self.flg_n:03d}", x, y, 0, "PWR_FLAG", "", {},
                                           sd, ("flag", net), hide_ref=True))
            # flag pin is at its origin and points down: wire down, then the net
            items.append(self._wire(sheet, x, y, x, snap(y + 2.54), ("flag", net, "w")))
            if net in POWER_NETS:
                items.append(self._power(sheet, net, x, snap(y + 2.54), (0, 1), ("flag", net, "p")))
            else:
                items.append(self._label(sheet, net, x, snap(y + 2.54), (0, 1), net in glob, ("flag", net, "l")))
        lib_ids |= sheet.lib_ids
        for i, (s, x, y, size) in enumerate(sheet.notes):
            items.append([Sym("text"), s, [Sym("exclude_from_sim"), Sym("no")], [Sym("at"), x, y, 0],
                          [Sym("effects"), [Sym("font"), [Sym("size"), size, size]], [Sym("justify"), Sym("left"), Sym("top")]],
                          [Sym("uuid"), uid(sheet.filename, "note", i)]])
        return items, lib_ids

    def write(self, outdir, root_title, rev, date, company=""):
        glob = self._global_nets()
        self.pwr_n = self.flg_n = 0
        for s in self.sheets:
            items, lib_ids = self.build_sheet(s, glob)
            libsyms = [self.lib.get(l) for l in sorted(lib_ids)]
            doc = [Sym("kicad_sch"), [Sym("version"), Sym("20231120")], [Sym("generator"), "eeschema"],
                   [Sym("generator_version"), "8.0"], [Sym("uuid"), s.uuid], [Sym("paper"), s.paper],
                   [Sym("title_block"), [Sym("title"), s.title], [Sym("date"), date], [Sym("rev"), rev],
                    [Sym("company"), company], [Sym("comment"), 1, "Generated by hardware/kicad/gen_sch.py"]],
                   [Sym("lib_symbols")] + libsyms] + items
            with open(os.path.join(outdir, s.filename), "w", encoding="utf-8") as fh:
                fh.write(dump(doc) + "\n")
        # root sheet with one sheet symbol per page
        items = []
        x, y = 25.4, 30.48
        for i, s in enumerate(self.sheets):
            w, h = 50.8, 20.32
            items.append([Sym("sheet"), [Sym("at"), x, y], [Sym("size"), w, h], [Sym("fields_autoplaced"), Sym("yes")],
                          [Sym("stroke"), [Sym("width"), 0.1524], [Sym("type"), Sym("solid")]],
                          [Sym("fill"), [Sym("color"), 0, 0, 0, 0.0]], [Sym("uuid"), s.uuid],
                          [Sym("property"), "Sheetname", s.name, [Sym("at"), x, snap(y - 0.7), 0],
                           [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("justify"), Sym("left"), Sym("bottom")]]],
                          [Sym("property"), "Sheetfile", s.filename, [Sym("at"), x, snap(y + h + 0.6), 0],
                           [Sym("effects"), [Sym("font"), [Sym("size"), 1.27, 1.27]], [Sym("justify"), Sym("left"), Sym("top")]]],
                          [Sym("instances"), [Sym("project"), self.name, [Sym("path"), "/" + self.root_uuid, [Sym("page"), str(i + 2)]]]]])
            x += 63.5
            if x + 50.8 > 270:  # stay inside the A4 frame
                x = 25.4
                y += 38.1
        root = [Sym("kicad_sch"), [Sym("version"), Sym("20231120")], [Sym("generator"), "eeschema"],
                [Sym("generator_version"), "8.0"], [Sym("uuid"), self.root_uuid], [Sym("paper"), "A4"],
                [Sym("title_block"), [Sym("title"), root_title], [Sym("date"), date], [Sym("rev"), rev],
                 [Sym("company"), company], [Sym("comment"), 1, "Generated by hardware/kicad/gen_sch.py"]],
                [Sym("lib_symbols")]] + items + [[Sym("sheet_instances"), [Sym("path"), "/", [Sym("page"), "1"]]]]
        with open(os.path.join(outdir, self.name + ".kicad_sch"), "w", encoding="utf-8") as fh:
            fh.write(dump(root) + "\n")
