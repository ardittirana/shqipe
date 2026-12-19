<p align="center">
  <img src="docs/banner.png" width="100%" alt="SHQIPE double-headed eagle, the twelve-tile Home dashboard and the Flipper desktop">
</p>

<h1 align="center">SHQIPE</h1>
<p align="center"><strong>Six apps for Flipper Zero, built around a 128 × 64 screen.</strong><br>
Find a tool, open a saved file, and come back to the row you left.</p>
<p align="center">
  <a href="https://github.com/ardittirana/shqipe/releases/latest"><strong>Download apps</strong></a> ·
  <a href="docs/INSTALL.md">Install</a> ·
  <a href="docs/COUNTRY.md">Country setup</a> ·
  <a href="docs/CONTROLS.md">Controls</a> ·
  <a href="CONTRIBUTING.md">Build &amp; test</a>
</p>

**For Flipper Zero F7 running SHQIPE 1.0.1 with API 88.27.** The app bundle contains six external apps and their text resources. It leaves the installed firmware in place. Other firmware builds may lack the launcher APIs these apps use.

### Start with Home

Open **Apps → Main → Home**. Hold **OK** to find an app by its first letter. Hold **OK** on a result to pin it. When you exit a tool, Home takes you back to the same list.

| Home | Find | My Things |
|:---:|:---:|:---:|
| ![Home tiles](docs/screens/home.png) | ![Jump by letter](docs/screens/find.png) | ![Saved files](docs/screens/my-things.png) |
| Browse twelve tiles | Jump with Left or Right | Open saved files in their app |

### Set up your country

Open **Apps → Settings → Country**. If the device already has a region, you’ll see its name. Otherwise, pick the first letter of your **current location**, choose the full name and press **Right** to apply and restart. For example, choose **K → Kosovo** or **A → Albania**.

The picker uses 131 country and territory entries from [Flipper’s region catalog](https://update.flipperzero.one/regions/api/v0/bundle). It only fills a missing profile. [See how it works](docs/COUNTRY.md) for travel, unsupported locations and troubleshooting.

### Keep the tools you use close

| Quick Keys | Device Check | Calendar |
|:---:|:---:|:---:|
| ![Quick Keys](docs/screens/quick-keys.png) | ![Device Check](docs/screens/device-check.png) | ![Calendar](docs/screens/calendar.png) |
| Four pages of five shortcuts | Check buttons, display and storage | Browse dates and national days |

**Guide** keeps the instructions on your Flipper and remembers your reading position. The calendar includes national days for Albania and Kosovo. Screen illustrations show the SHQIPE interface with example data.

### What’s in the repository

- [Application sources](applications_user/) include the six FAP manifests, C code and icons.
- [Card resources](sd/apps_data/) contain the Guide and Home tips.
- [Catalog builder](tools/catalog.py) indexes the apps already on your card. See [installation](docs/INSTALL.md#refresh-the-home-index).
- [Tests](tests/) cover launch requests, date calculations, catalog generation and country profiles.

Read the [release notes](CHANGELOG.md) for the scope of each build. Please [report reproducible problems](https://github.com/ardittirana/shqipe/issues/new/choose) without posting personal files or device identifiers.

---

Created by [@ardittirana](https://github.com/ardittirana) · Albania & Kosovo · [GNU GPL v3](LICENSE)

SHQIPE is an independent application project for Flipper Zero. Flipper Zero is a trademark of Flipper Devices Inc.
