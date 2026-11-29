"""The `data` part of tools/gen-data.py: builds data/emoji.dat.

File format (all integers little-endian):

    "EPMD" u32 version u32 n_entries
    n_entries * { char name[24] (NUL-padded), u32 offset, u32 zsize, u32 size }
    ... zlib-compressed entry bodies ...

Entries:
    emoji        TSV, one line per emoji, in display order:
                 emoji \\t group \\t English name \\t keywords|... \\t shortcodes|...
    atlas        u16 cell, u16 columns, u16 rows, then RGBA pixels of the
                 picture atlas; emoji number i is cell i (row-major)
    langs        TSV: code \\t name of the language in itself
    lang/<code>  TSV, one line per emoji, same order: name \\t keywords|...
    search       for every emoji, all names and keywords of all languages
                 folded like search_fold() does (lowercase, no diacritics),
                 without repeats; fields end with \\n, emoji end with \\x1e
"""
import html
import json
import re
import struct
import unicodedata
import urllib.request
import zlib
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, features

ROOT = Path(__file__).resolve().parent.parent
CACHE = ROOT / "build" / "gen-cache"
OUT = ROOT / "data" / "emoji.dat"

EMOJI_TEST = "https://unicode.org/Public/emoji/latest/emoji-test.txt"
CLDR_REF = "release-49"
CLDR = f"https://raw.githubusercontent.com/unicode-org/cldr/{CLDR_REF}/common"
CLDR_LIST = f"https://api.github.com/repos/unicode-org/cldr/contents/common/annotations?ref={CLDR_REF}"
GEMOJI = "https://raw.githubusercontent.com/github/gemoji/master/db/emoji.json"

ICON = 18          # picture size in the atlas, pixels
ATLAS_COLS = 64
RENDER = 109       # the bitmap size of Noto Color Emoji
COVERAGE = 0.999   # share of name characters the pixel font must cover

SKIN = range(0x1F3FB, 0x1F400)


def fetch(url, name):
    path = CACHE / name
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        req = urllib.request.Request(url, headers={"User-Agent": "emoji-pick-me data generator"})
        try:
            with urllib.request.urlopen(req, timeout=60) as r:
                data = r.read()
        except urllib.error.HTTPError as e:
            if e.code == 404:
                path.write_bytes(b"")
                return ""
            raise
        path.write_bytes(data)
    return path.read_text(encoding="utf-8")


def key(s):
    return s.replace("️", "")


# ── emoji list ──

def read_emoji_test():
    out, group = [], ""
    for line in fetch(EMOJI_TEST, "emoji-test.txt").splitlines():
        if line.startswith("# group:"):
            group = line.split(":", 1)[1].strip()
            continue
        if not line or line.startswith("#") or "; fully-qualified" not in line:
            continue
        if group == "Component":
            continue
        cps = line.split(";")[0].split()
        e = "".join(chr(int(c, 16)) for c in cps)
        if any(ord(c) in SKIN for c in e):
            continue  # skin tone variants: only the default one is listed
        name = line.split("#", 1)[1].strip().split(" ", 2)[2]  # "😀 E1.0 grinning face"
        out.append((e, group, name))
    return out


# ── CLDR ──

ANN = re.compile(r'<annotation cp="([^"]+)"( type="tts")?>([^<]*)</annotation>')


def parse_annotations(code):
    names, words = {}, {}
    for kind in ("annotations", "annotationsDerived"):
        xml = fetch(f"{CLDR}/{kind}/{code}.xml", f"cldr/{kind}/{code}.xml")
        for m in ANN.finditer(xml):
            cp = key(html.unescape(m.group(1)))
            text = html.unescape(m.group(3)).strip()
            if not text or text == "↑↑↑":
                continue
            target = names if m.group(2) else words
            target.setdefault(cp, text)
    kw = {cp: [w.strip() for w in v.split("|") if w.strip()] for cp, v in words.items()}
    return names, kw


def autonym(code):
    """The language's name in itself, from CLDR main/<code>.xml."""
    xml = fetch(f"{CLDR}/main/{code}.xml", f"cldr/main/{code}.xml")
    lang = code.split("_")[0]
    m = re.search(rf'<language type="{re.escape(lang)}">([^<]+)</language>', xml)
    name = html.unescape(m.group(1)) if m else code
    if "_" in code:
        script = code.split("_")[1]
        m = re.search(rf'<script type="{re.escape(script)}">([^<]+)</script>', xml)
        if m:
            name += f" ({html.unescape(m.group(1))})"
    return name[:1].upper() + name[1:]


def cldr_codes():
    listing = json.loads(fetch(CLDR_LIST, "cldr/annotations-list.json"))
    codes = sorted(e["name"][:-4] for e in listing if e["name"].endswith(".xml"))
    # base languages, plus variants that differ by script (sr_Latn, uz_Cyrl);
    # regional variants (en_AU, es_419) are left out
    return [c for c in codes if c != "root" and
            ("_" not in c or re.fullmatch(r"[a-z]+_[A-Z][a-z]{3}", c))]


# ── pictures ──

