# Unnamed GDPS — Android launcher

The Android launcher for Unnamed GDPS. Pick a Geometry Dash version, install it and press **PLAY**.
The game runs **inside the launcher**, so nothing else has to be installed and each version keeps its own saves.

It reads the same `manifest.json` as the Windows and iOS launchers:
`https://unnamedgdps.cc.cd/launcher/manifest.json`

## Adding an Android build to the manifest

Add an `android` list to a game (newest build first). `url` may be absolute or relative to `manifest.json`:

```json
{
  "id": "2.2",
  "name": "Geometry Dash 2.2",
  "android": [
    {
      "version": "1.0",
      "date": "2026-12-05",
      "url": "files/2.2-1.0.apk",
      "sha256": "…",
      "size": 123456789,
      "notes": "First Android release"
    }
  ]
}
```

`url` can point to a normal `.apk` or to a split-APK bundle (`.apks`, `.xapk` or `.zip` holding `base.apk` and a `split_config.<abi>.apk`).
The build must contain libraries for the player's device (`arm64-v8a` for almost all phones, `armeabi-v7a` for old ones).
Versions with no `android` builds are hidden on Android.

## Geode

Add `androidGeode` to a game and players get a **Launch with Geode** checkbox above PLAY:

```json
"androidGeode": {
  "version": "v6.1.0",
  "gd": "2.2091",
  "android64": { "url": "files/geode-v6.1.0-android64.zip", "sha256": "…" },
  "android32": { "url": "files/geode-v6.1.0-android32.zip", "sha256": "…" }
}
```

The zips from Geode's releases work as they are (a bare `.so` works too). Geode is downloaded on the first PLAY with the box ticked,
and again whenever `version` changes, so bumping it updates everyone. Mods live in each version's own save folder.

## Launcher updates

```json
"androidLauncher": {
  "version": "1.0.1",
  "apk": "https://github.com/tdort/UnnamedGDPS-Android/releases/latest/download/UnnamedGDPS.apk",
  "sha256": "",
  "notes": "Bug fixes",
  "mandatory": false
}
```

When `version` is newer than the installed launcher, players get an **Update** banner that downloads the APK and installs it over the old one (saves are kept).
With `"mandatory": true` the update starts as soon as the launcher opens.

Announcements (`announcements`) and `news` work exactly like on iOS.

## Releasing

1. Raise `versionCode` and `versionName` in `app/build.gradle.kts`.
2. Push to `main`. GitHub Actions builds `UnnamedGDPS.apk` and publishes release `v<versionName>`.
3. Put the new version in `androidLauncher` in `manifest.json`.

Releases need two repository secrets (Settings → Secrets and variables → Actions) so every build is signed with the same key:

| Secret | Value |
| --- | --- |
| `GDPS_KEYSTORE_BASE64` | the release keystore, base64 encoded |
| `GDPS_KEYSTORE_PASSWORD` | its password |

Keep a backup of the keystore. If it's lost, players have to uninstall the launcher before installing a new one.

## Building locally

Android Studio (or `./gradlew app:assembleDebug`) with JDK 21 and NDK 30.

## Credits

Based on the [Geode Android launcher](https://github.com/geode-sdk/android-launcher) (Boost Software License 1.0, see `LICENSE.txt`).
Geometry Dash is made by RobTop Games; players need to own the game.
