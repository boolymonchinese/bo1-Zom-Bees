# Android port: troubleshooting

See [ANDROID_PORT_STATUS.md](ANDROID_PORT_STATUS.md) first: **the game cannot be played yet.**

## Getting the test APK

Download `zombees-port-debug.apk` from the
[`ci-reports` branch](https://github.com/boolymonchinese/bo1-Zom-Bees/raw/ci-reports/zombees-port-debug.apk).

| Problem | What to do |
|---|---|
| "App not installed" | Uninstall the old copy, then install again (the signing key may have changed). |
| "The engine is not linked" after Start game | Expected. See the status page. |

## Game folder

Pick the folder that directly contains `zone` and `main`.

| Problem | What to do |
|---|---|
| Android will not let you select the folder | Android blocks the storage root and `Download` itself. Use a subfolder, such as `Download/BlackOps`. |
| `WRONG_FOLDER` | Follow the message: go up or down one level. |
| `INCOMPLETE` | Copy the missing files named in the report again. |
| "Could not read the folder" | Choose the folder again. |

## Sending a report

Open **Diagnostics and logs**, run a check, then tap **Share report**:

- **Check 64-bit memory**: needed next. The important line starts with `LOW MEMORY RESULT`.
- **Check GPU and Vulkan**: shows what the phone's graphics driver supports.
- **Check my game files**: reads a few fastfile headers.
- **Show log**: recent messages and the last Java crash. Native crashes are not captured here; use
  Android's bug report (Developer options) for those.

## Running the host tests in Termux (optional)

GitHub already runs these. These Termux commands have not been tried on a phone yet.

```sh
pkg install git clang openjdk-17 zlib
git clone --depth 1 -b android-port https://github.com/boolymonchinese/bo1-Zom-Bees.git
cd bo1-Zom-Bees
SAN= bash tools/android/run_host_tests.sh
```

## Building

Push to `android-port`. The **Build Android** workflow (`.github/workflows/build-android.yml`) runs the tests,
builds the APK, checks how much of the engine compiles and publishes the results to `ci-reports`.
No PC is needed.
