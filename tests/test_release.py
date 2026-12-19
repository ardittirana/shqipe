from pathlib import Path
import re
from tools import bundle, catalog

ROOT = Path(__file__).resolve().parents[1]


def test_document_links():
    for path in ROOT.rglob("*.md"):
        rel = path.relative_to(ROOT)
        if any(part.startswith(".") for part in rel.parts):
            continue
        for url in re.findall(r'\]\(([^)]+)\)|src="([^"]+)"', path.read_text()):
            target = (url[0] or url[1]).split("#", 1)[0]
            if target and "://" not in target:
                assert (path.parent/target).exists(), (rel, target)


def test_manifests_match_release():
    expected = {"shqipe_" + name: folder for folder, names in bundle.APPS.items() for name in names}
    manifests = catalog.fam_index(ROOT)
    assert set(manifests) == set(expected)
    for appid, category in expected.items():
        assert manifests[appid].category == category
        assert (ROOT/"applications_user"/appid/"application.fam").is_file()


def test_guide_and_tips():
    root = ROOT/"sd/apps_data"
    guide = (root/"shqipe_guide/pages.txt").read_text(encoding="ascii")
    chapters = [line[2:] for line in guide.splitlines() if line.startswith("# ")]
    assert 1 <= len(chapters) <= 64
    assert all(0 < len(title) < 32 for title in chapters)
    assert len(set(chapters)) == len(chapters)
    assert "Country setup" in chapters
    assert (root/"shqipe_home/tips.txt").read_text(encoding="ascii").strip()
