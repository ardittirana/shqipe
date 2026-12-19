"""SHQIPE Home catalog: app names, descriptions, groups and launch targets.

Sources of truth, in order:
  1. the source tree's application.fam files (parsed with ast, never executed)
  2. the official catalog metadata saved in data/catalog-meta.json
  3. the name inside each .fap's .fapmeta section
The catalog is written as plain text files that the Home app reads line by line:
  groups.txt   key|count
  <key>.txt    name|path|args|description   (sorted by name)
               name|path|args|description|t for an app whose launch test passed (--tested)
"""
from __future__ import annotations

import ast
import json
import re
import struct
import unicodedata
from dataclasses import dataclass, field
from pathlib import Path

DATA = Path(__file__).resolve().parent.parent / "data"

# Home tiles that come from the catalog (Favorites is built on the device).
GROUPS = [
    ("remotes", "Remotes"),
    ("subghz", "Sub-GHz"),
    ("nfc", "NFC"),
    ("rfid", "RFID & iButton"),
    ("usbbt", "USB & Bluetooth"),
    ("electronics", "Electronics"),
    ("boards", "Boards & Radios"),
    ("tools", "Tools"),
    ("games", "Games & Media"),
    ("settings", "Settings"),
    ("all", "All Apps"),
]
GROUP_KEYS = [k for k, _ in GROUPS]

# Folder (relative to apps/) -> group. Longest match wins.
FOLDER_GROUP = {
    "Infrared": "remotes",
    "Sub-GHz": "subghz",
    "NFC": "nfc",
    "RFID": "rfid",
    "iButton": "rfid",
    "USB": "usbbt",
    "Bluetooth": "usbbt",
    "GPIO": "electronics",
    "GPIO/ESP32": "boards",
    "GPIO/ESP8266": "boards",
    "GPIO/NRF24": "boards",
    "GPIO/GPS": "boards",
    "GPIO/Radio": "boards",
    "GPIO/Games": "games",
    "GPIO/VGM": "games",
    "GPIO/MALVEKE": "games",
    "Games": "games",
    "Media": "games",
    "Tools": "tools",
    "Main": "tools",
    "Debug": "tools",  # Hardware self-tests
    "Scripts": "tools",
    "Settings": "settings",
}

# Official catalog category -> group, for apps outside the folders above (Extras).
CATEGORY_GROUP = {
    "Infrared": "remotes",
    "Sub-GHz": "subghz",
    "NFC": "nfc",
    "RFID": "rfid",
    "iButton": "rfid",
    "USB": "usbbt",
    "Bluetooth": "usbbt",
    "GPIO": "electronics",
    "Games": "games",
    "Media": "games",
    "Tools": "tools",
}

# Apps that never appear in the catalog (Home itself).
NOT_LISTED = {"shqipe_home"}

AUTOSTART_ROW = ("Home at power-on", "@autostart", "", "Open this Home screen at power-on and after unlocking")


@dataclass
class FamApp:
    appid: str
    name: str = ""
    description: str = ""
    category: str = ""


@dataclass
class Entry:
    name: str
    path: str  # path on the Flipper, /ext/...
    args: str = ""
    description: str = ""
    group: str = "tools"
    appid: str = ""
    extra_groups: list[str] = field(default_factory=list)
    tested: bool = False  # its launch test passed: the line gets a fifth field, t

    def line(self) -> str:
        fields = [clean(self.name, 39), self.path, self.args, clean(self.description)]
        return "|".join(fields + ["t"] if self.tested else fields)


def clean(text: str, limit: int = 120) -> str:
    """ASCII only (the Flipper fonts are ASCII), no field separators, one line."""
    text = unicodedata.normalize("NFKD", text or "").encode("ascii", "ignore").decode()
    text = re.sub(r"[|\r\n\t]+", " ", text)
    text = re.sub(r"\s{2,}", " ", text).strip()
    return text[:limit]


# ------------------------------------------------------------------ .fap manifest

def read_fap_name(path: Path) -> str:
    """The app name stored in the .fapmeta section of a .fap (ELF32 LE)."""
    data = path.read_bytes()
    if len(data) < 52 or data[:6] != b"\x7fELF\x01\x01":
        return ""
    shoff = struct.unpack_from("<I", data, 0x20)[0]
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x2E)
    if not shoff or shstrndx >= shnum or shentsize < 40 or shoff + shnum * shentsize > len(data):
        return ""
    str_off = struct.unpack_from("<I", data, shoff + shstrndx * shentsize + 16)[0]
    for i in range(shnum):
        base = shoff + i * shentsize
        name_off = struct.unpack_from("<I", data, base)[0]
        end = data.find(b"\0", str_off + name_off)
        if end < 0:
            continue
        if data[str_off + name_off:end] == b".fapmeta":
            off, size = struct.unpack_from("<II", data, base + 16)
            if size < 52 or off + size > len(data):
                return ""
            raw = data[off + 20:off + 52]
            return raw.split(b"\0", 1)[0].decode("utf-8", "ignore")
    return ""


