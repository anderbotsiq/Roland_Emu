"""first.py: the bank the Setlist starts with, of the sounds this Zynthian has: run by the installer, once.

The approved simulation's two pages.  The XV-3080 holds two SRX boards, and the first page of the simulation asked for
five: it has SRX-04 and SRX-10, and what was of the others is of the XV-3080's own banks.  A sound that is not here
leaves its pad empty, and is said."""
import json
import os
import sys

from . import data
from .data import XV

JALV = "/zynthian/config/jalv/presets_%s.json"
SF2 = "/zynthian/zynthian-my-data/soundfonts/sf2/"
SFZ = "/zynthian/zynthian-data/soundfonts/sfz/Pianos/"
JV = "JV/VirtualJV"

PIANO = ("SF", SFZ + "Zynthian Salamander Grand/AccurateSalamanderGrand-Z.sfz", "Zynthian Salamander Grand")
CHOIR = ("FS", SF2 + "SoltonMS50 Choir1.sf2")
SLOW = (XV, "SRX-04 Symphonique Strings", "SRX-04 013 SymphStrings")
SOFT = (XV, "Patch PR-E", "PR-E 046 Warmth Pad")

# these come out 10 to 15 dB above the XV-3080's sounds: the volume that brings each beside them
LOUDER = {"Choir1 MS50": 20, "Ensemble MS50 Igrej": 20, "Great Church": 45, "Flute": 35}

# name, its sounds, its kind, first keys of the ones on the right, and the simulation's words where they still hold
BANK = ("Igreja", [
    ("Culto Domingo", [
        ("Piano Abertura", [PIANO], "som", None, "Salamander Grand · Sfizz"),
        ("Rhodes Louvor", [(XV, "Patch PR-A", "PR-A 027 Delicate EP")]),
        ("Cordas Igreja", [SLOW], "som", None, "XV · SRX-04 Symphonique"),
        ("Coral MS50", [CHOIR], "som", None, "FluidSynth · Choir1 MS50"),
        ("Ensemble Igreja", [("FS", SF2 + "SoltonMS50_Ensemble_Igreja35.sf2")], "som", None, "SoltonMS50 Igreja35"),
        ("Pad Suave", [SOFT, (JV, "RD500 Factory", "Soft Pad")], "camada"),
        ("Metais Festa", [(XV, "SRX-10 Big Brass Ensemble", "SRX-10 001 Pop Brs Sect")], "som", None, "XV · SRX-10 Big Brass"),
        ("Piano + Cordas", [PIANO, SLOW], "split", [60]),
        ("Órgão Igreja", [(JV, "JV880 Factory Internal", "Great Church")], "som", None, "Virtual JV · Organ"),
        ("Piano Concerto", [(XV, "Patch PR-E", "PR-E 001 Grand XV")]),
        ("EP Clássico", [(XV, "Patch PR-E", "PR-E 012 Retro Rhodes")]),
        ("Orquestra", [(XV, "Patch PR-D", "PR-D 050 Full Orchest")]),
        ("Baixo + Piano", [(XV, "Patch PR-F", "PR-F 045 XV Ac.Bass"), (XV, "Patch PR-A", "PR-A 004 Nice Piano")], "split", [52]),
        ("Flauta Solo", [(JV, "XP-02 Orchestral", "Flute")], "som", None, "Virtual JV · Flute"),
        ("Sinos Natal", [(XV, "Patch PR-D", "PR-D 022 Belfry Chime")], "som", None, "XV · PR-D Bells"),
        None]),
    ("Ensaio Coral", [
        ("Piano Ensaio", [PIANO], "som", None, "Salamander Grand · Sfizz"),
        ("Coral Aah", [CHOIR], "som", None, "FluidSynth · Choir1 MS50"),
        ("Cordas Lentas", [(XV, "SRX-04 Symphonique Strings", "SRX-04 019 Warm Section")], "som", None, "XV · SRX-04 Strings"),
        ("Pad Coral", [SOFT, CHOIR], "camada", None, "XV + SF2 · 2 camadas")])])


def sound(s):
    out = {"motor": s[0], "volume": 100, "transp": 0}
    if s[0] in (XV, JV):
        with open(JALV % s[0][3:].replace(" ", "_"), encoding="utf-8") as f:
            bank = json.load(f)[s[1]]
        url = next(p["url"] for p in bank["presets"] if p["label"].replace("_", " ").strip() == s[2])
        out.update(banco=s[1], banco_info=[bank["bank_url"], None, s[1], None], timbre=s[2], id=url,
                   timbre_info=[url, None, s[2], bank["bank_url"]])
    elif s[0] == "FS":
        bank, program, name, line = data.soundfont(s[1])[0]
        file = os.path.basename(s[1])
        title = os.path.splitext(file)[0].replace("_", " ")
        out.update(banco=title, banco_info=[s[1], None, title, None, file], timbre=name, id=s[1] + "/" + line,
                   timbre_info=[s[1] + "/" + line, [bank % 128, bank // 128, program], name, s[1]])
    else:
        os.stat(s[1])
        folder = os.path.dirname(os.path.dirname(s[1]))
        out.update(banco=os.path.basename(folder), banco_info=[folder, None, os.path.basename(folder), None, os.path.basename(folder)],
                   timbre=s[2], id=s[1], timbre_info=[s[1], 0, s[2], "sfz", os.path.relpath(s[1], folder)])
    return out


def make():
    missing, pages = [], []
    for page, pads in BANK[1]:
        here = data.empty_page(page)
        for n, pad in enumerate(pads):
            if not pad:
                continue
            name, sounds, kind, cuts, words = (pad + ("som", None, None))[:2] + (pad[2:] + ("som", None, None)[len(pad) - 2:])
            try:
                q = {"nome": name, "tipo": kind, "volume": 100, "transp": 0, "sons": [sound(s) for s in sounds]}
            except (OSError, StopIteration, KeyError, IndexError, ValueError):
                missing.append("%s (%s)" % (name, page))
                continue
            for one in q["sons"]:
                if one["timbre"] in LOUDER:
                    one["volume"] = LOUDER[one["timbre"]]
            if cuts:
                q["divisoes"] = cuts
            if words:
                q["origem"] = words
            here["quadros"][n] = q
        pages.append(here)
    return data.sane({"versao": 1, "bancos": [{"nome": BANK[0], "paginas": pages}]}), missing


if __name__ == "__main__":
    path = data.DIR + "/setlists.json"
    if os.path.exists(path):
        sys.exit("já existe: " + path)
    d, missing = make()
    data.save(d)
    print("Setlist: banco %s, %d sons" % (BANK[0], sum(1 for p in d["bancos"][0]["paginas"] for q in p["quadros"] if q)))
    for m in missing:
        print("  sem o som, o quadro ficou vazio: " + m)
