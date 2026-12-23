"""data.py: the setlists: banks of pages of sixteen pads, in a file of their own in the user's data.

    {"versao": 1, "bancos": [{"nome", "paginas": [{"nome", "quadros": [None or pad, sixteen of them]}]}]}
    pad:   {"nome", "origem" (only where the user's words replace the usual), "tipo": "som" | "camada" | "split",
            "divisoes": [first key of the second sound, ...], "volume": 100, "transp": 0, "sons": [sound, ...]}
    sound: {"motor": the Zynthian's engine code, "banco": its name, "banco_id", "timbre", "id", "volume": 100, "transp": 0}

Written whole or not at all, the one before kept beside it (setlists/backup)."""
import copy
import glob
import json
import os
import time

DIR = os.environ.get("ZYNTHIAN_MY_DATA_DIR", "/zynthian/zynthian-my-data") + "/setlists"
PADS = 16
XV = "JV/Roland XV-3080"
BACKUPS = 40
NOTES = ("C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B")


def note_name(n):
    """as the Zynthian names them: 60 is C3"""
    return "%s%d" % (NOTES[n % 12], n // 12 - 2)


def empty_page(name):
    return {"nome": name, "quadros": [None] * PADS}


def empty():
    return {"versao": 1, "bancos": [{"nome": "Igreja", "paginas": [empty_page("Página 1")]}]}


def _num(v, low, high, default):
    try:
        return max(low, min(high, int(v)))
    except (TypeError, ValueError):
        return default


def sane(d):
    """what the rest may count on, whatever the file was: raises only where it is no setlist at all"""
    banks = []
    for b in d["bancos"]:
        pages = []
        for p in b.get("paginas") or []:
            pads = []
            for q in (list(p.get("quadros") or []) + [None] * PADS)[:PADS]:
                sounds = [s for s in (q or {}).get("sons") or [] if s.get("motor") and s.get("id") is not None]
                if not sounds:
                    pads.append(None)
                    continue
                for s in sounds:
                    s["volume"] = _num(s.get("volume", 100), 0, 127, 100)
                    s["transp"] = _num(s.get("transp", 0), -48, 48, 0)
                    for k in ("banco", "timbre"):
                        s[k] = str(s.get(k) or "")
                q["sons"] = sounds[:8]
                q["nome"] = str(q.get("nome") or sounds[0]["timbre"])
                q["volume"] = _num(q.get("volume", 100), 0, 127, 100)
                q["transp"] = _num(q.get("transp", 0), -48, 48, 0)
                q["tipo"] = "som" if len(sounds) == 1 else "split" if q.get("tipo") == "split" else "camada"
                if q["tipo"] == "split":
                    cuts = [_num(c, 1, 127, 60) for c in (q.get("divisoes") or [])][:len(sounds) - 1]
                    while len(cuts) < len(sounds) - 1:
                        cuts.append(min(127, (cuts[-1] if cuts else 48) + 12))
                    q["divisoes"] = sorted(cuts)
                else:
                    q.pop("divisoes", None)
                pads.append(q)
            pages.append({"nome": str(p.get("nome") or "Página"), "quadros": pads})
        banks.append({"nome": str(b.get("nome") or "Banco"), "paginas": pages or [empty_page("Página 1")]})
    return {"versao": 1, "bancos": banks or empty()["bancos"]}


def load(path=None):
    """the setlists, and why they are not the file's where they are not"""
    path = path or DIR + "/setlists.json"
    said = None
    for p in [path] + sorted(glob.glob(os.path.dirname(path) + "/backup/setlists-*.json"), reverse=True):
        try:
            with open(p, encoding="utf-8") as f:
                return sane(json.load(f)), said
        except FileNotFoundError:
            continue
        except Exception as e:
            said = "%s não pôde ser lido (%s); aberta a cópia anterior" % (os.path.basename(p), e)
    return empty(), said


def save(d, path=None):
    path = path or DIR + "/setlists.json"
    folder = os.path.dirname(path) + "/backup"
    os.makedirs(folder, exist_ok=True)
    if os.path.exists(path):
        kept = "%s/setlists-%s.json" % (folder, time.strftime("%Y-%m-%d-%H%M%S"))
        n = 1
        while os.path.exists(kept):
            n += 1
            kept = "%s/setlists-%s-%d.json" % (folder, time.strftime("%Y-%m-%d-%H%M%S"), n)
        with open(path, "rb") as f, open(kept, "wb") as t:
            t.write(f.read())
            t.flush()
            os.fsync(t.fileno())
        for old in sorted(glob.glob(folder + "/setlists-*.json"))[:-BACKUPS]:
            os.remove(old)
    write(path, d)


def write(path, d):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".novo", "w", encoding="utf-8") as f:
        json.dump(d, f, ensure_ascii=False, indent=1)
        f.flush()
        os.fsync(f.fileno())
    os.replace(path + ".novo", path)


