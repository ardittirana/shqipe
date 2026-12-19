# Build and test

Use Python 3.10 or later and a C compiler for the portable checks. A compatible F7 firmware checkout is needed to compile the device apps. Keep device backups, generated catalogs and binaries outside the source tree.

## Portable checks

```sh
python3 -m venv .venv
.venv/bin/python -m pip install 'pytest>=8,<10'
.venv/bin/python -m pytest -q
```

These tests compile Calendar and Home logic on the host. SDK adapters capture launch requests and supply test icons. Other tests check catalog coverage, malformed app metadata and generated region data.

## Device builds

Use a clean SHQIPE 1.0.1 development tree with FBT and firmware API 88.27. The loader must support deferred launches. Set `FW` to its absolute path. The copy step stops if an app already exists with different sources.

```sh
export FW=/absolute/path/to/firmware
set -e
for app in applications_user/shqipe_*; do
  if test -d "$FW/$app"; then
    diff -qr "$app" "$FW/$app"
  else
    cp -R "$app" "$FW/applications_user/"
  fi
done
(cd "$FW" && ./fbt fap_shqipe_home fap_shqipe_keys fap_shqipe_guide \
  fap_shqipe_calendar fap_shqipe_check fap_shqipe_country)
python3 -m tools.bundle "$FW/build/f7-firmware-C/.extapps"
```

For another FBT configuration, use the directory containing the six compiled FAPs. The packer checks target and API metadata, then reads back the archive and writes its checksum into `dist/`.

## Country data

Compare updates with [Flipper's published bundle](https://update.flipperzero.one/regions/api/v0/bundle). Retain only the `bands` and `countries` fields of the success object. Review the country names and every changed mapping. Regenerate the header with `python3 -m tools.regions` and run the test suite. Do not commit the requester's location.

## Before opening a pull request

Describe a reproducible problem and the expected outcome. Include the firmware version and the checks you ran. For a UI change include a screenshot with personal details removed. Test both direct launch and launch from Home. Check Back, missing storage and the cancel path. For Country, verify an already provisioned device keeps its settings. Keep radio tests separate from navigation tests.
