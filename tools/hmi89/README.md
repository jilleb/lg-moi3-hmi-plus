# HMI+ on MOI3 firmware H42.325.89 (experimental adaptation)

Based on [HMI+](https://github.com/jilleb/lg-moi3-hmi-plus) by jilleb.
Copyright (c) 2026 jilleb, all rights reserved; see [LICENSE.MD](../../LICENSE.MD).
This folder is a contribution under that license. It contains build tooling
and new source files only, no HMI+ binaries and no factory files.

HMI+ 1.0 Beta 1 targets H42.325.153. This folder builds a USB package that runs
on **H42.325.89** (CUPRA Formentor, LG MOI3, no factory navigation, wired
Android Auto). It starts from the unmodified release ZIP in
`releases/1.0-beta1/` (SHA-256 checked) and changes only what is listed below.
Every item marked *car-tested* was verified on one car (2026-12-04 to 12-06).
The final build is `h89c13`.

## What it changes

| Change | Where | Status |
|---|---|---|
| Accept .89 in experimental mode, new release/sequence, reduced module set (hmi-i18n, tile-runtime, datamonitor, ambient-rgb, expert-settings) | `package.json`, module lists | car-tested |
| Cluster-map part disabled: the cluster map surface (`internalIdentifier 33`, navi-kombi-display) does not exist on units without factory navigation | variant `h89b` | car-tested |
| Launcher boot guard: 2 short-lived launches fall back to the factory HMI once | launcher template | car-tested |
| **Android Auto full screen** (`aa-wide` module, below) | new module + 1 hook in tile-runtime | car-tested |
| **Remember driving profile** fixed for .89 | patched `DrivingProfileBackend`, `DrivingProfileBackend$2` | car-tested |
| HMI+ main menu hides *Display & tiles* and *Navigation & maps* when those features are not shipped | patched `HmiPlusSettings.kinds()` | car-tested |
| *Vehicle preferences*: "Android Auto full screen" switch | `VehicleRows` | car-tested |
| *Updates & information*: "Android Auto position" and "Restart unit" (double tap, factory `DSIPowerManagement.rebootSystem()`) | `ExtraRows` | car-tested |

tile-runtime classes are patched with ASM at build time. The ASM used is the
JDK's internal copy, so no extra dependency is needed. Each patch inserts a
call into a new class instead of rewriting HMI+ logic, so the same changes
should be easy to fold into the HMI+ sources if you want them.

### Android Auto full screen (`aa-wide/`)

While `ANDROIDAUTO_MAIN` is active:
- The video canvas covers the screen instead of 1344x696 at x=200.
- The left climate bar, menu bar, status bar and the App Connect desktop tab
  bar are moved off-screen (x = -4000). They are not hidden: the factory keeps
  control of visibility.
- The phone is asked for a picture of the same size through a declared
  override of the .89 `StartupHandler`, so the picture is shown 1:1 and touch
  mapping stays correct.

Findings from the car:
- Hiding the bars with `set_visible(false/true)` broke the clock/standby screen:
  restoring made the app icons show on top of it. Moving them by x avoids that.
- The App Connect desktop tab bar (`Container_AppConnectDesktopTabbar`, abs x
  -185, 200 wide) leaves a 15 px strip over the left edge of the video.
- A thin dark band on the left is part of the Android Auto picture itself (it
  stays even with the canvas at screen x 0..1560). The left edge of the
  picture is hidden by the panel, so the picture is shifted right by a user
  setting (0-32 px, default 8). The phone is asked for (1560 - shift) x 696.
- The module acts only on the exact skin values measured on this unit
  (`SEAT_OI37W_Skin_SPORT`). It disables itself on unexpected values or after
  3 errors, and restores what it changed.

### Remember driving profile on .89

Two problems, both seen in car logs:
1. **No Charisma data.** On .89, `DSICarDrivingCharacteristics` updates only
   reach listeners that are also registered with
   `DSIProxy.addResponseListener(null, DSICarDrivingCharacteristicsListener.class, l)`.
   The service is also not up about 5 s after boot, when the backend
   registers. `DrivingProfileHook` adds the response listener and repeats the
   full registration every 10 s, from 12 s after boot, at most 12 times, until
   data arrives. It worked at the first retry, about 15 s after boot.
2. **The saved profile was never restored.** At ignition on, the backend still
   held the profile from before ignition off. The memory saw nothing to
   restore; seconds later the car reset itself to Comfort, which the memory
   saved as the driver's choice. `DrivingProfileHook.clamp()` marks the
   profile stale on every ignition off -> on transition, until the car's next
   fresh update (or 10 s).

`aa-wide/test/ProfileRestoreTest.java` replays that car sequence against the
real `DrivingProfileMemory`. It fails on the unpatched tile-runtime and passes
on the patched one.

## Build

Needs Python 3, a JDK (javac, jar; tested with JDK 21) and the factory
`MIBHMI-STD-H42.325.89-bin.jar` from your own unit, copied by the read-only probe
`../firmware-probe/fix_hw_partnumber.sh`. The probe script uses that file name
because the unit's USB update path runs a script with it.

```sh
python3 tools/hmi89/build.py releases/1.0-beta1/HMIPlus-1.0-Beta1-H42.325.153.zip OUT \
    --aa-wide --hmi-jar MIBHMI-STD-H42.325.89-bin.jar
```

`OUT` is the USB stick content. Without `--aa-wide` you get the plain `h89b`
variant.

## Tests (offline)

- `test_install.py` and `test_upgrade.py` run the package's real installer
  (`engine.py`) against a simulated .89 unit. The fake unit is built from probe
  output: fresh install, menu update from an older build, then rollback.
- `../firmware-probe/linkcheck.py` checks that every factory class and member
  the modules use exists in the .89 jars.
- `aa-wide/test/*` contains JVM tests (run with `-Xverify:all`):
  - module behaviour (`AaWideTest`);
  - patched backend and hook (`BackendPatchTest`, `ProfileRestoreTest`);
  - menu filter (`MenuPatchTest`);
  - extra rows (`ExtraRowsTest`);
  - profile hook driver (`ProfileProbeTest`).

  Compile them against the factory jar and the built `tile-runtime.jar`.

## Limits

- Tested on one car, firmware H42.325.89 only. Other .89 units may differ:
  skin values are checked, and the module stays off if they do not match.
- Tiles, monitors, lifecycle sounds and cluster maps are not included.
