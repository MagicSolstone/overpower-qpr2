"""Vehicle physics files: Cars\\<Name>\\<Name>.params. See docs\\vehicle-format.md.

A vehicle's file only names what differs from Generic\\Generic.params. This reads
both, gives every setting with its default and the vehicle's value, and writes back
a new vehicle file holding just the differences."""
import re
from pathlib import Path

# a list of numbers: (count setting, list setting, numbers per line)
CURVES = {
    "ENGINETORQUECURVE": ("NENGINEBINS", 1), "BRAKECURVE": ("NBRAKEBINS", 1),
    "GEARRATIOS": ("NGEARS", 3), "CORNERINGFORCECURVE": ("NCORNERINGFORCEBINS", 1),
    "ANGDAMPINGCURVE": ("NANGDAMPINGBINS", 1), "SIDEFORCECURVE": ("NSIDEFORCEBINS", 1),
    "SLIDESCALECURVE": ("NSLIDESCALEBINS", 1), "STEERRATECURVE": ("NSTEERRATEBINS", 1),
}
COUNT_OF = {count: curve for curve, (count, _) in CURVES.items()}
WHEEL_KEYS = ["WHEELOFFSET", "WHEELMASS", "WHEELRADIUS", "WHEELWIDTH", "WHEELMINPOS",
              "WHEELMAXPOS", "WHEELMAXVEL", "WHEELSTIFFNESS", "WHEELDAMPING"]


def numbers(text):
    return [float(w) for w in re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", text)]


def parse(text):
    """The settings of a file in order: [{key, values, curve, atv, comment, wheel}].
    values is a list of numbers (a list of lines for curves); words are kept as is."""
    out, atv, wheel = [], False, None
    lines = text.replace("\r", "").split("\n")
    i = 0
    while i < len(lines):
        raw = lines[i]
        i += 1
        body, _, comment = raw.partition("//")
        words = body.split()
        if not words:
            continue
        key = words[0].upper()
        if key == "ATV_BEGIN":
            atv = True
            continue
        if key == "ATV_END":
            atv = False
            continue
        if key in ("END",):
            continue
        if key == "WHEEL":
            wheel = int(words[1])
            continue
        if key in COUNT_OF:
            continue                                     # the count follows from the list
        if key in CURVES:
            count, width = CURVES[key]
            rows = [numbers(body)] if len(words) > 1 else []
            while i < len(lines) and (len(rows) < _count(out, text, key, lines)):
                row = lines[i].partition("//")[0]
                i += 1
                if row.strip():
                    rows.append(numbers(row))
            out.append({"key": key, "values": rows, "curve": True, "atv": atv,
                        "comment": comment.strip(), "wheel": None})
            continue
        vals = []
        for w in words[1:]:
            try:
                vals.append(float(w))
            except ValueError:
                vals.append(w)
        out.append({"key": key, "values": vals, "curve": False, "atv": atv,
                    "comment": comment.strip(), "wheel": wheel if key in WHEEL_KEYS else None})
    return out


def _count(out, text, key, lines):
    """How many lines the list has, from its NxxxBINS line."""
    count_key = CURVES[key][0]
    m = re.search(r"(?im)^\s*" + count_key + r"\s+(\d+)", "\n".join(lines))
    return int(m.group(1)) if m else 0


def ident(s):
    """A setting's name in the page: wheel settings carry the wheel number."""
    return s["key"] if s["wheel"] is None else f"{s['key']}#{s['wheel']}"


def merged(generic_text, car_text):
    """Every setting: generic value, the vehicle's value, and whether it differs."""
    base = {ident(s): s for s in parse(generic_text)}
    own = {ident(s): s for s in parse(car_text)} if car_text else {}
    items = []
    for k, s in base.items():
        mine = own.get(k, s)
        items.append({"id": k, "key": s["key"], "wheel": s["wheel"], "curve": s["curve"],
                      "atv": s["atv"], "comment": s["comment"], "default": s["values"],
                      "values": mine["values"], "changed": mine["values"] != s["values"]})
    for k, s in own.items():                             # a setting only this vehicle has
        if k not in base:
            items.append({"id": k, "key": s["key"], "wheel": s["wheel"], "curve": s["curve"],
                          "atv": s["atv"], "comment": s["comment"], "default": s["values"],
                          "values": s["values"], "changed": False, "extra": True})
    return items


def fmt(v):
    if isinstance(v, str):
        return v
    return ("%g" % round(v, 5))


def write(name, items):
    """The text of a vehicle file holding only what differs from the defaults."""
    std, atv = [], []
    wheels = {}
    for s in items:
        if s["values"] == s["default"] and not s.get("extra"):
            continue
        if s["curve"]:
            count = CURVES[s["key"]][0]
            lines = [f"{count}\t{len(s['values'])}", s["key"]]
            lines += ["\t" + "\t".join(fmt(v) for v in row) for row in s["values"]]
        else:
            lines = [f"{s['key']}\t" + "\t".join(fmt(v) for v in s["values"])]
        if s["wheel"] is not None:
            wheels.setdefault(s["wheel"], []).append(lines)
        else:
            (atv if s["atv"] else std).append(lines)
    text = [f"//", f"// {name} parameters (written by the vehicle editor: only what differs from Generic)", "//", ""]
    for lines in std:
        text += lines
    for n in sorted(wheels):
        text += ["", f"WHEEL\t{n}"]
        for lines in wheels[n]:
            text += lines
    if wheels:
        text.insert(len(text), "")
    text += ["", "END", ""]
    if atv:
        text += ["ATV_BEGIN"]
        for lines in atv:
            text += lines
        text += ["ATV_END", ""]
    return "\n".join(text)


def vehicles(cars):
    return sorted(p.name for p in Path(cars).iterdir()
                  if p.is_dir() and p.name != "Generic" and (p / (p.name + ".params")).is_file())