def render_atlas(emoji, font_path):
    if not features.check("raqm"):
        raise SystemExit("Pillow is built without raqm: ZWJ sequences would break")
    font = ImageFont.truetype(font_path, RENDER, layout_engine=ImageFont.Layout.RAQM)
    one = font.getlength("😀")
    keep, cells = [], []
    for e in emoji:
        s = e[0]
        if abs(font.getlength(s) - one) > 1:
            continue  # the font has no single picture for this sequence
        big = Image.new("RGBA", (int(one) + 8, int(one) + 8), (0, 0, 0, 0))
        ImageDraw.Draw(big).text((4, 4), s, font=font, embedded_color=True)
        bbox = big.getbbox()
        if not bbox:
            continue
        cells.append(pixelate(big.crop(square(bbox))))
        keep.append(e)
    rows = (len(cells) + ATLAS_COLS - 1) // ATLAS_COLS
    atlas = Image.new("RGBA", (ATLAS_COLS * ICON, rows * ICON), (0, 0, 0, 0))
    for i, c in enumerate(cells):
        atlas.paste(c, ((i % ATLAS_COLS) * ICON, (i // ATLAS_COLS) * ICON))
    return keep, atlas, rows


def square(b):
    x0, y0, x1, y1 = b
    side = max(x1 - x0, y1 - y0)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    return (round(cx - side / 2), round(cy - side / 2),
            round(cx - side / 2) + side, round(cy - side / 2) + side)


def pixelate(img):
    """Big smooth picture -> ICON x ICON pixel art with hard edges."""
    # average in premultiplied alpha so edges do not get dark fringes
    small = img.convert("RGBa").resize((ICON, ICON), Image.BOX).convert("RGBA")
    px = small.load()
    for y in range(ICON):
        for x in range(ICON):
            r, g, b, a = px[x, y]
            px[x, y] = (r, g, b, 255) if a >= 110 else (0, 0, 0, 0)
    return small


# ── output ──

def tsv(s):
    return s.replace("\t", " ").replace("\n", " ")


def fold_text(s, folds):
    return "".join(chr(folds.get(ord(c), ord(c))) for c in s)


def build(folds, font_path):
    covered = set(folds)
    emoji = read_emoji_test()
    emoji, atlas, rows = render_atlas(emoji, font_path)
    print(f"emoji: {len(emoji)} with pictures, atlas {atlas.width}x{atlas.height}")

    en_names, en_kw = parse_annotations("en")
    gem = {key(g["emoji"]): g for g in json.loads(fetch(GEMOJI, "gemoji.json"))}
    lines = []
    for e, group, test_name in emoji:
        k = key(e)
        name = en_names.get(k, test_name)
        kw = [w for w in en_kw.get(k, []) if w.lower() != name.lower()]
        g = gem.get(k, {})
        codes = g.get("aliases", [])
        kw += [t for t in g.get("tags", []) if t not in kw]
        lines.append("\t".join([e, group, tsv(name), tsv("|".join(kw)), "|".join(codes)]))
    entries = {"emoji": ("\n".join(lines) + "\n").encode()}

    raw = struct.pack("<HHH", ICON, ATLAS_COLS, rows) + atlas.tobytes()
    entries["atlas"] = raw

    langs = []
    search = [dict() for _ in emoji]  # folded field -> None, keeps order
    for code in cldr_codes():
        if code == "en":
            continue
        names, kw = parse_annotations(code)
        if "_" in code:  # script variant: fill the gaps from the base language
            pn, pk = parse_annotations(code.split("_")[0])
            names = {**pn, **names}
            kw = {**pk, **kw}
        found = [key(e) in names for e, _, _ in emoji]
        if sum(found) < len(emoji) * 0.9:
            continue  # too incomplete to be useful
        text = "".join(names.get(key(e), "") + "".join(kw.get(key(e), [])) for e, _, _ in emoji)
        chars = [c for c in text if not unicodedata.category(c).startswith("Z") or c == " "]
        bad = [c for c in chars if ord(c) not in covered]
        if not chars or len(bad) / len(chars) > 1 - COVERAGE:
            continue
        own = autonym(code)
        if any(ord(c) not in covered for c in own):
            continue
        if bad:
            print(f"  {code}: {len(bad)} chars the font cannot draw: {''.join(sorted(set(bad)))}")
        body = []
        for e, _, _ in emoji:
            n = names.get(key(e), "")
            body.append(tsv(n) + "\t" + tsv("|".join(w for w in kw.get(key(e), []) if w != n)))
        blob = ("\n".join(body) + "\n").encode()
        if "_" in code and entries.get(f"lang/{code.split('_')[0]}") == blob:
            continue  # sr_Cyrl is just sr
        entries[f"lang/{code}"] = blob
        langs.append(f"{code}\t{own}")
        for i, (e, _, _) in enumerate(emoji):
            for w in [names.get(key(e), "")] + kw.get(key(e), []):
                w = fold_text(tsv(w).strip(), folds)
                if w:
                    search[i][w] = None
    entries["langs"] = ("en\tEnglish\n" + "\n".join(langs) + "\n").encode()
    entries["search"] = "".join(
        "".join(w + "\n" for w in fields) + "\x1e" for fields in search).encode()
    print(f"languages: {len(langs) + 1}: en " + " ".join(l.split('\t')[0] for l in langs))

    write(entries)


def write(entries):
    names = list(entries)
    header = 12 + len(names) * 36
    blobs, table, off = [], b"", header
    for n in names:
        z = zlib.compress(entries[n], 9)
        table += struct.pack("<24sIII", n.encode(), off, len(z), len(entries[n]))
        blobs.append(z)
        off += len(z)
    OUT.parent.mkdir(exist_ok=True)
    OUT.write_bytes(b"EPMD" + struct.pack("<II", 1, len(names)) + table + b"".join(blobs))
    print(f"{OUT.relative_to(ROOT)}: {off / 1024 / 1024:.2f} MiB")
