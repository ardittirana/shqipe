import json
from tools import regions
import pytest


def test_snapshot_and_header_match():
    assert regions.HEADER.read_text() == regions.generate()
    names = json.loads((regions.ROOT/"data/countries.json").read_text())
    assert len(names) == len(set(names.values())) == 131
    assert names["AL"] == "Albania" and names["XK"] == "Kosovo"


def test_balkan_profiles_use_vendor_mapping():
    snapshot = json.loads((regions.ROOT/"data/regions.json").read_text())
    for code in ("XK", "AL"):
        assert snapshot["countries"][code] == ["F_EU_433", "F_EU_868"]
        payload = regions.encode(code, [snapshot["bands"][key] for key in snapshot["countries"][code]])
        assert payload[:4] == b"\x0a\x02" + code.encode()
        assert len(payload) == 40


def test_protobuf_signed_power_and_validation():
    assert regions.varint(-6) == bytes.fromhex("fa ff ff ff ff ff ff ff ff 01")
    with pytest.raises(ValueError):
        regions.encode("--", [])
    with pytest.raises(ValueError):
        regions.encode("AL", [{"start": 10, "end": 1, "max_power": 0, "duty_cycle": 0}])
