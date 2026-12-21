# How MOI3 vehicle data reaches HMI+ tiles

This is what we traced on the Cupra e-Hybrid with MOI3 H42.325.153. The firmware already supplies vehicle data to its own screens. HMI+ reads selected values from those interfaces and displays them in custom tiles.

## From the vehicle to the tiles

![Original MOI3 systems graph showing vehicle networks, head-unit data services and the HMI+ tile feed](images/head-unit-data-paths.png)

1. **Vehicle to head unit.** The vehicle gateway and head-unit MCU forward selected messages. The head unit decodes CAN payloads and BAP indications. Vehicle Ethernet has a separate receive path.
2. **Head unit to factory HMI.** The firmware exposes decoded values through DSI callbacks, RSI services and ASL APIs. These interfaces carry data such as engine speed, temperatures, gear and tyre pressure, with units and availability flags where the source provides them.
3. **Factory data to HMI+ tiles.** Visible pages read vehicle values from the read-only `TileFeed`. Visible tile pages request the signals they display. The tile applies the source's units and handles unavailable data. Some pages can keep the last valid value during a gap, using its original timestamp.

The diagram records the November trace. Green marks interfaces used by custom dials, blue marks separate capture paths, and dashed lines mark links that needed verification.

<details>
<summary>Editable Mermaid graph</summary>

```mermaid
flowchart TD
    subgraph VEHICLE["Vehicle networks"]
        ECU["Vehicle ECUs"] --> A["A · Vehicle CAN"]
        A -.-> GW["Vehicle gateway"] -.-> MCU["Head-unit MCU / transport"]
        ETH["Vehicle Ethernet"]
    end
    subgraph HU["Head unit · native software"]
        B["B · IPC receive"] --> ROUTER["Local IPC router<br/>Type and ID selection"]
        B --> SNAP["Retained MCU batch<br/>Before local selection"]
        ROUTER --> CAN["C · CAN payloads, type 5<br/>Signal decoders and caches"]
        ROUTER --> BAP["D · BAP indications, type 1<br/>Module processors and caches"]
        CAN & BAP --> RSI["RSI mappings and services"] & DSI["DSI providers / Java bridge"]
        VECTOR["Vector Ethernet receiver<br/>Separate capture"]
        B -.-> RX["Gateway_77 (0x3EA)<br/>Live receiver still needed"]
    end
    MCU -.-> B
    ETH --> VECTOR

    subgraph JAVA["Java HMI"]
        RSI_CLIENT["RSI · RsiAccess<br/>G-meter · HV battery SoC"]
        CALLBACK["DSI · VehicleStates callbacks<br/>12 V supply · Gearbox oil temperature"]
        ASL_API["ASL · CarTires<br/>Tyre pressure"]
        ASL["Factory application logic"]
        SCREEN["Factory screens"]
        INPUT["NativeTileSignals<br/>Normalized drive torque"]
        FEED["SignalBook → TileFeed<br/>Validity · units · freshness"]
        TILES["Custom dials and tiles"]

        RSI_CLIENT & CALLBACK --> ASL
        ASL --> ASL_API & SCREEN
        RSI_CLIENT & CALLBACK & ASL_API --> FEED --> TILES
        INPUT -.-> FEED
    end
    RSI --> RSI_CLIENT
    DSI --> CALLBACK
    RX -.-> INPUT

    classDef pending fill:#fff3cd,stroke:#9a6700,color:#222;
    classDef capture fill:#e1efff,stroke:#2862a0,color:#222;
    classDef active fill:#daf5df,stroke:#237a38,color:#222;
    class RX,INPUT pending;
    class ETH,SNAP,VECTOR capture;
    class RSI_CLIENT,CALLBACK,ASL_API,FEED,TILES active;
```

</details>

## The interfaces in the graph