# ------------------------------------------------------------------ application.fam

def _const(node):
    try:
        return ast.literal_eval(node)
    except (ValueError, SyntaxError, TypeError):
        return None


def parse_fam(text: str) -> list[FamApp]:
    """App(...) calls in a manifest, read without executing it."""
    try:
        tree = ast.parse(text)
    except SyntaxError:
        return []
    apps = []
    for node in ast.walk(tree):
        if isinstance(node, ast.Call) and getattr(node.func, "id", "") == "App":
            kw = {k.arg: _const(k.value) for k in node.keywords if k.arg}
            appid = kw.get("appid")
            if isinstance(appid, str):
                apps.append(FamApp(
                    appid=appid,
                    name=kw.get("name") if isinstance(kw.get("name"), str) else "",
                    description=kw.get("fap_description") if isinstance(kw.get("fap_description"), str) else "",
                    category=kw.get("fap_category") if isinstance(kw.get("fap_category"), str) else "",
                ))
    return apps


def fam_index(src: Path) -> dict[str, FamApp]:
    index: dict[str, FamApp] = {}
    for fam in sorted(src.glob("applications*/**/application.fam")):
        for app in parse_fam(fam.read_text(errors="ignore")):
            index.setdefault(app.appid, app)
    return index


def catalog_meta() -> dict[str, dict]:
    path = DATA / "catalog-meta.json"
    return json.loads(path.read_text()) if path.exists() else {}


def fallback_descriptions() -> dict[str, str]:
    """Short descriptions for apps that ship without one (data/descriptions.json)."""
    path = DATA / "descriptions.json"
    if not path.exists():
        return {}
    return {k: v for k, v in json.loads(path.read_text()).items() if not k.startswith("_")}


# ------------------------------------------------------------------ grouping

def folder_group(rel_folder: str) -> str | None:
    best = None
    for folder, group in FOLDER_GROUP.items():
        if rel_folder == folder or rel_folder.startswith(folder + "/"):
            if best is None or len(folder) > len(best[0]):
                best = (folder, group)
    return best[1] if best else None


def pretty_id(appid: str) -> str:
    words = re.split(r"[_\-\s]+", appid)
    return " ".join(w.upper() if len(w) <= 3 and w.isalpha() and w.lower() in {"nfc", "ir", "usb", "gps", "esp", "uart", "spi", "i2c", "can", "ble", "rf", "led", "js", "fm", "pc", "wifi"} else w.capitalize() for w in words if w)


def scan_apps(root: Path, fams: dict[str, FamApp], meta: dict[str, dict],
              fallback: dict[str, str] | None = None) -> list[Entry]:
    """Every .fap and .js under root/apps, as catalog entries with /ext paths."""
    fallback = fallback_descriptions() if fallback is None else fallback
    entries = []
    apps_dir = root / "apps"
    for fap in sorted(apps_dir.rglob("*.fap")):
        rel = fap.relative_to(root).as_posix()
        folder = fap.parent.relative_to(apps_dir).as_posix()
        appid = fap.stem
        if appid in NOT_LISTED:
            continue
        fam = fams.get(appid)
        m = meta.get(appid, {})
        name = (fam.name if fam and fam.name else "") or m.get("name") or read_fap_name(fap) or pretty_id(appid)
        desc = (fam.description if fam and fam.description else "") or m.get("description", "") \
            or fallback.get(appid, "")
        group = folder_group(folder)
        if group is None:  # Extras and anything new: use the catalog category
            group = CATEGORY_GROUP.get(m.get("category", ""), "tools")
        entries.append(Entry(name=name, path="/ext/" + rel, description=desc, group=group, appid=appid))
    for js in sorted(apps_dir.rglob("*.js")):
        rel = js.relative_to(root).as_posix()
        name, desc = js_title(js)
        entries.append(Entry(name=name, path=JS_RUNNER, args="/ext/" + rel, description=desc, group="tools", appid=js.stem))
    return entries


JS_RUNNER = "/ext/apps/Main/js_app.fap"
_JS_HEADER = re.compile(r"^//\s*([A-Z][A-Za-z0-9 &'+-]{2,30}):\s+(.+)$")


def js_title(js: Path) -> tuple[str, str]:
    """Name and description of a script: from a '// Name: what it does' first line,
    otherwise from the file name."""
    first = ""
    try:
        first = next((l.strip() for l in js.read_text(errors="ignore").splitlines() if l.strip()), "")
    except OSError:
        pass
    m = _JS_HEADER.match(first)
    if m:
        return m.group(1).strip(), m.group(2).strip()
    if js.parent.name == "Examples":
        return f"JS Example: {pretty_id(js.stem)}", "Example script from the JavaScript SDK"
    return f"{pretty_id(js.stem)} (script)", "JavaScript app"


