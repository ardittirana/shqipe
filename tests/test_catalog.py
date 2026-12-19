import struct
from pathlib import Path

from tools import catalog as cat
from tools.catalog import main


def fake_fap(name: str) -> bytes:
    """A minimal ELF32 with a .fapmeta section holding a V1 manifest."""
    meta = struct.pack("<IIIHHI", 0x52474448, 1, 0, 7, 2048, 1) + name.encode().ljust(32, b"\0") + b"\0" * 8
    shstr = b"\0.fapmeta\0.shstrtab\0"
    ehsize, shentsize = 52, 40
    meta_off = ehsize
    shstr_off = meta_off + len(meta)
    shoff = shstr_off + len(shstr)
    header = b"\x7fELF\x01\x01\x01" + b"\0" * 9
    header += struct.pack("<HHIIIIIHHHHHH", 1, 40, 1, 0, 0, shoff, 0, ehsize, 0, 0, shentsize, 3, 2)
    null = b"\0" * shentsize
    sec_meta = struct.pack("<IIIIIIIIII", 1, 1, 0, 0, meta_off, len(meta), 0, 0, 1, 0)
    sec_str = struct.pack("<IIIIIIIIII", 10, 3, 0, 0, shstr_off, len(shstr), 0, 0, 1, 0)
    return header + meta + shstr + null + sec_meta + sec_str


def put(root: Path, rel: str, data: bytes = b"x") -> Path:
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_bytes(data)
    return p


def test_read_fap_name(tmp_path):
    f = put(tmp_path, "a.fap", fake_fap("Spectrum Analyzer"))
    assert cat.read_fap_name(f) == "Spectrum Analyzer"
    assert cat.read_fap_name(put(tmp_path, "b.fap", b"not an elf")) == ""


def test_parse_fam_reads_without_running():
    text = '''
App(appid="spectrum", name="Spectrum Analyzer", apptype=FlipperAppType.EXTERNAL,
    fap_category="Sub-GHz", fap_description="See what is on the air")
App(appid="helper", apptype=FlipperAppType.PLUGIN, name=some_variable)
'''
    apps = {a.appid: a for a in cat.parse_fam(text)}
    assert apps["spectrum"].name == "Spectrum Analyzer"
    assert apps["spectrum"].description == "See what is on the air"
    assert apps["helper"].name == ""
    assert cat.parse_fam("App(appid=") == []


def test_clean_keeps_lines_parseable():
    assert cat.clean("Café | bar\nnext") == "Cafe bar next"
    assert len(cat.clean("x" * 500)) == 120


def test_folder_group_longest_match():
    assert cat.folder_group("GPIO") == "electronics"
    assert cat.folder_group("GPIO/ESP32") == "boards"
    assert cat.folder_group("GPIO/ESP32/Marauder") == "boards"
    assert cat.folder_group("GPIO/Sensors") == "electronics"
    assert cat.folder_group("GPIO/Radio") == "boards"
    assert cat.folder_group("Debug") == "tools"
    assert cat.folder_group("Extras") is None


def test_js_title(tmp_path):
    elite = put(tmp_path, "apps/Scripts/Elite/dash.js", b"// Elite Dashboard: battery at a glance.\nlet x = 1;\n")
    assert cat.js_title(elite) == ("Elite Dashboard", "battery at a glance.")
    ex = put(tmp_path, "apps/Scripts/Examples/gpio.js", b"// initialize pins\n")
    assert cat.js_title(ex) == ("JS Example: Gpio", "Example script from the JavaScript SDK")
    other = put(tmp_path, "apps/Scripts/my_tool.js", b"let a = 1;\n")
    assert cat.js_title(other) == ("My Tool (script)", "JavaScript app")


def make_trees(tmp_path):
    bundle, extras = tmp_path / "bundle", tmp_path / "extras"
    put(bundle, "apps/Sub-GHz/subghz.fap", fake_fap("Sub-GHz"))
    put(bundle, "apps/GPIO/ESP32/marauder.fap", fake_fap("[ESP32] WiFi Marauder"))
    put(bundle, "apps/GPIO/Sensors/thermo.fap", fake_fap("Thermometer"))
    put(bundle, "apps/Tools/Time/clock.fap", fake_fap("Clock"))
    put(bundle, "apps/Games/clock.fap", fake_fap("Clock"))
    put(bundle, "apps/Settings/about.fap", fake_fap("About"))
    put(bundle, "apps/Scripts/Examples/gpio.js", b"// init\n")
    put(extras, "apps/Extras/airmon.fap", fake_fap("[PMSx003] Airmon"))
    put(extras, "apps/Extras/odd.fap", fake_fap("Odd App"))
    return bundle, extras


