# HMI+ FAQ

## Is my version supported?

The confirmed configuration is a SEAT or CUPRA with an **LG MOI3** head unit, platform `MQB37_SE_HIGH_EU`, HMI `H42.325.153`, and firmware **1988 or 1989**. Hold **MENU** to open the service menu and check the HMI and software versions. Use those identifiers to check compatibility. A model badge or year alone is insufficient, including for the Terramar. See [Compatibility](README.md#compatibility).

## Does Apple CarPlay support maps in the digital cockpit?

Yes, if your navigation app supplies a second map and your head unit has a compatible CarPlay receiver. Open **System settings → HMI+ → Navigation & maps** and set **Cluster map source** to **Apple CarPlay**. See [CarPlay setup and firmware compatibility](FEATURES.MD#carplay-cluster-map).

## Can you support Android mirroring on the cluster?

I can but I won't.

## Why don't Google Maps or Waze show a full map in my digital cockpit?

Open **System settings → HMI+ → Navigation & maps** and set **Cluster map source** to **Android Auto**. The Home Navigation tile has its own source setting. The navigation app on your phone must supply a secondary map to display in the cockpit. Waze supplies an ETA card there and in the Home Navigation tile. Cockpit projection is limited to navigation. See [Android Auto and navigation](FEATURES.MD#android-auto-and-navigation).

## Why does my Android Auto cockpit map disconnect?

Reconnect Android Auto if the cockpit map drops out. If disconnects recur, include the navigation app, when the drop happens, and whether reconnecting restores the map. See [Known issues](README.md#known-issues).

## Which ZIP should I download, and how do I install or update it?

Download the complete installation ZIP from [HMI+ Releases](https://github.com/jilleb/lg-moi3-hmi-plus/releases). Use the packaged release asset. GitHub's automatically generated source archives are for building from source. Extract the package to the root of a FAT32 USB stick and follow the [installation instructions](README.md#installation) or [update instructions](README.md#updating) for your version.

## The update screen said it finished. Why is HMI+ missing?

Check `HMI+/result.txt` on the USB stick for the HMI+ installation result. The factory update screen only reports on the factory update process. If the result reports a failure, keep it for your issue report and use a fresh extraction of the official ZIP to reproduce the problem. See [Installation](README.md#installation) and [Recovery](README.md#recovery).

## What can I do about black, missing or clipped Home tiles?

If the problem persists on the current release, include the skin name and Home page number when you report it. To reset your layouts, use **System settings → HMI+ → Display & tiles → Clear custom tile settings**. This replaces HMI+ tiles with factory Car tiles and resets tile preferences. See [Custom desktop tiles](FEATURES.MD#custom-desktop-tiles).

## Can I roll back or remove HMI+?

If you have a previous release installed, **Roll back HMI+** is available under **System settings → HMI+ → Updates & information**. The [recovery instructions](README.md#recovery) cover temporary factory startup from USB and rollback if HMI+ settings are unavailable. [Full uninstall](README.md#uninstalling) takes two runs with a full infotainment reboot between them.

## Can HMI+ remember Lane Assist, start-stop or my driving profile?

You can find **Remember lane assist**, **Disable start-stop** and **Remember driving profile** under **System settings → HMI+ → Vehicle preferences**. Availability depends on the vehicle. Lane Assist memory saves the existing on/off preference. See [Lighting and vehicle preferences](README.md#lighting-and-vehicle-preferences).

## Can you disable &lt;safety related feature&gt;?

I can but I won't.

## What should I include in an issue report?

Include your vehicle, infotainment unit, firmware and HMI versions, HMI+ release, steps to reproduce the problem, and what you expected to happen. For installation or startup problems, include `HMI+/result.txt` and any logs from **Updates & information → Export diagnostics to USB**. See [Recovery](README.md#recovery).

