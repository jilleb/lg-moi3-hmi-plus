![HMI+](images/hmi-plus-header.png)

# HMI+ v1.3 development

HMI+ brings features we believe should have been there from the factory to the MOI3 infotainment system in SEAT and CUPRA cars. We aim to stay as close as possible to the factory look and feel, using native controls, layouts and interactions so the additions feel at home.

This beta brings together custom desktop instruments, Android Auto maps in the digital cockpit and Home screen, instrument personalization, ambient RGB colours and additional vehicle preferences.

[Download HMI+ from Releases](https://github.com/jilleb/lg-moi3-hmi-plus/releases) · [Explore the full feature gallery](FEATURES.MD) · [Build guide](BUILD.md) · [Extend HMI+](docs/EXTENDING.md) · [How vehicle data reaches the tiles](docs/VEHICLE-DATA.md)

**HMI+ is free and is not for sale.** This guide covers v1.3 development. Download the installer from [GitHub Releases](https://github.com/jilleb/lg-moi3-hmi-plus/releases).

## Support the development of this repository

If you enjoy HMI+ and would like to support its continued development, you can contribute through [GitHub Sponsors](https://github.com/sponsors/jilleb), [PayPal](https://paypal.me/chillout1) or [Buy Me a Coffee](https://www.buymeacoffee.com/jille). Thank you for supporting the project!

## Compatibility

**Only suitable for LG MOI3 devices in SEAT/CUPRA vehicles.**

Supported configuration:

| Component | Configuration |
| --- | --- |
| Platform | `MQB37_SE_HIGH_EU` |
| HMI | `H42.325.153` |
| Firmware | **1988 and 1989 — confirmed compatible** |

Support is limited to the SEAT/CUPRA configuration above. **Do not install this on Volkswagen, Škoda or Audi:** they use a different HMI.

**Use this software entirely at your own risk. Installing it will void your warranty.**

## New in v1.3

- Open **System settings → HMI+ → Customization** to personalize the [start screen](FEATURES.MD#start-screen) or [edit one skin at a time](FEATURES.MD#skin-resources). HMI+ exports editable PNGs and rebuilds the selected skin on import.
- Choose separate [welcome and goodbye sounds](FEATURES.MD#welcome-and-goodbye-sounds) from USB.
- Choose **Standard**, **Ring** or **Bar** for your instruments.
- Add **Launch timer**, **Signal Scope**, **Picture Frame** or **HMI Monitor** to Home.
- Compare cluster speed with real vehicle speed, see instant consumption and check engine warm-up at a glance.
- Choose kW or hp for power readings and select the speed source for Shift light and Launch timer.
- Show an [Apple CarPlay map in the digital cockpit](FEATURES.MD#carplay-cluster-map) while using another app on the main screen.
- HMI+ now supports [12 languages](#supported-languages), including Danish and Russian.

| Ring | Signal Scope | Picture Frame |
| --- | --- | --- |
| ![Ring boost gauge](images/theme-ring.png) | ![RPM and boost over 30 seconds](images/signal-scope.png) | ![CUPRA photo on Home](images/picture-frame.png) |

[Explore the screenshots and settings](FEATURES.MD)

## What is included

### Custom desktop tiles

Choose from [12 tile groups and 41 pages](FEATURES.MD#custom-desktop-tiles) across **nine Home slots**. Use the factory tile picker to choose a group, swipe vertically through its pages, and swipe horizontally between Home pages. HMI+ remembers your selections.

To start over, choose **System settings → HMI+ → Display & tiles → Clear custom tile settings**. Confirming replaces custom tiles with factory Car tiles and resets tile preferences.

| Group | Included pages |
| --- | --- |
| Performance | Boost pressure, G-meter, Power, Brake pressure, Accelerator position, Relative boost, Engine power, Absolute boost, Tachometer and Shift light. The Tachometer has a 6,500 RPM redline; Shift light adds a progressive RPM bar, an adjustable yellow warning and a blinking red shift cue. |
| Temperatures | Gearbox oil, coolant and engine oil gauges, plus a combined overview. |
| Tyres | Measured pressures, recommended targets, available wheel temperatures and tyre-pressure warnings around a car graphic. |
| Electrical | Battery voltage, HV battery state of charge and Electric energy. |
| Offroad | Altitude, steering-wheel angle, compass, yaw rate and front-wheel angle. |
| Car | Fuel level, Speed, Real vehicle speed, Torque, Instant consumption and short- and long-term fuel and battery consumption. |
| Launch timer | 0–60, 0–100 and 80–120 km/h times with session bests. |
| Signal Scope | A rolling graph of two vehicle readings over 10, 30, 60 or 120 seconds. |
| Picture Frame | Photos and slideshows from the USB stick’s `HMI+/Pictures` folder. |
| HMI Monitor | Head-unit uptime, processor load, memory and storage use. |
| Time | An analog clock with hour, minute and seconds hands, and an optional title. |
| Visualizer | Stereo VU meters and a segmented audio spectrum with peak hold. |

**Data availability depends on the car.** In particular, boost, power and torque readings are not available on every vehicle. Torque, Power, Relative boost and Absolute boost are hidden on fresh installations; existing saved visibility choices are preserved. Enable or hide pages under **System settings → HMI+ → Display & tiles**.

![Performance tiles, including Tachometer](images/performance.png)

### Instrument personalization

- Selectable tile backgrounds and **19 dial faces**.
- Orange, Red, White, Blue, Cupra, **Ambient** or **Drive profile** pointer colour. Match your lighting or selected driving profile.
- Standard, Fine or Minimal tick density.
- Independent scale-number and observed min/max indicator controls.
- Optional **Hide tile titles**.
- **Yellow warning RPM** and **Red shift cue RPM** controls for Shift light. Changes apply immediately and are saved; no vehicle-specific warning thresholds are preset.

### Navigation and vehicle displays

- [Apple CarPlay cluster maps](FEATURES.MD#carplay-cluster-map) with selectable layouts, custom insets and steering wheel zoom.
- Android Auto map projection in the **digital cockpit** and the **Home Navigation tile**, alongside the main Android Auto screen.
- Choose the cluster map source independently of the Home Navigation tile. The tile offers Native Navigation and Android Auto.
- Map positioning, margins, presentation and recovery controls.
- Factory turn guidance, arrival time and remaining distance. Availability depends on the navigation app.
- Native full-screen **Performance Monitor** and **Offroad Information** screens in the Car menu, with independently selectable instruments.

### Lighting and vehicle preferences

- **Custom ambient RGB colour** in the factory Individual palette, with separate ambient/contour editing and matching vehicle previews.
- **Disable start-stop**, **Remember driving profile** and **Remember lane assist**, where supported by the vehicle.
- **Show all driving profiles (display only)** to expose additional HMI choices. This does not add unsupported vehicle capabilities.
- Independent **Welcome sound** and **Goodbye sound** switches with factory or imported WAV files.

### HMI+ settings

Scroll to the bottom of **System settings** and select **HMI+**.

![HMI+ settings menu](images/hmi-home.png)

| Menu | What it contains |
| --- | --- |
| Display & tiles | Themes, instrument settings, page visibility, Launch timer, Signal Scope and Picture Frame controls. |
| Navigation & maps | Map sources, cluster-map placement and runtime controls. |
| Vehicle preferences | Start-stop, driving profile and Lane Assist memory. |
| Customization | Start screen, Skin resources and Welcome and goodbye sounds. |
| Updates & information | USB update checks, percentage progress, automatic reboot, diagnostics export, rollback and uninstall. |

### Supported languages

HMI+ uses the language selected in **System settings → Language**. HMI+ supports **12 languages** — Croatian, Danish, Dutch, English, French, German, Italian, Polish, Portuguese, Romanian, Russian and Spanish.

If a translation is unavailable, HMI+ displays the text in English.

See [FEATURES.MD](FEATURES.MD) for the detailed descriptions and screenshot gallery.

## USB folders and customization

| USB folder | Contents |
| --- | --- |
| `HMI+/Pictures/` | JPEG or PNG photos for Picture Frame |
| `HMI+/Sounds/` | `welcome.wav` and `goodbye.wav` |
| `HMI+/Startscreen/` | Exported startup images |
| `HMI+/Resources/skinN/` | Selected skin, editable images and manifest |

**Back up the complete export before editing.** A custom skin can prevent the interface from starting. Keep filenames, image dimensions and the manifest intact. If you changed `skin2/viewhandler.jar`, restore the factory copy before updating HMI+.

Under **System settings → HMI+ → Customization**, tap the transfer action once. **Working…** and a file count show progress when available. Leave the USB connected until the final result appears. Fully reboot after a successful artwork import.

## Installation

**Park with the engine off, disconnect your phone and keep the infotainment powered throughout installation, updates and recovery.**

1. Extract the complete release ZIP to the root of a **FAT32** USB stick. Check that `Data`, `Meta`, `fix_hw_partnumber.sh` and `HMI+` sit side by side.
2. Insert the USB stick, hold **MENU** and select **Software update/versions**. Follow the prompts in the red engineering menu to start or resume installation.
3. Leave the USB connected until installation finishes. Check `HMI+/result.txt` for success. The factory update screen alone cannot confirm the HMI+ result.
4. Allow one full infotainment reboot after installation. If the unit does not restart automatically, reboot it manually. Open **System settings → HMI+**.

Keep the complete USB package for updates and recovery.

## Updating

Extract the newer release to a FAT32 USB stick and insert it. Open **System settings → HMI+ → Updates & information → Check USB update**. Review the package, choose **Install / update from USB** and confirm. Wait for success and the automatic restart. Reboot manually only if prompted.

The updater clears obsolete releases and backups to free space. It keeps your preferences, compatible modules and ESD files, the rollback release and the current recovery backup.

## Recovery

**Temporarily start the factory interface**

1. Create `HMI_PLUS_RECOVERY.txt` at the USB root with only `START_FACTORY_HMI` inside.
2. With the phone disconnected, insert the stick and fully reboot the infotainment.
3. Remove the stick and fully reboot to return to HMI+. Delete the marker file before reusing the stick for installation.

**Roll back or restore factory startup**

- If HMI+ opens, insert the complete USB package and select **Updates & information → Roll back HMI+**. This requires a previous release.
- If HMI+ cannot open, set `HMI+/action.txt` to `rollback` for the previous release or `restore-stock` for factory startup with HMI+ files and backups retained. Run the USB software installation from the MENU service screen.

Check `HMI+/result.txt` and reboot after success. Reset `action.txt` to `install` before updating again. For troubleshooting, use **Updates & information → Export diagnostics to USB** and keep the logs and result file.

## Uninstalling

Full removal takes **two runs, separated by a full infotainment reboot**. Stay stationary with the engine off throughout, and save any preferences, imported files or logs you want to keep.

1. Open **System settings → HMI+ → Updates & information → Uninstall HMI+** and confirm. Alternatively, set `HMI+/action.txt` to `uninstall` and run the USB package through **Software installation**.
2. Wait for completion. This first run restores factory startup and the original audio-table state.
3. **Fully reboot the infotainment unit.** HMI+ settings will no longer be available after this boot.
4. With `HMI+/action.txt` set to `uninstall`, run the USB software installation again. The second run removes HMI+ files, preferences, persistent logs and recovery backups.
5. Check `HMI+/result.txt` for completion. Change `action.txt` back to `install` before reusing the USB for installation.

**Restore stock startup** alone retains files and is not a full uninstall.

## Known issues

- **Vehicle data varies by car.** Engine type, equipment, coding and other vehicle modules affect which readings reach the infotainment system. Missing data can show `--`; hide unavailable pages in **Display & tiles**.
- **Measured tyre pressures require Direct TPMS.** Indirect tyre monitoring does not provide per-wheel pressure readings. A compatible Direct TPMS retrofit is needed where it was not factory fitted.
- **The second navigation map depends on the navigation app.** HMI+ cannot show a cluster map that the app does not supply.
- **Use the USB release as shipped.** Modified packages, including files changed by AI tools, are unsupported. Reproduce problems with a fresh extraction of the official ZIP before reporting them.
- **Cluster maps can occasionally disconnect**, particularly with an unstable connection or repeated car reboots. Try reconnecting Android Auto.
- **Waze shows an ETA card on the cluster and Navigation tile.** This is hardcoded into Waze and cannot be fixed by this repository.
- **Audio, Phone and Full Link may be unavailable immediately after a reboot.** This is a known LG MOI3 issue. Shut down the car, open and close the door, then start the car again. This usually restores these functions.

In case something else went wrong, feel free to create an issue.

## TODO

- [ ] Expand supported vehicle-data sources, including live Torque, Outside temperature and Generator load.
- [ ] Add more useful clocks and dials as vehicle data becomes available.

## Translation contributors

| Language | Contributor |
| --- | --- |
| Danish | [Kvaek](https://github.com/Kvaek) |
| French | [tallaabdoul4](https://github.com/tallaabdoul4) |
| Polish | [Fistacho](https://github.com/Fistacho) |
| Portuguese | [pedrocampota](https://github.com/pedrocampota) |
| Russian | [alexeyvolodin](https://github.com/alexeyvolodin) |
