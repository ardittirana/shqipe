"""Pack only SHQIPE's six apps and the two public text resources for a compatible F7."""
import argparse
import hashlib
from pathlib import Path
import struct
import zipfile

ROOT = Path(__file__).resolve().parents[1]
APPS = {"Main": ("home", "keys", "guide"), "Tools": ("calendar", "check"), "Settings": ("country",)}


def app_info(data):
    if data[:6] != b"\x7fELF\x01\x01" or struct.unpack_from("<H", data, 18)[0] != 40:
        raise ValueError("Expected an ARM ELF32 application")
    offset = struct.unpack_from("<I", data, 32)[0]
    size, count, string_index = struct.unpack_from("<HHH", data, 46)
    strings = struct.unpack_from("<I", data, offset + size * string_index + 16)[0]
    for i in range(count):
        section = offset + size*i
        name = strings + struct.unpack_from("<I", data, section)[0]
        if data[name:name+9] == b".fapmeta\0":
            meta = struct.unpack_from("<I", data, section+16)[0]
            magic, version, minor, major, target, stack = struct.unpack_from("<IIHHHH", data, meta)
            if (magic, version, major, target) == (0x52474448, 1, 88, 7) and minor <= 27 and stack:
                return data[meta+20:meta+52].split(b"\0")[0].decode()
    raise ValueError("Expected a Flipper F7 application compatible with API 88.27")


def bundle(binaries, output):
    files = {}
    for category, names in APPS.items():
        for name in names:
            filename = f"shqipe_{name}.fap"
            data = (binaries/filename).read_bytes()
            if not app_info(data):
                raise ValueError(filename)
            files[f"sd/apps/{category}/{filename}"] = data
    for name in ("shqipe_home/tips.txt", "shqipe_guide/pages.txt"):
        rel = f"sd/apps_data/{name}"
        files[rel] = (ROOT/rel).read_bytes()
    for doc in ("LICENSE", "docs/INSTALL.md"):
        files[Path(doc).name] = (ROOT/doc).read_bytes()
    files["SHA256SUMS"] = "".join(
        f"{hashlib.sha256(data).hexdigest()}  {path}\n" for path, data in files.items()).encode()
    output.parent.mkdir(exist_ok=True, parents=True)
    with zipfile.ZipFile(output, "w") as archive:
        for path, data in files.items():
            archive.writestr(zipfile.ZipInfo(path), data, zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(output) as archive:
        if archive.testzip() or any(archive.read(k) != v for k, v in files.items()):
            raise ValueError("Archive verification failed")
    digest = hashlib.sha256(output.read_bytes()).hexdigest()
    output.with_suffix(".zip.sha256").write_text(f"{digest}  {output.name}\n")
    print(output.name, digest)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binaries", type=Path)
    parser.add_argument("--out", type=Path, default=ROOT/"dist/SHQIPE-Apps-1.0.1.zip")
    args = parser.parse_args()
    bundle(args.binaries, args.out)
