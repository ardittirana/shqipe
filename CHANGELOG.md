# Release notes

## 1.0.1 · December 19, 2026

First standalone SHQIPE Apps release for F7, API 88.27.

- **Country** adds a two-step location picker and confirms the selection before restart. A configured device shows its current region.
- **Home** handles static icons, missing files and unavailable cards. Returning from a saved item restores the list position.
- **Quick Keys** keeps the selected shortcut page when returning from another app.
- **Guide** and **Device Check** report file errors. Calendar includes date tests through 2099.
- The package contains only the six SHQIPE apps and their public resources. Nested launch ordering also depends on the system loader in SHQIPE firmware 1.0.1.

The firmware was installed on an F7 device. File names and sizes were checked separately from launch behavior. The new Country interface passed build and profile checks. Its on-device button flow and live RF transmission have not been tested.
