"""Compile the device code with tiny host adapters for the SDK calls."""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
APPS = ROOT / "applications_user"
HOST = ROOT / "tests/host"


def compile_and_run(out, *args):
    subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", *args, "-o", out], check=True)
    subprocess.run([out], check=True)


def test_date_math(tmp_path):
    app = APPS / "shqipe_calendar"
    compile_and_run(tmp_path/"calendar", "-DSHQIPE_CALENDAR_HOST_TEST", app/"tests_host.c", app/"cal_date.c")


def test_launch(tmp_path):
    home = APPS / "shqipe_home"
    for stub in ("furi_hal.h", "gui/gui.h", "gui/icon_animation.h", "input/input.h"):
        (tmp_path / stub).parent.mkdir(exist_ok=True)
        (tmp_path / stub).touch()
    tiles = re.findall(r'\{"([^"]+)", "([^"]+)", &(\w+)\}', (home/"catalog.c").read_text())
    assert len(tiles) == 12
    with (tmp_path / "test_tiles.h").open("w") as h:
        print("const Tile tiles[TILE_COUNT] = {", file=h)
        for key, title, icon in tiles:
            frames, rate = (1, 0) if icon.startswith("I_") else (2, 4)
            print(f'{{"{key}", "{title}", &(const Icon){{{frames},{rate}}}}},', file=h)
        print("};", file=h)
    compile_and_run(tmp_path/"launch", "-I", tmp_path, "-I", home, "-I", HOST,
                    "-include", HOST/"mock_home.h", HOST/"launch_test.c", home/"launch.c")