def test_build_catalog_groups_and_coverage(tmp_path):
    bundle, extras = make_trees(tmp_path)
    meta = {"airmon": {"name": "Airmon", "description": "Air quality", "category": "GPIO"}}
    entries = cat.scan_trees([bundle, extras], {}, meta)
    catalog = cat.build_catalog(entries)
    assert cat.coverage_problems([bundle, extras], catalog) == []

    def names(key):
        return [line.split("|")[0] for line in catalog[key]]

    assert names("subghz") == ["Sub-GHz"]
    assert names("boards") == ["[ESP32] WiFi Marauder"]
    assert names("electronics") == ["Airmon", "Thermometer"]  # Extras placed by catalog category
    assert "Odd App" in names("tools")  # unknown category falls back to Tools, never hidden
    assert names("settings")[0] == "Home at power-on"
    assert sorted(n for n in names("all") if n.startswith("Clock")) == ["Clock (Games)", "Clock (Time)"]
    assert len(catalog["all"]) == 9
    js = [line for line in catalog["tools"] if line.startswith("JS Example")][0]
    assert js.split("|")[1:3] == [cat.JS_RUNNER, "/ext/apps/Scripts/Examples/gpio.js"]


def test_disambiguate_same_folder_uses_app_id():
    entries = [
        cat.Entry(name="ULCFKey", path="/ext/apps/NFC/ulcfkey.fap", appid="ulcfkey"),
        cat.Entry(name="ULCFKey", path="/ext/apps/NFC/ulcfkey_next.fap", appid="ulcfkey_next"),
        cat.Entry(name="Clock", path="/ext/apps/Main/dab_timer.fap", appid="dab_timer"),
        cat.Entry(name="clock", path="/ext/apps/Tools/Time/clockv1.fap", appid="clockv1"),
    ]
    cat.disambiguate(entries)
    assert [e.name for e in entries] == ["ULCFKey (ulcfkey)", "ULCFKey (ulcfkey_next)", "Clock (Main)", "clock (Time)"]


def test_home_app_not_listed(tmp_path):
    root = tmp_path / "t"
    put(root, "apps/Main/shqipe_home.fap", fake_fap("Home"))
    put(root, "apps/Main/js_app.fap", fake_fap("JS Runner"))
    entries = cat.scan_apps(root, {}, {})
    assert [e.appid for e in entries] == ["js_app"]
    assert cat.coverage_problems([root], cat.build_catalog(entries)) == []


def test_coverage_catches_missing(tmp_path):
    bundle, extras = make_trees(tmp_path)
    catalog = cat.build_catalog(cat.scan_trees([bundle], {}, {}))
    problems = cat.coverage_problems([bundle, extras], catalog)
    assert any("airmon.fap: listed 0 times" in p for p in problems)


def test_write_catalog_files(tmp_path):
    bundle, extras = make_trees(tmp_path)
    catalog = cat.build_catalog(cat.scan_trees([bundle, extras], {}, {}))
    out = tmp_path / "out"
    counts = cat.write_catalog(catalog, out)
    groups = (out / "groups.txt").read_text().splitlines()
    assert groups[0].startswith("#")
    assert [g.split("|")[0] for g in groups[1:]] == cat.GROUP_KEYS
    assert counts["settings"] == 1  # the autostart row is not an app
    assert counts["all"] == 9
    for key in cat.GROUP_KEYS:
        for line in (out / f"{key}.txt").read_text().splitlines():
            assert line.count("|") == 3 and line.isascii()


def test_cli_catalog(tmp_path, capsys):
    bundle, extras = make_trees(tmp_path)
    rc = main(["catalog", str(bundle), str(extras), "--out", str(tmp_path / "cat")])
    assert rc == 0
    assert "exactly once" in capsys.readouterr().out
    assert (tmp_path / "cat" / "all.txt").exists()


REPORT = (
    "ok\t/ext/apps/Sub-GHz/subghz.fap\tSub-GHz\n"
    f"ok\t{cat.JS_RUNNER} /ext/apps/Scripts/Examples/gpio.js\tJS Runner\n"
    "failed\t/ext/apps/Tools/Time/clock.fap\tclosed by itself right after opening\n"
    "crashed\t/ext/apps/Extras/odd.fap\tUSB connection lost (SerialException): the Flipper restarted\n"
    "stuck\t/ext/apps/Settings/about.fap\tAbout did not close with Back\n"
    "ok\t/ext/apps/Gone/not_in_the_tree.fap\tGone\n"
)


