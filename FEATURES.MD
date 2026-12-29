# HMI+ feature gallery

HMI+ adds custom Home tiles, navigation options and vehicle preferences to **LG MOI3 systems in SEAT and CUPRA vehicles**. The screenshots use example readings. Available data depends on your vehicle.

## Contents

- [HMI+ settings](#hmi-settings) · [Updates and recovery](#updates-and-recovery)
- [Custom desktop tiles](#custom-desktop-tiles)
- [Tile appearance and personalization](#tile-appearance-and-personalization) · [Tile themes](#tile-themes)
- [Full-screen vehicle instruments](#full-screen-vehicle-instruments)
- [Android Auto and navigation](#android-auto-and-navigation) · [Cluster map sliders](#cluster-map-sliders) · [CarPlay cluster map](#carplay-cluster-map)
- [Ambient lighting](#ambient-lighting)
- [Disable start-stop](#disable-start-stop)
- [Remember driving profile](#remember-driving-profile)
- [Remember Lane Assist](#remember-lane-assist)
- [Welcome and goodbye sounds](#welcome-and-goodbye-sounds)
- [Start screen](#start-screen)
- [Skin resources](#skin-resources)
- [Supported languages](#supported-languages)
- [Vehicle support and compatibility](#vehicle-support-and-compatibility)

## HMI+ settings

Open **HMI+** at the bottom of **System settings** to access the custom settings.

![HMI+ at the bottom of System settings, below Configuration wizard](images/system-settings.png)

![HMI+ settings categories](images/hmi-home.png)

Choose **Customization** for **Start screen**, **Skin resources** and, when installed, **Welcome and goodbye sounds**.

![Customization menu with all three options](images/hmi-transfers.png)

| Category | Settings |
| --- | --- |
| Display & tiles | Themes, dial styling, power units, page visibility, Shift light, Launch timer, Signal Scope, Picture Frame and tile reset. |
| Navigation & maps | Cluster map source and Navigation tile source together at the top, followed by cluster-map controls. |
| Vehicle preferences | Disable start-stop, Remember driving profile, Remember lane assist, Show all driving profiles (display only). |
| Customization | Start screen, Skin resources and Welcome and goodbye sounds. |
| Updates & information | Installation status, USB updates, diagnostics, rollback, uninstall and restart. |

### Updates and recovery

With the car parked and the engine off, insert the prepared USB stick. Open **System settings → HMI+ → Updates & information**.

- **Check USB update** shows the available package. Select **Install / update from USB** and confirm. Keep the system powered and the USB connected until the update finishes. Wait for the automatic restart. Use **Restart head unit** if prompted.
- **Export diagnostics to USB** saves logs for troubleshooting.
- **Roll back HMI+** returns to the previous installation when one is available.
- **Uninstall HMI+** restores factory startup. Full removal requires a second USB run after a full reboot.

If HMI+ cannot open, follow the [USB recovery instructions](README.md#recovery). See [full uninstall](README.md#uninstalling) for both removal steps.

![Updates and information with diagnostics, rollback, uninstall and restart controls](images/updates-restart.png)

## Custom desktop tiles

Choose from **12 groups and 45 pages**. Home has three screens with three tile slots each.

1. Press and hold a Home tile, then choose a group from the picker.
2. Swipe up or down on the tile to change its page. Swipe left or right to move between Home screens. HMI+ remembers the layout and selected pages across all four factory skins.
3. Open **System settings → HMI+ → Display & tiles → Custom tile pages** to choose which pages appear. Hiding every page in a group removes that group from the picker.

**Torque**, **Power**, **Relative boost** and **Absolute boost** start hidden on a fresh installation. Updates keep your saved choices. If a reading stays at `--`, your car may not supply it.

| Tile group | Pages | What you can see |
| --- | ---: | --- |
| [Performance](#performance) | 10 | Boost, acceleration, power, braking, pedal position, RPM and Shift light |
| [Temperatures](#temperatures) | 4 | Three temperature gauges and a combined warm-up overview |
| [Offroad](#offroad) | 5 | Altitude, steering angle, compass, yaw rate and wheel angle |
| [Tyres](#tyres) | 2 | Pressure, target, temperature and sensor battery life |
| [Electrical](#electrical) | 4 | Battery voltage, high-voltage battery charge, electric energy and charging current |
| [Car](#car) | 11 | Range, engine oil level, fuel level, two speed readings, torque and five consumption readings |
| [Time](#time) | 1 | Analog clock |
| [Visualizer](#visualizer) | 2 | Stereo VU meters and audio spectrum |
| [Launch timer](#launch-timer) | 3 | 0–60, 0–100 and 80–120 km/h |
| [Signal Scope](#signal-scope) | 1 | Two live readings on a shared timeline |
| [Picture Frame](#picture-frame) | 1 | A USB photo or slideshow |
| [HMI Monitor](#hmi-monitor) | 1 | Uptime, CPU history, memory and storage |

To start over, open **Display & tiles → Clear custom tile settings**. Confirming replaces HMI+ tiles with factory **Car** tiles and resets tile preferences.

### Temperatures

**Temperature overview** combines gearbox oil, engine oil and coolant readings on one page. **Engine ready** follows engine oil temperature. Swipe vertically to see each temperature on its own gauge.

![Ring theme with gearbox oil, engine oil, coolant and Engine ready](images/temperature-ring.png)

![Temperature tile pages: Gearbox oil temperature, Coolant temperature and Oil temperature](images/temperatures.png)

| Page | What it adds |
| --- | --- |
| Gearbox oil temperature | A gearbox oil temperature gauge. |
| Coolant temperature | A coolant temperature gauge. |
| Oil temperature | An engine oil temperature gauge. |
| Temperature overview | Gearbox oil, engine oil and coolant together, with an engine warm-up indicator. |

### Performance

![Performance tile pages: Boost pressure, G-meter, Power, Brake pressure, Accelerator position and Tachometer](images/performance.png)

| Page | What it adds |
| --- | --- |
| Boost pressure | A pressure gauge in the selected factory pressure unit. **Not available on all cars.** |
| G-meter | Lateral and longitudinal acceleration on a two-axis display. |
| Power | A power gauge and numerical readout in kW, hp or PS. **Not available on all cars.** |
| Brake pressure | The reported brake pressure in the selected factory pressure unit. |
| Accelerator position | Pedal position as a percentage. |
| Relative boost | The engine service’s relative charging-air-pressure indication, in percent. **Not available on all cars.** |
| Engine power | The engine service’s output-power indication in kW, hp or PS. **Not available on all cars.** |
| Absolute boost | Absolute charging-air pressure reported by the engine service, in the selected factory pressure unit. **Not available on all cars.** |
| Tachometer | An engine-speed gauge with a numerical RPM reading and a 6,500 RPM redline. |
| Shift light | A progressive RPM bar with adjustable yellow warning and blinking red shift cue. |

Choose **Power unit** under **Display & tiles** to choose kilowatts (kW), horsepower (hp) or metric horsepower (PS) for **Power** and **Engine power** in all three themes.

#### Shift light

![Ring Shift light with speed and RPM](images/shift-ring.png)

Under **Display & tiles → Shift light → Speed source**, choose **Speed** for the instrument cluster reading or **Real vehicle speed** for the vehicle-reported value.

The **Shift light** Performance page combines a progressive RPM bar with a numerical engine-speed reading. At the configured yellow threshold, the tile changes to a yellow warning; at the red threshold, it shows a blinking red **SHIFT** cue.

Set **Yellow warning RPM** and **Red shift cue RPM** under **System settings → HMI+ → Display & tiles → Shift light**. Thresholds can be switched **Off** independently; the yellow threshold stays below the red threshold. Changes take effect immediately and are remembered across restarts. No vehicle-specific RPM thresholds are supplied by default, so choose values appropriate to your engine.

### Offroad

![Offroad tile pages: Altitude, Steering angle, Compass, Yaw rate and Wheel angle](images/offroad.png)

| Page | What it adds |
| --- | --- |
| Altitude | Elevation in metres or feet, following the factory distance setting, with a circular instrument presentation. |
| Steering angle | Steering-wheel angle in degrees. |
| Compass | Heading with cardinal directions and a coloured north marker. |
| Yaw rate | The vehicle's reported rotation rate. |
| Wheel angle | Front road-wheel angle, separate from steering-wheel angle. |

### Tyres

![Measured pressures, grey targets and wheel temperatures beside the centered factory car](images/tyres.png)

| Page | What it shows |
| --- | --- |
| Tyre pressures | Measured pressures and grey target pressures beside each wheel, with temperatures when available. Amber highlights factory tyre-pressure warnings. Units follow the vehicle settings. |
| TPMS battery life | Estimated remaining life of each wheel sensor in months or percent, as reported by the vehicle. |

Swipe past **Tyre pressures** to see **TPMS battery life**. This requires **patched TPMS firmware** that forwards battery life to the BAP channel. Missing readings show `--`.

![TPMS battery life with example readings in months](images/tpms-battery.png)

*Example readings in months (mo).*

The pressure page uses the configured vehicle graphic. In Ring mode, each wheel shows its temperature in °C or °F when available.

### Electrical

The teal Electrical group combines **Battery voltage**, **HV battery**, **Electric energy** and **Charging current**.

![Battery voltage tile](images/electrical.png)

![Electrical tile pages: HV battery and Electric energy](images/energy.png)

| Page | What it adds |
| --- | --- |
| Battery voltage | The 12 V system voltage. The last valid reading stays visible during brief gaps. |
| HV battery | High-voltage battery state of charge as a percentage. |
| Electric energy | The reported electrical power or consumption, retaining its actual unit: kW or kWh/100 km. |
| Charging current | Current reported by the vehicle in amperes (A). |

![Charging current in Ring mode, example reading of 16 A](images/charging-current.png)

*Example charging current of 16 A.*

### Car

Use **Speed** to match the instrument cluster or **Real vehicle speed** for the vehicle-reported value. The consumption pages use the units supplied by the car.

| Page | What it adds |
| --- | --- |
| Fuel level | Fuel and available battery levels shown as segmented bars with numerical readings. |
| Speed | The speed shown in the instrument cluster. |
| Instant consumption | Current consumption in the unit reported by the vehicle. |
| Real vehicle speed | Vehicle-reported speed in km/h or mph, following the factory speed setting. |
| Torque | Drivetrain torque, where available. Hidden by default on fresh installations. |
| Short-term fuel | Average fuel consumption for the short-term trip, when available. |
| Short-term battery | Average battery consumption for the short-term trip, when available. |
| Long-term fuel | Average fuel consumption for the long-term trip, when available. |
| Long-term battery | Average battery consumption for the long-term trip, when available. |
| Range | Estimated gasoline and electric driving distances on a shared scale. |
| Engine oil level | Oil level on the vehicle’s eight-step scale. For oil temperature, open **Temperatures**. |

| Range · example distances | Engine oil level · example reading |
| --- | --- |
| ![590 km gasoline and 47 km electric](images/range.png) | ![Oil level at six of eight steps](images/oil-level.png) |

![Instant consumption at 7.3 L/100 km](images/instant-consumption.png)

### Time

The **Analog clock** displays the infotainment system’s local time with hour, minute and seconds hands. Its title can be hidden using **Hide tile titles**.

![Clock faces: Cupra and Blank with titles hidden](images/clock.png)

### Visualizer

![Visualizer stereo VU tile with example audio levels](images/visualizer.png)

![Visualizer spectrum tile with example audio levels and peak hold](images/visualizer-spectrum.png)

Choose **Visualizer** in the HMI+ tile picker. Play music as usual through CarPlay, Bluetooth or USB. Visualizer automatically follows the active source when the head unit provides audio.

Swipe vertically between **Audio VU** for live stereo levels and **Audio spectrum** for 12 frequency bands with peak hold. Both pages use the HMI+ accent colour. On first view, the meters sweep and the spectrum animates in a wave from left to right.

When playback data is unavailable, the VU meters rest at **−40 dBFS** and the spectrum stays at its baseline.

### Launch timer

Swipe between **0–60**, **0–100** and **80–120 km/h**. Select the page while parked and keep it visible throughout the run. Use a closed course.

For a standing start, wait for **Ready** at a standstill. For 80–120 km/h, start below 80. Timing starts automatically as you cross the starting speed and stops at the target. A run ends after 30 seconds. **Best** shows the fastest time this session for that interval and speed source.

Choose **Speed source** in **Display & tiles → Launch timer** to time runs using cluster speed or real vehicle speed.

![Launch timer ready for 80–120 km/h](images/launch-timer.png)

### Signal Scope

Plot two readings together to see how they change over time. In **Display & tiles → Signal Scope**, choose **Signal 1**, **Signal 2** and a **Time window** of 10, 30, 60 or 120 seconds. The newest samples appear on the right.

![Signal Scope showing RPM and boost pressure over 30 seconds](images/signal-scope.png)

### Picture Frame

Copy JPEG or PNG files to `HMI+/Pictures` on a USB stick and plug it into the car. Add **Picture Frame** from the Home tile picker. The full USB package includes a sample HMI+ title card.

Swipe vertically to browse photos. Bring your hand near the screen to reveal play and pause. Pause to keep one photo on screen, or set **Time per photo** under **Display & tiles → Picture Frame** for a slideshow.

![Picture Frame showing a CUPRA photo from USB](images/picture-frame.png)

### HMI Monitor

Check how long the head unit has been running and see CPU, memory, storage and HMI heap usage. The Standard theme shows CPU usage over the last 60 seconds.

![Standard HMI Monitor with uptime, CPU history, memory, storage and HMI heap usage](images/hmi-monitor.png)

### Shared tile behavior

| Feature | Description |
| --- | --- |
| Selectable pages | Individual checkboxes in Display & tiles settings include or exclude pages from the vertical swipe sequence. A group with every page hidden disappears from the picker. |
| Remembered selection | Remembers your tile placement and selected pages. |
| Native gestures | Vertical page swipes coexist with horizontal Home navigation and long-press replacement. |
| Gauge entrance animation | Instruments sweep on entry and reveal their readings after the entrance completes. |
| Retained readings | Keeps the last available value during temporary gaps for supported measurements. |
| Observed min/max | Optional rim markers show the observed session minimum and maximum on supported scalar gauges. |

## Tile appearance and personalization

Open **System settings → HMI+ → Display & tiles → Custom tile appearance**. Changing the appearance keeps your tile layout and selected readings.

Use **Custom tile pages** to choose which pages appear when you swipe through each group.

### Tile themes

Open **Display & tiles → Custom tile appearance → Tile theme**. **Standard** uses the familiar needle dial, **Ring** places the reading inside a circular scale and **Bar** uses a segmented strip. The same boost gauge is shown below with example readings.

| Standard | Ring | Bar |
| --- | --- | --- |
| ![Standard boost dial](images/theme-standard.png) | ![Ring boost dial](images/theme-ring.png) | ![Bar boost gauge](images/theme-bar.png) |

In Ring mode, the selected **Dial face** also applies to Offroad, single-gauge Fuel level and Launch timer.

For Ring and Bar, **State colours** lets you choose **Traffic light** for colour-coded states or **Accent** to use your chosen accent for normal readings.

![Custom tile appearance with Bar and Traffic light selected](images/theme-settings.png)

### Tile titles

**Hide tile titles** under **Display & tiles → Custom tile appearance** removes the tile heading while keeping the instrument and its readings visible. The preference is saved across restarts.

### Backgrounds

![All backgrounds: Near black, Steel blue, Black, Dark purple, Blue waves, Green, Copper, Dark blue, Charcoal, Slate blue, Carbon fibre and Cupra](images/backgrounds.png)

Choose **Background** to change the artwork behind the entire tile. **Black**, **Carbon fibre** and **Cupra** sit alongside the factory backgrounds.

### Selectable dial faces

**System settings → HMI+ → Display & tiles → Custom tile appearance → Dial face** changes the artwork behind the gauge, independently of the surrounding tile background. The choice is saved across restarts; **Blank** is the default.

The current selector contains **19 choices**: **Audi**, **Audi chrome**, **Audi dual ring**, **Black tint**, **Blank**, **Classic**, **Cupra**, **Dark glossy**, **Graphite**, **Minimal**, **Minimal dual ring**, **Monitor gray**, **Seat**, **Skoda**, **Skoda matte**, **Smoked glass**, **VW**, **VW dual ring** and **VW steel**.

**Black tint** adds a translucent dark fill, allowing the tile background to show through. **Monitor gray** uses a solid dark-gray fill. **Blank** leaves the dial without additional face artwork. The other choices offer metallic rims, gloss, texture or dual-ring designs.

The comparison uses the same reading and background for all 19 faces.

![All 19 dial-face options with regular pointers, labeled with their selector names](images/dial-faces.png)

Scroll the selector to reach all options.

### Pointer colours

**System settings → HMI+ → Display & tiles → Custom tile appearance → Pointer colour** offers **Orange, Red, White, Blue, Cupra, Ambient and Drive profile**. Red is the default. The accent also applies to the compass marker and north indication.

**Ambient** follows the factory lighting colour, including named themes and custom colours. **Drive profile** follows the selected driving profile: Sport is orange, CUPRA/Race red, Individual purple, Comfort/Normal white, and Offroad/Allroad yellow.

![Fixed pointer colours and Ambient examples for a factory preset and custom RGB](images/pointer-colours.png)

The Ambient examples show a boost reading of 1.5 bar.

### Tick density

Choose **Standard**, **Fine** for a denser scale, or **Minimal** for major ticks only.

![Standard, Fine and Minimal gauge tick options](images/tick-density.png)

### Gauge values and min/max indicators

**Show gauge values** controls the scale numbers around the dial; the central measurement remains visible. **Show min/max indicators** shows or hides markers for the lowest and highest recorded readings.

![Gauge scale values switched on and off](images/gauge-values.png)

## Full-screen vehicle instruments

### Performance Monitor

A native full-screen instrument view, accessible from the Car menu, with boost, power and oil-temperature gauges. Each of its three columns can independently switch between boost, G-meter, coolant temperature, power and oil temperature, using the arrows or a vertical swipe.

![Full-screen Performance Monitor](images/performance-monitor.png)

### Offroad Information

A companion native screen showing compass, altitude and steering angle, also accessible from the Car menu. Each column independently selects compass, altitude, coolant temperature, oil temperature or steering angle.

![Full-screen Offroad Information](images/offroad-information.png)

## Android Auto and navigation

Open **System settings → HMI+ → Navigation & maps** while parked. Set **Cluster map source** for the digital cockpit and **Navigation tile source** for Home. Each can use **Native Navigation**, **Android Auto** or **Apple CarPlay**. For example, keep the factory map in the cluster and display CarPlay on Home.

**Hide factory navigation overlays** is on by default. It filters factory turn and street updates only while Android Auto or Apple CarPlay is showing a map in the cockpit. Turning it on during a route requests a one-time clear of earlier guidance on the next phone update, not immediately when you tap. It does not change the phone's own cards, built-in navigation or a Home-only map. If the switch is unavailable, factory guidance stays unchanged.

![Independent cluster and Home map sources](images/navigation-sources.png)

![Choosing a map source](images/cluster-settings.png)

### Android Auto settings

Select **Android Auto** for the cluster, then open **Android Auto settings**. The navigation app supplies a second map while the main screen stays available for Android Auto. Turn guidance, arrival time and remaining distance depend on the app.

**Frame rate (restart AA)** sets the refresh rate of the 720p cluster map. Start with **30 fps**. If the head unit struggles to keep up, try **20 fps** or **10 fps**, then disconnect and reconnect Android Auto.

![Android Auto frame rate choices](images/android-auto-fps.png)

### Cluster map sliders

**Position** moves the whole map. **Margins** reserve black space around it. **Insets** tell the phone where to place map content. These adjustments apply to the cluster only.

| Slider | Range | Default | What changes |
| --- | ---: | ---: | --- |
| Horizontal position | −160 to +160 px | 0 px | Negative moves the map left. Positive moves it right. |
| Vertical position | −120 to +120 px | −24 px | Negative moves the map up. Positive moves it down. |
| Top margin | 0–479 px | 0 px | Increase to leave more black space above the map. |
| Bottom margin | 0–479 px | 0 px | Increase to leave more black space below the map. |
| Left margin | 0–1279 px | 0 px | Increase to move the left edge of the map area inward. |
| Right margin | 0–1279 px | 0 px | Increase to move the right edge of the map area inward. |
| Top inset | 0–240 px | 120 px | Increase to ask the app to keep content farther from the top edge. |
| Bottom inset | 0–240 px | 120 px | Increase to ask the app to keep content farther from the bottom edge. |
| Stall timeout | 2–120 s | 10 s | How long HMI+ waits without new map frames before treating the stream as stalled. A longer timeout tolerates brief interruptions but delays recovery. |

**To adjust the fit**, set margins first, then fine-tune the position. The map fits inside the remaining area before it moves, so a large offset can cut off an edge. If **Margins overlap** appears, reduce the opposing margins. Top and bottom must total less than 480 px, and left and right must total less than 1280 px.

For example, if the vehicle marker sits too low, try changing **Vertical position** from −24 to −34 px. This moves the map up 10 px. To leave more room below the marker without moving the whole map, try increasing **Bottom inset** instead.

### Map content and Android Auto restart

- **Hide turn card** (on by default) asks the navigation app to hide the turn instruction card. Waze still shows its own ETA card.
- **Content safe area** (on by default) sends the top and bottom insets to the phone. With this off, neither inset affects the layout. The app decides how to use the requested space.

Position and margin changes apply live. For settings marked **restart AA**, disconnect and reconnect Android Auto after making your changes. This applies to both switches above and both inset sliders. Restarting the navigation app or the cluster map alone will not apply them.

### Map controls and troubleshooting

| Setting | How to use it |
| --- | --- |
| Apply changes | Shows whether changes are live, queued or waiting for an Android Auto restart. Changes save automatically. |
| Restart cluster map | If the cluster image freezes, choose **Restart** to restart the map display. If the image still does not return, reconnect Android Auto. |
| Restore native map | Leave this on to return to the factory map when Android Auto projection stops. Turning it off skips restoration on a normal stop. HMI+ still restores the factory map after a stall or error. |
| Log level | **Info** is the default. Choose **Error** for fewer messages or **Debug** for more troubleshooting detail. |
| Frame dumps | Off by default. Allows individual map frames to be saved for troubleshooting. Captures can contain location information. |
| Reset | Choose **Restore defaults** to reset the cluster adjustments in this section. The two map source selections stay unchanged. Choose **Keep current** to cancel. |

### CarPlay cluster map

CarPlay requires a matching stock receiver set on [supported firmware](#vehicle-support-and-compatibility).

Before connecting your iPhone, choose **Apple CarPlay** for the cluster, the Home tile or both. Connect the phone and start a route in Apple Maps. To switch either screen back, choose **Native Navigation** for that screen. If the Home CarPlay feed stops updating, the tile returns to the native map until the feed resumes.

With Apple CarPlay selected for the cluster, open **Apple CarPlay settings**. The following controls affect the digital cockpit. The navigation app determines which requests it can display.

![Apple CarPlay settings](images/carplay-settings.png)

| Setting | How to use it |
| --- | --- |
| Center map | Limits the safe area to 440 px wide to help the app center the vehicle. On by default. |
| Safe area preset | Choose **Fullscreen**, **Split-screen** (default), **Sport** or **Classic** to match your cockpit layout. Choose **Custom (restart CarPlay)** to adjust each edge. |
| View | Show **Map only** (default), **Map and card** or **Card only**. |
| Maneuver card position | Place the next instruction at the **Top**, **Left** or **Right**, or choose **Automatic**. |
| Speed limit, Compass, Arrival information | Set each item separately to **Phone Preference**, **On** or **Off**. |
| Reconnect CarPlay | Restart the CarPlay connection to apply changes that require a restart. |
| Reset CarPlay defaults | Restore the original CarPlay layout settings. |

#### Custom insets

Select **Custom (restart CarPlay)**, then open **Custom insets**. Start from the preset closest to your layout. Increase an inset to move map content away from that edge. For example, increase **Bottom inset** if the cluster covers the bottom of the map.

![Top, bottom, left and right CarPlay inset sliders](images/carplay-insets.png)

**Top inset** and **Bottom inset** each range from 0 to 479 px and must total less than 480 px. **Left inset** and **Right inset** each range from 0 to 1279 px and must total less than 1280 px. Reconnect CarPlay after adjusting the sliders.

## Ambient lighting

### Individual - Custom colour

Adds **Custom** as the first swatch in the factory Individual colour palette. Selecting it reveals one white-to-rainbow slider while keeping the vehicle graphic visible. Colour changes are sent when the slider is released; choosing a standard swatch closes the editor. Ambient and contour channels retain their separate editors.

The palette supports Custom plus up to 30 colours advertised by the vehicle. The vehicle graphic previews base and contour colours independently in the Colour and Brightness editors.

![Custom ambient colour swatch and spectrum slider](images/ambient-custom.png)

## Disable start-stop

Open **System settings → HMI+ → Vehicle preferences → Disable start-stop**. With the switch **On**, HMI+ remembers that automatic start-stop should stay disabled and reapplies that preference after ignition cycles, HMI restarts or vehicle resets, once the vehicle allows the request.

![Disable start-stop switched on](images/start-stop-on.png)

Switch it **Off** to allow automatic start-stop again.

![Disable start-stop switched off](images/start-stop-off.png)

## Remember Lane Assist

Open **System settings → HMI+ → Vehicle preferences → Remember lane assist**. Set Lane Assist to your preferred on/off state using the factory controls, then enable this option to remember it for the next start.

Later changes to Lane Assist are remembered automatically. Turn the option off to stop restoring the saved preference. Availability depends on the vehicle.

![Vehicle preferences with Remember lane assist](images/lane-assist-memory.png)

## Remember driving profile

**System settings → HMI+ → Vehicle preferences → Remember driving profile** remembers the main driving profile alongside the separate Disable start-stop preference. It defaults to **Off**.

Activate the desired profile—such as **Comfort**, **Sport**, **CUPRA** or **Individual**—then enable **Remember driving profile**. Later profile changes are remembered automatically. Turn the option Off to stop restoring the saved profile.

![Vehicle preferences with Remember driving profile and Disable start-stop](images/remember-driving-profile.png)

HMI+ restores the saved profile at the next start, where supported by the vehicle. Restoration is skipped if the car is already moving. You can change profiles normally afterward.

This remembers the **main profile**, not the individual component settings or Electric, Hybrid and Battery hold modes.

### Show all driving profiles (display only)

**System settings → HMI+ → Vehicle preferences → Show all driving profiles (display only)** exposes additional profile choices in the HMI. It does not enable new drivetrain or chassis capabilities. Vehicle support determines whether a selected profile can be applied. This setting is saved separately from Remember driving profile.

![Vehicle preferences with the display-only driving-profile setting](images/vehicle-preferences.png)

## Welcome and goodbye sounds

Open **System settings → HMI+ → Customization → Welcome and goodbye sounds**. Each profile has two independent switches. **Welcome sound** plays when you switch the ignition on and is enabled by default. **Goodbye sound** plays when you switch it off and is off by default. Selecting a file leaves its switch unchanged.

![Welcome and goodbye sounds with separate playback switches and file choices](images/vehicle-preferences-lower.png)

1. Save one or both files as `HMI+/Sounds/welcome.wav` and `HMI+/Sounds/goodbye.wav` on USB. Use **uncompressed stereo PCM WAV, 48 kHz, 16-bit**, at most **15 seconds and 4 MiB** per file.
2. Insert the USB stick. Open **Welcome sound file** or **Goodbye sound file** and choose **Import from USB**. Repeat for the other file if needed.
3. Wait until each imported file shows **Custom** before removing the stick. Enable the corresponding switch to hear it at the next ignition change.

To back up a sound, insert one writable USB stick containing an `HMI+` folder. Choose **Welcome sound file** or **Goodbye sound file** → **Export to USB**. This copies the selected factory or custom sound to `HMI+/Sounds/welcome.wav` or `HMI+/Sounds/goodbye.wav`. **Back up any existing file with the same name first.** Export replaces it. Wait for **Exported to USB** before removing the stick.

![Welcome sound file menu with import, export and factory restore](images/sound-options.png)

To undo one change, choose **Restore factory sound** in that file’s menu and wait for **Factory**. Custom sounds persist across restarts. Restoring stock startup or uninstalling HMI+ restores both originals.

## Start screen

> Tap **Export to USB** or **Import from USB** once. **Working…** appears immediately and the transfer controls become unavailable to prevent duplicate requests. When the total is known, the count shows completed items and total items (for example, **12/34**). Keep the USB stick connected and wait for the final result before removing it, retrying or rebooting.

Open **System settings → HMI+ → Customization → Start screen** while parked. Insert a USB stick and choose **Export to USB**. Wait for completion, then save an untouched copy of the entire export on your computer.

![Start screen export and import controls](images/startscreen.png)

For the 1560 × 700 CUPRA display, open `HMI+/Startscreen/se/mqb37/sop2/1560X700/`. The folder names select the brand.

| Folder | Artwork |
| --- | --- |
| `00_Style` | SEAT |
| `01_Cupra` | CUPRA |

Each folder contains 12 startup frames (`WELCOME_10_STEP1_01.png` through `_12.png`) and five transparent Beats overlays (`01_LOGO_BEATS_08.png` through `_12.png`). The sound-system setting determines whether the overlays appear near the bottom of the screen.

1. Edit the existing images in your brand’s folder. Keep all 34 files, their exact names and original dimensions. Save non-interlaced **8-bit RGB or RGBA PNGs** and preserve overlay transparency. The sequence uses fixed timing and accepts PNG frames only.
2. Reinsert the stick and choose **Import from USB** on the same screen. Missing or invalid images cancel the import without applying changes.
3. Wait for success, then fully reboot the head unit. To restore the original artwork, repeat the import with the untouched export.

## Skin resources

> Tap **Export to USB** or **Import from USB** once. **Working…** appears immediately and the transfer controls become unavailable to prevent duplicate requests. When the total is known, the count shows completed items and total items (for example, **12/34**). Keep the USB stick connected and wait for the final result before removing it, retrying or rebooting.

Open **System settings → HMI+ → Customization → Skin resources**. Use **Select skin** to choose one of the installed skins. The list depends on your unit. Changes to `skin0` can affect other skins because it contains shared artwork.

![Select skin with skin2 highlighted](images/skin-selector.png)

1. Choose **Export to USB** and wait for completion. For example, selecting `skin2` creates `HMI+/Resources/skin2/`. Back up that entire folder before editing.
2. Edit existing PNGs in `images/` at their original dimensions. Keep every filename and folder in place. Leave `images/manifest.json` intact and keep the other exported files in their original formats.
3. Reinsert the USB stick, select the **same skin** and choose **Import from USB**. HMI+ rebuilds `images.mcf` automatically and applies the changes to that skin only. Wait for success before fully rebooting the head unit.

![Skin resources showing the USB folder for skin2](images/skin-resources.png)

**Finding images** — The export uses recovered factory paths where available. Compiler-generated names appear under `_generated`. Images without a known name appear under `_by_id`, including on unrecognized skin variants. The manifest lists alternative names for the same image.

**Keep the original export.** A custom skin can prevent the interface from starting even if its files pass the import checks. To revert while the menu is accessible, import the original folder and reboot. If you changed `skin2/viewhandler.jar`, restore the factory copy before updating HMI+.

## Supported languages

HMI+ uses the language selected in **System settings → Language**. HMI+ supports **14 languages** — Bulgarian, Croatian, Danish, Dutch, English, French, German, Italian, Polish, Portuguese, Romanian, Russian, Spanish and Ukrainian.

If a translation is unavailable, HMI+ displays the text in English. Some Ukrainian navigation and CarPlay labels use English.

## Vehicle support and compatibility

HMI+ supports **SEAT and CUPRA LG MOI3** units on `MQB37_SE_HIGH_EU` with HMI `H42.325.153` and firmware **1988 or 1989**. Volkswagen, Škoda and Audi use different interfaces.

- **Vehicle data varies by car.** Engine type, equipment, coding and other vehicle modules affect which readings reach the infotainment system. Missing data can show `--`; hide unavailable pages in **Display & tiles**.
- **Measured tyre pressures require Direct TPMS.** Indirect tyre monitoring does not provide per-wheel pressure readings.
- **TPMS battery life requires patched TPMS firmware** that forwards sensor battery life to the BAP channel.
- **The second navigation map depends on the navigation app.** HMI+ cannot show a cluster map that the app does not supply.
- **Waze** displays its own ETA card on the cluster and Navigation tile. HMI+ cannot hide it.

See [Known issues](README.md#known-issues) for connection and restart troubleshooting.