| Term | What it does on this firmware |
| --- | --- |
| **ECU, gateway and MCU** | An ECU is an electronic control unit, such as the engine controller. The vehicle gateway forwards selected traffic between networks. The head unit's microcontroller (MCU) receives vehicle messages and passes selected payloads to the head-unit software. |
| **CAN and BAP** | CAN is the vehicle bus that carries frames. BAP is a display and control protocol used by vehicle functions to exchange structured messages, such as a tyre-pressure status update. The native software can receive an individual BAP indication after it has been unpacked from the bus traffic. |
| **IPC and CarIF** | IPC is inter-process communication. At the head unit, the native car-interface software (CarIF) receives payloads over the internal transport, dispatches them to decoders and keeps decoded values in memory. KIPC is the kernel-backed IPC transport used by native services. The graph's retained batch shows one point where delivered messages can be observed before local dispatch. |
| **DSI** | The service interface connecting native providers to Java HMI code. Providers send typed updates to listeners. `DSICarVehicleStatesListener`, for example, receives vehicle-state objects with engine speed or gearbox oil temperature. An update can carry an availability or validity flag alongside the value. |
| **ASL** | The factory Java application layer. Its client APIs expose values in a form that screens can use. Factory logic can take a DSI update and publish a narrower attribute such as `CarTires.CurrentRDKWheelPressures`. A tile can subscribe to that attribute and use the same units and wheel ordering as the factory UI. |
| **RSI and VIWI** | The firmware's resource-based service interface and the web-style API used to expose those resources. Instead of a Java callback object, a client can read or subscribe to a named resource, such as the boardnet battery voltage indication. The Service Registry hosts and routes the service traffic. Native mappings choose which decoded values appear in each resource. |
| **SignalBook and TileFeed** | The HMI+ bridge. `SignalBook` records the readings and their state, and `TileFeed` gives a visible page a read-only snapshot of the exported signals. The tile chooses how to format or display each reading. |

A signal can reach the HMI through more than one interface. The path depends on where the firmware publishes it and which contract supplies the units and validity needed by the page. A retained MCU batch confirms what the head unit received during that sample. A service response confirms what that interface exposed. A live tile check verifies the complete display path.

## Three examples from the firmware

- **Engine RPM via DSI.** Native code decodes the engine display-speed signal in `Motor_04`. The corresponding `DynamicVehicleInfoHighFrequent.engineSpeed` callback reaches the Java HMI, where the Performance tile can use it.
- **Tyre pressure via DSI and ASL.** The native tyre-pressure processor decodes a BAP actual-pressure indication. The factory software passes it through `DSICarComfort.updateRDKTireDisplay`, then exposes the current wheel pressures through ASL `CarTires`. The HMI+ Tyres page uses that same attribute and formats each wheel in bar, psi or kPa according to the supplied unit.
- **Battery readings via RSI.** The native RSI mapper takes 12 V boardnet voltage from `BEM_02.BEM_UBDM`. The high-voltage battery state of charge comes through a separate BAP `HybridChargeLevel` status and is reported as a percentage. These feed the Electrical and Energy displays respectively.

## The most useful data sources

| Data | Firmware source | What we established |
| --- | --- | --- |
| Engine RPM and gearbox oil temperature | DSI vehicle-state updates, with RPM in `DynamicVehicleInfoHighFrequent` and gearbox temperature in `DynamicVehicleInfoMidFrequent` | The Performance tile uses both. RPM callbacks and the basic tile bridge were confirmed on the head unit. Gearbox temperature was also observed through RSI. |
| Boost and engine output power | Named RSI propulsion indications, with DSI fallback on the original pages | The firmware exposes pressure and power fields. The dedicated RSI pages use the reported units. Availability varies with vehicle state and configuration, and some trial readings stayed at zero. |
| Vehicle speed, acceleration and steering | RSI driving-state resources, plus a separate DSI real-speed field | Live captures showed speed, acceleration, yaw and steering changing together. The G-meter and steering pages use these data. The real-speed dial checks the DSI value's validity and uses its reported km/h or mph. |
| Current and recommended gear | RSI gearbox indications | Current gear changed during the survey. The gear page can show a shift recommendation when both the engaged gear and recommendation are usable. |
| Oil and coolant temperature | ASL `CarOffroadAPI`, backed by factory vehicle services | The temperature pages use the factory attributes. We found two oil-temperature messages in retained BAP samples and a populated native coolant cache. |
| Per-wheel tyre pressure | BAP tyre status → DSI tyre-display update → ASL `CarTires` | Actual wheel pressures reached the HMI in the live trial. We also observed a target pressure. Each channel has its own availability checks. |
| 12 V voltage and HV state of charge | RSI boardnet and battery indications, with a DSI fallback for boardnet voltage | Both values were observed on the Cupra. The Electrical page uses low-voltage supply voltage. The Energy page uses the high-voltage battery's charge percentage. |
| Trip and electrical consumption | RSI driving statistics, with factory board-computer and range-model sources elsewhere in the HMI | The drive snapshots showed changing trip values and electrical indications. The source unit distinguishes power in kW from distance-based consumption in kWh/100 km. Remaining litres and usable kWh use separate DSI range-model attributes whose live delivery still needs verification. |
| Combined hybrid drive torque | Native `Gateway_77` torque data and a separate `Motor_Code_01` multiplier | Saved captures exposed signed torque candidates. The simulator displayed positive, negative and valid zero readings and cleared expired data. In one saved replay, 22 torque records qualified, with zero timely torque/multiplier pairs for Nm display. |

