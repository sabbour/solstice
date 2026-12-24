"""Playable factory controls and their native probe edits."""
import re


BASE = ("Filter 1 Cutoff", "Filter 1 Resonance", "Amp Envelope Attack",
        "Amp Envelope Decay", "Amp Envelope Sustain", "Amp Envelope Release")
FILTER_TYPES = tuple(range(15))
UNISON = (1, 2, 3, 4, 5)
CATEGORICAL = {
    "Filter 1 Type": FILTER_TYPES, "Filter 2 Type": FILTER_TYPES,
    "Source 1 Wavetable Unison": UNISON, "Source 2 Wavetable Unison": UNISON,
}
ROUTE = re.compile(r'<CONNECTION\s+source="([^"]+)"\s+dest="([^"]+)"\s+weight="([^"]+)"')


def field_list():
    fields = list(BASE)
    for slot in range(1, 7):
        fields.append("Source %d Level" % slot)
        fields.append("Source %d Coarse" % slot)
    for slot in (1, 2):
        fields.append("Source %d Wavetable Detune" % slot)
    fields.extend(("Filter 2 Cutoff", "Filter 2 Resonance"))
    for slot in (1, 2):
        fields.extend(("Filter %d Envelope Amount" % slot, "Filter %d Envelope Attack" % slot,
                       "Filter %d Envelope Decay" % slot, "Filter %d Envelope Sustain" % slot,
                       "Filter %d Envelope Release" % slot))
    for slot in range(1, 6):
        fields.extend(("LFO %d Rate" % slot, "LFO %d Depth" % slot))
    for slot in range(1, 13):
        fields.extend(("Effect %d Chorus" % slot, "Effect %d Delay" % slot,
                       "Effect %d Reverb" % slot))
    return tuple(fields)


FIELDS = field_list()
EFFECTS = {"Chorus": ("4", "Chorus"), "Delay": ("5", "SimpleDelay"),
           "Reverb": ("8", "RoomReverb")}
EFFECT_FIELDS = {
    "Chorus": ("Chorus Dry / Wet",), "Delay": ("Simple Delay Left Wet", "Simple Delay Right Wet"),
    "Reverb": ("Room Reverb Dry / Wet",),
}
MODEL_DELAY = {"6": "Model Delay Dry / Wet", "9": "Big Reverb Dry / Wet"}


def number(value, default=0.0):
    try:
        return float(value)
    except (TypeError, ValueError):
        return default


def token(value):
    return "%.12f" % float(value)


def routes(text):
    return {(source, dest): number(weight) for source, dest, weight in ROUTE.findall(text)}


def active(fields, text):
    routes_ = routes(text)
    enabled = lambda key: number(fields.get(key)) > 0
    source = lambda n: enabled("Source %d Enabled" % n)
    filt = lambda n: enabled("Filter %d Enabled" % n)
    active = {}
    for field in FIELDS + tuple(CATEGORICAL):
        parts = field.split()
        if field.startswith("Source"):
            n = int(parts[1])
            kind = number(fields.get("Source %d Type" % n), -1)
            active[field] = source(n) and (field.endswith("Level") or
                            n in (1, 2) and kind == 0 and ("Wavetable" in field or field.endswith("Coarse")))
        elif field.startswith("Filter"):
            n = int(parts[1])
            active[field] = filt(n)
            if "Envelope" in field:
                active[field] = active[field] and (("Envelope %d:0" % (n+1), "Filter %d:0" % n) in routes_
                                                   or n in (1, 2))
        elif field.startswith("Amp"):
            active[field] = field in fields
        elif field.startswith("LFO"):
            n = int(parts[1])
            if field.endswith("Rate"):
                active[field] = any(key[0] == "LFO %d:0" % n for key in routes_) or (n == 1 and source(1))
            else:
                active[field] = any(key[0] == "LFO %d:0" % n and key[1] in
                                    ("Source 1:2", "Source 1:0", "Filter 1:0", "Filter 2:0") for key in routes_) or (n == 1 and source(1))
        elif field.startswith("Effect"):
            n = int(parts[1])
            kind = parts[2]
            typ = str(int(number(fields.get("Effect %d Type" % n))))
            suffixes = (MODEL_DELAY[typ],) if typ in MODEL_DELAY else EFFECT_FIELDS[kind]
            present = all("Effect %d %s" % (n, suffix) in fields for suffix in suffixes)
            active[field] = present and enabled("Effect %d Enabled" % n) and (
                typ == EFFECTS[kind][0] or kind == "Delay" and typ == "6" or kind == "Reverb" and typ == "9")
    # The probe can add one missing effect per kind in the first empty slot.
    for kind in EFFECTS:
        if not any(active.get("Effect %d %s" % (n, kind)) for n in range(1, 13)):
            for n in range(1, 13):
                if "Effect %d Type" % n in fields and "Effect %d Enabled" % n in fields and int(number(fields["Effect %d Type" % n])) == 0 and not any(
                        active.get("Effect %d %s" % (n, other)) for other in EFFECTS if other != kind):
                    active["Effect %d %s" % (n, kind)] = True
                    break
    # Coarse is native on all source types; Wavetable detune and unison are native on 1/2.
    for n in range(1, 7):
        field = "Source %d Coarse" % n
        if field in active:
            active[field] = source(n)
    for n in (1, 2):
        field = "Source %d Wavetable Detune" % n
        if field in active:
            active[field] = active[field] and number(fields.get("Source %d Wavetable Unison" % n)) > .125
    return active


