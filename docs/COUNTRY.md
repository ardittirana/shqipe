# Country setup

**Apps → Settings → Country** checks whether the Flipper already has a Sub-GHz region. Open it from the native Apps menu even if Home has an older index.

| Screen | What to do |
|---|---|
| A region is already set | Leave it in place. After travel, use the official region update process for your current location. |
| Country first letter | Select the initial of the place where you are physically using the Flipper. The number in parentheses counts entries. |
| Where are you now? | Choose the full country or territory name. Back returns to the initials. |
| Use this location? | Check the name. Press Right to save and restart, or Back to cancel. |
| Setup stopped | Check your microSD. If an existing region file is unreadable, use qFlipper to repair it. |

After restart, open Country again to verify the displayed location. The app sends no radio signal. A configured region alone does not establish that a particular remote, protocol or accessory supports sending.

If your country is absent or you are unsure, exit with Back. Follow [Flipper’s official region instructions](https://docs.flipper.net/zero/sub-ghz/frequencies). Updating firmware through an official client can change custom firmware. Back up first.

## How the picker works

The app works offline. The [country names](../data/countries.json) map to 131 explicit entries in the [profile snapshot](../data/regions.json) from [Flipper Devices](https://update.flipperzero.one/regions/api/v0/bundle), retrieved December 18, 2026. The snapshot excludes the requesting computer’s location and the fallback profile. Each country keeps the vendor’s band, power and duty-cycle fields.

The picker checks the active profile and existing file before writing. It writes a new temporary file, compares the saved bytes, then uses a rename that refuses to overwrite an existing destination. It leaves device-wide range settings unchanged. A missing profile can be provisioned once. Use the official client for subsequent changes. Check local rules before use.