The real-unit trial confirmed the tile feed with live RPM, battery voltage and per-wheel pressure callbacks. Availability still depends on what the vehicle and its firmware publish.

The tile feed carries the value, unit, validity and receipt time where available. A page refresh can reuse a reading without renewing its timestamp. Some factory subscriptions report changes only, so a quiet callback stream can leave a last-known value. Torque and some other readings have dedicated freshness rules. A zero is shown when the source reports it as a valid value.

## How we looked for more data

1. **Traced what the firmware already publishes.** We started with factory Java listeners, ASL attributes and RSI mappings, then followed selected values back to their native producers. This connected 12 V voltage to `BEM_02`, HV state of charge to a BAP battery status, and tyre pressure to the factory display path. It also exposed gaps. The inspected `Motor_04` decoder skips the numeric oil-pressure field, and a Java oil-pressure flag supplies no pressure measurement.
2. **Compared live readings in different vehicle states.** We sampled parked, reversing and moving conditions and checked a separate engine-running pass. The results confirmed changing dynamics, gear, temperatures, charge level and trip readings. The initial moving run was in electric operation, so zero combustion RPM was consistent with the car's state. Some performance fields remained static or unavailable in the sampled conditions.
3. **Looked upstream in retained MCU batches and native caches.** These reads found delivered CAN and BAP payloads, oil-temperature messages and combined hybrid torque candidates beyond the regular tile feeds. A retained batch can be overwritten between reads, and rereading a cache gives no new receipt time. That limited torque freshness and multiplier coverage. The dial passed in the simulator, with reliable on-car delivery still open.
4. **Checked Ethernet and diagnostic routes.** Passive Vector captures identified lane and positioning data, including OCU satellite-count fields. They yielded no verified engine or tyre-temperature feed. Diagnostic testing obtained replies from the head unit. The reported tyre temperatures seen in the owner's external diagnostic tool still had no demonstrated path into the infotainment firmware. We did not establish direct engine-ECU measurement access from MOI3, full physical CAN coverage, or direct enumeration of the Java DSI providers.

## What remains open

- **Drive torque.** Check live receipt cadence and the availability of fresh, coherent torque and multiplier pairs. The display can show normalized torque when it has fresh torque data alone.
- **Tyres and wheels.** Per-wheel tyre temperature and individual wheel speed still have no verified live HMI source for the tiles. The retained navigation wheel values are pulse counts with unverified freshness.
- **Engine and high-voltage measurements.** Numeric oil pressure, intake-air temperature, high-voltage battery voltage, signed pack current and pack temperature remain unverified through the HMI. Existing oil-level and charge-percentage displays measure different quantities.

## Where to find the tile wiring in this repository

- [LiveTileSource.java](../Tools/hmi-local/overlay/performance/src/moi3/performance/LiveTileSource.java) connects visible tiles to vehicle readings.
- [VehicleReadings.java](../Tools/hmi-local/overlay/performance/src/moi3/performance/VehicleReadings.java) handles display values and units.
- [Extending HMI+](EXTENDING.md) explains how to add a page and check its behaviour.
