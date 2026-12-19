# Install SHQIPE Apps 1.0.1

These external apps target Flipper Zero F7 running SHQIPE 1.0.1, API 88.27. Check your firmware in device information first. This package does not flash firmware. If the device reports missing imports or an API mismatch, stop and restore your previous apps.

1. Download `SHQIPE-Apps-1.0.1.zip` and its matching `.sha256` file from the [release](https://github.com/ardittirana/shqipe/releases/latest).
2. Keep the two downloads together. On Linux, run `sha256sum -c SHQIPE-Apps-1.0.1.zip.sha256`. On macOS, use `shasum -a 256 -c SHQIPE-Apps-1.0.1.zip.sha256`. On Windows, compare `Get-FileHash .\SHQIPE-Apps-1.0.1.zip` with the checksum. Stop if they differ.
3. Extract the ZIP on your computer. Back up your card and settings. Close the apps you plan to update. Use qFlipper’s file manager or power off before moving the microSD to a reader.
4. Merge the **contents of sd/** into the card root. Keep unrelated files, settings and favorites. Replace only the SHQIPE files you want to update. For Country alone, copy just `sd/apps/Settings/shqipe_country.fap` to `apps/Settings/`.
5. Safely eject the card if you used a reader. Open **Apps → Settings → Country** for region status, or **Apps → Main → Home** for the dashboard.

| Apps folder | What to look for |
|---|---|
| Main | Home, Guide, Quick Keys |
| Tools | Calendar, Device Check |
| Settings | Country |

## Refresh the Home index

Home uses an index of the apps on **your** card. If an app only appears in the native Apps browser, refresh that index. The package leaves your existing index intact.

With Python 3.10+ and a copy of the [source](https://github.com/ardittirana/shqipe), run this from the source directory. Use a mounted card or a local copy with the complete `apps/` folder.

```sh
python3 -m tools.catalog catalog "/path/to/card" --out build/catalog
```

Check the reported app count. Back up `apps_data/shqipe_home/catalog/`, then copy the generated `build/catalog/` files into it. For scripts, the device must also have its compatible JavaScript runner. No script is executed while indexing.

## Check and undo

Open Calendar directly from Apps, then from Home. Press Back to check the return path. Check Guide and your existing favorites. If needed, put back the individual files from your backup. Removing the Country app leaves a saved region in place. Use qFlipper for subsequent region updates.

[Country help](https://github.com/ardittirana/shqipe/blob/main/docs/COUNTRY.md) · [Controls](https://github.com/ardittirana/shqipe/blob/main/docs/CONTROLS.md)
