![HMI+](images/hmi-plus-header.png)

# HMI+ v1.3 development

HMI+ brings features we believe should have been there from the factory to the MOI3 infotainment system in SEAT and CUPRA cars. We aim to stay as close as possible to the factory look and feel, using native controls, layouts and interactions so the additions feel at home.

This beta brings together custom desktop instruments, Android Auto maps in the digital cockpit and Home screen, instrument personalization, ambient RGB colours and additional vehicle preferences.

[Download HMI+ from Releases](https://github.com/jilleb/lg-moi3-hmi-plus/releases) · [Explore the full feature gallery](FEATURES.MD) · [Build guide](BUILD.md) · [Extend HMI+](docs/EXTENDING.md) · [How vehicle data reaches the tiles](docs/VEHICLE-DATA.md)

This page describes v1.3 development. For installation, use the package and instructions on the [Releases page](https://github.com/jilleb/lg-moi3-hmi-plus/releases).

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

USB70 introduced **Customization** and individual skin exports with editable PNGs. In USB69, **Start screen** and **Skin resources** open directly from HMI+, skin export covers the full resource folder, and sound controls are in **Vehicle preferences**.

**Start screen and skin transfers** — Tap once and keep the USB stick connected until the result appears. The **USB71 internal build** shows a progress count alongside **Working…** when the total is known.

- Open **System settings → HMI+ → Customization** to personalize the [start screen](FEATURES.MD#start-screen) or [edit one skin at a time](FEATURES.MD#skin-resources). HMI+ exports editable PNGs and rebuilds the selected skin on import.
- Choose separate [welcome and goodbye sounds](FEATURES.MD#welcome-and-goodbye-sounds) from USB.
- Choose **Standard**, **Ring** or **Bar** for your instruments.
- Add **Launch timer**, **Signal Scope**, **Picture Frame** or **HMI Monitor** to Home.
- Compare cluster speed with real vehicle speed, see instant consumption and check engine warm-up at a glance.
- Choose kW or hp for power readings and select the speed source for Shift light and Launch timer.
- Try **CarPlay cluster maps** on firmware 1989.
- Use HMI+ in French, Romanian or Croatian.

| Ring | Signal Scope | Picture Frame |
| --- | --- | --- |
| ![Ring boost gauge](images/theme-ring.png) | ![RPM and boost over 30 seconds](images/signal-scope.png) | ![CUPRA photo on Home](images/picture-frame.png) |

[Explore the screenshots and settings](FEATURES.MD)

## What is included

### Custom desktop tiles

Twelve custom tile groups provide a choice of instrument pages across a desktop with **nine tile slots**. Use the factory tile picker to choose a group, swipe vertically through its pages, and swipe horizontally between Home pages. Tile selections are remembered.

| Group | Included pages |
| --- | --- |
| Performance | Boost pressure, G-meter, Power, Brake pressure, Accelerator position, Relative boost, Engine power, Absolute boost, Tachometer and Shift light. The Tachometer has a 6,500 RPM redline; Shift light adds a progressive RPM bar, an adjustable yellow warning and a blinking red shift cue. |
| Temperatures | Gearbox oil, coolant and engine oil gauges, plus a combined overview. |
| Tyres | Measured pressures, recommended targets, available wheel temperatures and tyre-pressure warnings around a car graphic. |
| Electrical | Battery voltage, HV battery state of charge and Electric energy. |
| Offroad | Altitude, steering-wheel angle, compass, yaw rate and front-wheel angle. |
| Car | Fuel level, Speed, Real vehicle speed, Torque, Instant consumption and four trip consumption dials. |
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
- Regular pointer or **Fill arc** presentation. The Time clock hands keep their analog shape regardless of this setting.
- Orange, Red, White, Blue, Cupra, **Ambient** or **Drive profile** pointer colour. Match your lighting or selected driving profile.
- Standard, Fine or Minimal tick density.
- Independent scale-number and observed min/max indicator controls.
- Optional **Hide tile titles**.
- **Yellow warning RPM** and **Red shift cue RPM** controls for Shift light. Changes apply immediately and are saved; no vehicle-specific warning thresholds are preset.

### Navigation and vehicle displays

- Experimental **CarPlay** cluster map on firmware **1989**. [How to start and end a session](FEATURES.MD#carplay-cluster-map).

- Android Auto map projection in the **digital cockpit** and the **Home Navigation tile**, alongside the main Android Auto screen.
- Independent native/Android Auto source selection for the cluster and Navigation tile.
- Map positioning, margins, presentation and recovery controls.
- Factory turn guidance, arrival time and remaining distance. Availability depends on the navigation app.
- Native full-screen **Performance Monitor** and **Offroad Information** screens in the Car menu, with independently selectable instruments.

### Lighting and vehicle preferences

- **Custom ambient RGB colour** in the factory Individual palette, with separate ambient/contour editing and matching vehicle previews.
- **Disable start-stop**, **Remember driving profile** and **Remember lane assist**, where supported by the vehicle.
- **Show all driving profiles (display only)** to expose additional HMI choices. This does not add unsupported vehicle capabilities.
- Independent **Welcome sound** and **Goodbye sound** switches with factory or imported WAV files.

### Settings and language

Everything starts at **System settings → HMI+**:

| Menu | What it contains |
| --- | --- |
| Display & tiles | Themes, instrument settings, page visibility, Launch timer, Signal Scope and Picture Frame controls. |
| Navigation & maps | Map sources, cluster-map placement and runtime controls. |
| Vehicle preferences | Start-stop, driving profile and Lane Assist memory. |
| Customization | Start screen, Skin resources and Welcome and goodbye sounds. |
| Updates & information | USB update checks, percentage progress, automatic reboot, diagnostics export, rollback and uninstall. |

HMI+ follows the factory interface language, with **English, Dutch, German, Spanish, Italian, Polish, Portuguese, French, Romanian and Croatian** included and English fallback for unsupported languages.

![HMI+ settings menu](images/hmi-home.png)

See [FEATURES.MD](FEATURES.MD) for the detailed descriptions and screenshot gallery.

## Installation

**Do the entire installation while stationary, with the engine off. Keep the infotainment powered on.**

1. Prepare a USB stick formatted as **FAT32**.
2. Download and unzip the complete installation package. Copy **all extracted files and folders to the root of the USB stick**, not inside an extra folder. `Data`, `Meta`, `fix_hw_partnumber.sh` and `HMI+` must sit side by side at the root.
3. Plug the USB stick into the car's infotainment USB port.
4. **Hold the MENU button** to open the service menu.
5. Open **Software update/versions**. After confirming, the unit will reboot to the red engineering menu. Confirm and resume a couple of times to install the package.
6. Wait for the process to finish. Do not remove the USB stick or switch off the infotainment during installation. 
7. **Reboot the infotainment unit after successful installation**. This will be done automatically after installing.
8. Open **System settings → HMI+** and check the new menus and tiles
9. In case your car has no sound/phone/Full Link after the reboot, just power down the car, open and close the door, and turn the car on again. This is a known issue with the LG MOI3, and is not caused by HMI+. It sometimes happens after reboots.
10. If you want to be sure the installation went right, check `HMI+/result.txt` on the USB for a successful HMI+ result; the factory update screen alone does not confirm it.

Keep the complete USB package for updates and recovery.

## Updating

Stay stationary with the engine off, keep the infotainment powered.

For an existing managed HMI+ installation, extract the complete newer package onto a FAT32 USB stick, then open **System settings → HMI+ → Updates & information → Check USB update**. Review the detected package, select **Install / update from USB**, and confirm when prompted. Wait for success, and reboot the infotainment. In case you have doubts about the installation, check `HMI+/result.txt`.

Saved HMI+ preferences and compatible imported modules and ESD files are retained.

## Recovery

If HMI+ settings open, insert the complete USB package and select **Updates & information → Roll back HMI+**. This requires a previous installed release. Confirm, wait for success and reboot.

If HMI+ settings do not open, edit `HMI+/action.txt` on the USB to contain `rollback` or `restore-stock`, then run the USB package through **hold MENU → Software installation**. Check `HMI+/result.txt` and reboot after success. `restore-stock` restores factory startup while retaining HMI+ files and backups. This route requires the factory software-installation menu to remain accessible.

For troubleshooting, use **Export diagnostics to USB** in **Updates & information**. Keep the exported logs and `HMI+/result.txt` when reporting a problem. Change `action.txt` back to `install` before reusing the USB for an installation or update.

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
- **Firmware support:** 1988 and 1989 are confirmed compatible.
- **Use the USB release as shipped.** Modified packages, including files changed by AI tools, are unsupported. Reproduce problems with a fresh extraction of the official ZIP before reporting them.

- **Cluster maps can occasionally disconnect**, particularly with an unstable connection or repeated car reboots. If you reconnect your Android Auto connection, the connection will work again.
- **Waze shows an ETA card on the cluster and Navigation tile.** This is hardcoded into Waze and cannot be fixed by this repository.
- **Phone and Full Link may be unavailable immediately after a reboot.** This is a known MOI3 issue, not caused by HMI+. Shut down the car, open and close the door, then start the car again. This usually restores Phone and Full Link.

In case something else went wrong, feel free to create an issue.

## TODO

- [ ] Zoom on the cluster map with steering wheel controls.
- [ ] Expand supported vehicle-data sources, including live Torque, Outside temperature and Generator load.
- [ ] Add more useful clocks and dials as vehicle data becomes available.

## Translation contributors

- Polish: [Fistacho](https://github.com/Fistacho).
- Portuguese: [pedrocampota](https://github.com/pedrocampota).
