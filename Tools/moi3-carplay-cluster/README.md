# Apple CarPlay maps

Choose **Apple CarPlay** for the cluster, the Home navigation tile, or both under **System settings → HMI+ → Navigation & maps**. The Home tile returns to native navigation if its CarPlay feed stops updating. See the [CarPlay settings guide](../../FEATURES.MD#carplay-cluster-map) for layout controls and reconnect instructions.

When CarPlay video stops, the cluster returns to native navigation. The secondary display stays available for reconnects while CarPlay is selected. Cluster takeover waits for fresh video from the phone.

## Build dependencies

Use an AArch64 Linux toolchain targeting glibc 2.23 or older with libraries from the supported target firmware. The supervisor needs curl 7.61.0 and json-c 0.12 development headers. The Home tile needs OpenMAX IL 1.1.2 headers, the Wayland IVI application protocol source and client header, and Wayland, EGL and GLES2 headers. Set `OMX_HEADERS` and `WAYLAND` to the corresponding header and protocol directories, and supply any other SDK include paths through `CPPFLAGS`. See [Building HMI+](../../BUILD.md) for reference package and supplier file requirements.

## Contributors

- HMI+ integration by [keepdying](https://github.com/keepdying).
- Secondary display receiver, RTP sender, steering wheel input and renderer polling from [aslaniar/mib3-carplay-cluster](https://github.com/aslaniar/mib3-carplay-cluster).
- Video pacing and cluster handover from [blc1996/mib3-carplay-cluster](https://github.com/blc1996/mib3-carplay-cluster).
- Receiver activation and native route work by the MU1940 AltScreen and HMI+ contributors.