def state(**new):
    """where it was: the bank and page that were open, for the next start; not part of the setlists"""
    path = DIR + "/estado.json"
    try:
        with open(path, encoding="utf-8") as f:
            d = json.load(f)
    except Exception:
        d = {}
    if new and any(d.get(k) != v for k, v in new.items()):
        d.update(new)
        write(path, d)
    return d


# ---------------------------------------------------------------- what is said of a pad

SHORT = {XV: "XV", "JV/VirtualJV": "Virtual JV", "FS": "FluidSynth", "SF": "Sfizz", "LS": "LinuxSampler",
         "ZY": "ZynAddSubFX", "BF": "setBfree", "PT": "Pianoteq"}
TAG = {XV: "XV", "JV/VirtualJV": "JV", "FS": "SF2", "SF": "SFZ", "LS": "SFZ", "ZY": "ZYN", "BF": "B3", "PT": "PTQ"}


def engine_name(code):
    return SHORT.get(code) or code.split("/", 1)[-1]


def tag(code):
    return TAG.get(code) or "".join(c for c in code.split("/", 1)[-1].upper() if c.isalnum())[:6]


def board(sound):
    """the SRX board an XV-3080's sound is of, 0 where of none"""
    b = sound.get("banco", "")
    if sound["motor"] == XV and b.startswith("SRX-") and b[4:6].isdigit():
        return int(b[4:6])
    return 0


def boards(page):
    out = []
    for q in page["quadros"]:
        for s in (q or {}).get("sons", []):
            b = board(s)
            if b and b not in out:
                out.append(b)
    return out


def tags(pad):
    out = []
    for s in pad["sons"]:
        t = tag(s["motor"])
        if t not in out:
            out.append(t)
    return out + {"camada": ["CAMADA"], "split": ["SPLIT"]}.get(pad["tipo"], [])


def origin(pad):
    if pad.get("origem"):
        return pad["origem"]
    sounds = pad["sons"]
    if pad["tipo"] == "split":
        return "Split em " + " e ".join(note_name(c) for c in pad["divisoes"])
    if pad["tipo"] == "camada":
        names = []
        for s in sounds:
            n = engine_name(s["motor"])
            if n not in names:
                names.append(n)
        return "%s · %d camadas" % (" + ".join(names), len(sounds))
    s = sounds[0]
    if s["motor"] in ("FS", "SF", "LS"):
        return "%s · %s" % (engine_name(s["motor"]), s["timbre"])
    return "%s · %s" % (engine_name(s["motor"]), s["timbre"])


def ranges(pad):
    """for each of its sounds, the keys it has"""
    n = len(pad["sons"])
    if pad["tipo"] != "split":
        return [(0, 127)] * n
    cuts = [0] + pad["divisoes"] + [128]
    return [(cuts[k], cuts[k + 1] - 1) for k in range(n)]


copy_of = copy.deepcopy


def heard(page):
    """what of a page is heard: a name that changes changes none of it, and loads nothing"""
    return [q and (ranges(q), q["volume"], q["transp"], [(s["motor"], str(s["id"]), s["volume"], s["transp"]) for s in q["sons"]])
            for q in page["quadros"]] if page else None


def soundfont(path):
    """a SoundFont's presets, read from the file: [(bank, program, name, as FluidSynth writes it)]"""
    out = []
    with open(path, "rb") as f:
        if f.read(4) != b"RIFF":
            raise ValueError("não é uma SoundFont: " + os.path.basename(path))
        f.seek(12)
        while True:
            head = f.read(8)
            if len(head) < 8:
                break
            size = int.from_bytes(head[4:], "little")
            if head[:4] == b"LIST" and f.read(4) == b"pdta":
                end = f.tell() + size - 4
                while f.tell() < end:
                    h = f.read(8)
                    n = int.from_bytes(h[4:], "little")
                    if h[:4] == b"phdr":
                        d = f.read(n)
                        for k in range(0, n - 38, 38):
                            name = d[k:k + 20].split(b"\0")[0].decode("latin-1").strip()
                            program, bank = (int.from_bytes(d[k + a:k + a + 2], "little") for a in (20, 22))
                            out.append((bank, program, name.replace("_", " "), "%03d-%03d %s" % (bank, program, name)))
                        return sorted(out)
                    f.seek(n + (n & 1), 1)
            elif head[:4] == b"LIST":
                f.seek(size - 4 + (size & 1), 1)
            else:
                f.seek(size + (size & 1), 1)
    return out