def tested_targets(report: str) -> set[str]:
    """Targets ('path' or 'path args') whose last row in an `fz launchtest --report` file is ok."""
    status: dict[str, str] = {}
    for line in report.splitlines():
        parts = line.split("\t")
        if len(parts) >= 2 and parts[1]:
            status[parts[1]] = parts[0]
    return {target for target, s in status.items() if s == "ok"}


def mark_tested(entries: list[Entry], targets: set[str]) -> int:
    """Flag the entries the launch test opened and closed cleanly. Returns how many."""
    n = 0
    for e in entries:
        if e.path + (f" {e.args}" if e.args else "") in targets:
            e.tested = True
            n += 1
    return n


def disambiguate(entries: list[Entry]) -> None:
    """Give apps with the same display name a suffix from their folder."""
    by_name: dict[str, list[Entry]] = {}
    for e in entries:
        by_name.setdefault(e.name.lower(), []).append(e)
    for same in by_name.values():
        if len(same) < 2:
            continue
        folders = [(e.args or e.path).split("/")[-2] for e in same]
        # the folder tells them apart only when every one sits in a different folder
        use_folder = len(set(folders)) == len(same) and "apps" not in folders
        for e, folder in zip(same, folders):
            e.name = f"{e.name} ({folder if use_folder else e.appid})"


def build_catalog(entries: list[Entry]) -> dict[str, list[str]]:
    """Group files: key -> lines (sorted by name). 'all' holds everything."""
    disambiguate(entries)
    out: dict[str, list[str]] = {k: [] for k in GROUP_KEYS}
    for e in sorted(entries, key=lambda x: x.name.lower()):
        out[e.group].append(e.line())
        out["all"].append(e.line())
    out["settings"].insert(0, "|".join(AUTOSTART_ROW))
    return out


def write_catalog(catalog: dict[str, list[str]], out_dir: Path) -> dict[str, int]:
    out_dir.mkdir(parents=True, exist_ok=True)
    counts = {}
    for key, lines in catalog.items():
        (out_dir / f"{key}.txt").write_text("".join(line + "\n" for line in lines), newline="\n")
        counts[key] = sum(1 for line in lines if "|@" not in line)
    header = "# SHQIPE Home catalog: key|apps\n"
    (out_dir / "groups.txt").write_text(header + "".join(f"{k}|{counts[k]}\n" for k in GROUP_KEYS), newline="\n")
    return counts


def scan_trees(roots: list[Path], fams: dict[str, FamApp], meta: dict[str, dict]) -> list[Entry]:
    """Apps from several trees that all end up under /ext (bundle, Extras, scripts)."""
    entries: list[Entry] = []
    for root in roots:
        entries.extend(scan_apps(root, fams, meta))
    return entries


def coverage_problems(roots: list[Path], catalog: dict[str, list[str]]) -> list[str]:
    """Each .fap and .js under every root's apps/ must appear exactly once in 'all'."""
    seen: dict[str, int] = {}
    for line in catalog["all"]:
        _name, path, args, _desc = line.split("|", 3)
        key = args or path
        seen[key] = seen.get(key, 0) + 1
    problems = []
    files: dict[str, Path] = {}
    for root in roots:
        for f in (root / "apps").rglob("*"):
            if f.suffix in (".fap", ".js") and f.is_file() and f.stem not in NOT_LISTED:
                key = "/ext/" + f.relative_to(root).as_posix()
                if key in files:
                    problems.append(f"{key}: present in two trees")
                files[key] = f
    for key in files:
        n = seen.get(key, 0)
        if n != 1:
            problems.append(f"{key}: listed {n} times")
    if len(catalog["all"]) != len(files):
        problems.append(f"catalog has {len(catalog['all'])} rows for {len(files)} files")
    return problems


def main(argv=None):
    """Build the index in a staging folder before copying it to the device."""
    import argparse
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("command", choices=["catalog"])
    parser.add_argument("trees", nargs="+", type=Path, help="directories containing apps/")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--src", type=Path, help="optional firmware tree with app manifests")
    parser.add_argument("--tested", type=Path, help="optional matching launch report")
    args = parser.parse_args(argv)
    if any(not (root / "apps").is_dir() for root in args.trees):
        parser.error("Each input must contain an apps/ directory.")
    fams = fam_index(args.src) if args.src else {}
    entries = scan_trees(args.trees, fams, catalog_meta())
    if not entries:
        parser.error("No launch targets found. Keeping the current catalog.")
    for entry in entries:
        for path in (entry.path, entry.args):
            if len(path.encode()) >= 128 or any(c in path for c in "|\r\n"):
                parser.error(f"Cannot represent this path in Home: {path!r}")
    if args.tested:
        mark_tested(entries, tested_targets(args.tested.read_text()))
    catalog = build_catalog(entries)
    problems = coverage_problems(args.trees, catalog)
    if problems:
        print("\n".join(problems))
        return 1
    counts = write_catalog(catalog, args.out)
    print(f"Catalog ready. Each of {counts['all']} launch targets appears exactly once.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