def test_tested_targets_keeps_only_ok_rows():
    assert cat.tested_targets(REPORT) == {
        "/ext/apps/Sub-GHz/subghz.fap", f"{cat.JS_RUNNER} /ext/apps/Scripts/Examples/gpio.js",
        "/ext/apps/Gone/not_in_the_tree.fap"}
    assert cat.tested_targets("") == set()
    assert cat.tested_targets("ok\n\nnot a report line\nOK\t/ext/apps/a.fap\tA\n") == set()
    # the last result for a target is the one that counts
    assert cat.tested_targets("ok\t/ext/apps/a.fap\tA\nfailed\t/ext/apps/a.fap\tno\n") == set()
    assert cat.tested_targets("failed\t/ext/apps/a.fap\tno\r\nok\t/ext/apps/a.fap\tA\r\n") == {"/ext/apps/a.fap"}


def test_tested_entry_gets_a_fifth_field_and_others_stay_at_four():
    app = cat.Entry(name="Clock", path="/ext/apps/Tools/clock.fap", description="Time")
    runner = cat.Entry(name="JS Runner", path=cat.JS_RUNNER)
    script = cat.Entry(name="Dash", path=cat.JS_RUNNER, args="/ext/apps/Scripts/dash.js", description="Glance")
    assert app.line() == "Clock|/ext/apps/Tools/clock.fap||Time"
    # a script is tested only when the script itself was launched, not just its runner
    assert cat.mark_tested([app, runner, script], {"/ext/apps/Tools/clock.fap", cat.JS_RUNNER}) == 2
    assert app.line() == "Clock|/ext/apps/Tools/clock.fap||Time|t"
    assert runner.line() == f"JS Runner|{cat.JS_RUNNER}|||t"
    assert script.line() == f"Dash|{cat.JS_RUNNER}|/ext/apps/Scripts/dash.js|Glance"
    assert cat.mark_tested([script], {f"{cat.JS_RUNNER} /ext/apps/Scripts/dash.js"}) == 1
    assert script.line() == f"Dash|{cat.JS_RUNNER}|/ext/apps/Scripts/dash.js|Glance|t"


def test_cli_catalog_tested_flag_changes_nothing_else(tmp_path, capsys):
    bundle, extras = make_trees(tmp_path)
    report = tmp_path / "launchtest.tsv"
    report.write_text(REPORT)
    plain, flagged = tmp_path / "plain", tmp_path / "flagged"
    assert main(["catalog", str(bundle), str(extras), "--out", str(plain)]) == 0
    assert main(["catalog", str(bundle), str(extras), "--out", str(flagged), "--tested", str(report)]) == 0
    assert "exactly once" in capsys.readouterr().out

    ok_keys = {"/ext/apps/Sub-GHz/subghz.fap", "/ext/apps/Scripts/Examples/gpio.js"}
    assert sorted(p.name for p in plain.iterdir()) == sorted(p.name for p in flagged.iterdir())
    assert (flagged / "groups.txt").read_bytes() == (plain / "groups.txt").read_bytes()
    seen = {key: 0 for key in cat.GROUP_KEYS}
    for key in cat.GROUP_KEYS:
        before = (plain / f"{key}.txt").read_text().splitlines()
        after = (flagged / f"{key}.txt").read_text().splitlines()
        assert len(before) == len(after)
        for old, new in zip(before, after):
            _name, path, args, _desc = old.split("|")
            if (args or path) in ok_keys:
                assert new == old + "|t"
                seen[key] += 1
            else:
                assert new == old and new.count("|") == 3      # exactly four fields, no bar added
    assert (seen["all"], seen["subghz"], seen["tools"]) == (2, 1, 1)
    assert sum(seen.values()) == 4


def test_malformed_elf(tmp_path):
    assert not cat.read_fap_name(put(tmp_path, "truncated.fap", b"\x7fELF"))
    assert not cat.read_fap_name(put(tmp_path, "bad.fap", fake_fap("Test")[:-15]))


def test_duplicate_roots_keep_old_index(tmp_path):
    bundle, extras = make_trees(tmp_path)
    index = put(tmp_path, "cat/all.txt", b"old")
    assert main(["catalog", str(bundle), str(bundle), "--out", str(index.parent)]) == 1
    assert index.read_bytes() == b"old"