def value(field, fields, text):
    if field in fields:
        return number(fields[field])
    if field.startswith("Filter") and "Envelope" in field:
        n = int(field.split()[1])
        if field.endswith("Amount"):
            return routes(text).get(("Envelope %d:0" % (n+1), "Filter %d:0" % n), 0)
        return number(fields.get("Envelope %d %s" % (n+1, field.split()[-1])))
    if field.startswith("LFO"):
        n = int(field.split()[1])
        if field.endswith("Rate"):
            return number(fields.get("LFO %d Frequency" % n))
        return next((weight for (source, dest), weight in routes(text).items()
                     if source == "LFO %d:0" % n and dest in
                     ("Source 1:2", "Source 1:0", "Filter 1:0", "Filter 2:0")), 0)
    if field.startswith("Effect"):
        _, slot, kind = field.split()
        typ = str(int(number(fields.get("Effect %s Type" % slot))))
        suffix = MODEL_DELAY.get(typ) if typ in MODEL_DELAY else EFFECT_FIELDS[kind][0]
        return number(fields.get("Effect %s %s" % (slot, suffix)))
    return 0


def bounds(field):
    if field.endswith("Coarse"):
        return -1, 1
    if field.endswith("Amount") or field.endswith("Depth"):
        return -2, 2
    return 0, 1


def native(field, target, fields, text):
    if field in CATEGORICAL:
        if field.endswith("Unison"):
            return [["param", field, str((int(target)-1)/4)]]
        return [["param", field, str(int(target))]]
    if field.startswith("Filter") and "Envelope" in field:
        n = int(field.split()[1])
        if field.endswith("Amount"):
            return [["route", "Envelope %d:0" % (n+1), "Filter %d:0" % n, token(target)]]
        return [["param", "Envelope %d %s" % (n+1, field.split()[-1]), token(target)]]
    if field.startswith("LFO"):
        n = int(field.split()[1])
        if field.endswith("Rate"):
            return [["param", "LFO %d Frequency" % n, token(target)]]
        dest = next((dest for (source, dest) in routes(text)
                     if source == "LFO %d:0" % n and dest in
                     ("Source 1:2", "Source 1:0", "Filter 1:0", "Filter 2:0")), "Source 1:2")
        return [["route", "LFO %d:0" % n, dest, token(target)]]
    if field.startswith("Effect"):
        _, slot, kind = field.split()
        typ = str(int(number(fields.get("Effect %s Type" % slot))))
        result = []
        if typ in ("0", "0.0"):
            result = [["effect", int(slot), EFFECTS[kind][1]], ["param", "Effect %s Enabled" % slot, "1"]]
        suffixes = (MODEL_DELAY[typ],) if typ in MODEL_DELAY else EFFECT_FIELDS[kind]
        return result + [["param", "Effect %s %s" % (slot, suffix), token(target)] for suffix in suffixes]
    return [["param", field, token(target)]]
