# AirPlay (`airplay`)

An AirPlay receiver for the DJI Goggles 3 (firmware 01.00.1600) with [tinkerglass](https://github.com/tinkerglass-org/tinkerglass).
An iPhone, iPad or Mac mirrors its screen to the goggles; the goggles' hardware decoder (H.264, and H.265 when the sender uses it)
shows it on the video plane.

**Status: alpha. Nothing here has run on the goggles yet.** It builds (`tg dev build`, `tg dev check --target=g3`) and the plist code has
host tests. What has not been tried is listed under [Open items](#open-items).

## Use

1. Bring up the goggles' network with the Network mod (hotspot, or join the network of your Apple device) and turn its **mDNS** switch on.
2. On the goggles open the Select Aircraft list (Status → Switch). **AirPlay** is the last row; choose it. The row stays marked while
   the receiver runs. Choosing an aircraft stops it. More → tinkerglass → Mods → AirPlay has the same switch.
3. On the Apple device: Control Center → Screen Mirroring → **AirPlay** (setting `name`).
4. While a client mirrors, the UI is hidden. **Back** ends the session; the receiver goes on waiting.

Settings: `name` (what the Apple device lists) and `hevc` (accept H.265). They apply the next time the receiver starts.
Status: the page and Home show *Ready* or *Mirroring*; the log is `run/airplay/airplay.log`.

## Parts

| Path | What |
|---|---|
| [src/aircraft.c](../src/aircraft.c) | preload: the AirPlay row in Select Aircraft, by wrapping four exported functions of DJI's UI (as `aircraft_list` does; class map in the `analog` mod's `RE-aircraft-switch.md`); a press leaves a launch request for core.menu |
| [src/main.c](../src/main.c) | the program `airplay`: switch (`toggle`, `up`, `down`), the receiver, the GUI lease and Back |
| [src/decode.c](../src/decode.c) | one decoder process for each stream size and codec: the decoder cannot be closed on this firmware, so a new size ends the process |
| [src/uxplay/](../src/uxplay) | the AirPlay protocol: UxPlay's `lib/` (pairing, FairPlay, RTSP, mirroring stream) |
| [src/vid/](../src/vid) | PC Display's decoder and display output (copied through the Jellyfin mod) |
| [src/plist/](../src/plist) | the part of libplist's API the protocol code uses (binary read and write, XML write) |
| [src/ossl/](../src/ossl), [src/crypto.c](../src/crypto.c) | OpenSSL's API as stubs that call the firmware's own `libcrypto.so` through `dlopen` (a mod may link only libc, libdl, libm, liblog) |
| [src/dnssd.c](../src/dnssd.c), [src/announce.c](../src/announce.c) | the `_airplay._tcp` and `_raop._tcp` records, and their registration |

Why UxPlay: it is the maintained open receiver with AirPlay 2 mirroring, H.264 and H.265, and its protocol code (`lib/`) is separate from its
GStreamer renderers, which are left out. RPiPlay is unmaintained and has no H.265; shairport-sync is audio only.

## Open items

- **mDNS.** The receiver does not run a responder. It writes each service as a file in `run/network/mdns.d/` (format in
  [src/announce.h](../src/announce.h)); the Network mod's responder does not read them yet, so until it does the AirPlay name is **not
  announced** and the Apple device cannot find the receiver. (Planned: the responder takes those files; the receiver then needs nothing else.)
- **libcrypto.** Not checked on the goggles: `airplay probe` (run it on the goggles) says whether a `libcrypto.so` with every function the
  receiver needs loads. If not, the receiver stops at start and says so in its log.
- **Sound.** None: audio packets are accepted and dropped. Bluetooth headphones would go through the headphones mod.
- **Stream size.** Anything up to 1920 on each side is passed to the decoder; how the display output scales a size other than the panel's
  has not been tried (an iPhone held upright sends a tall picture).
- **The row.** It has no picture of its own (an empty one). Its look and the interplay with the `analog` and `aircraft_list` mods are untried.
- **Firmware.** Only the build 38460 (01.00.1600); on any other the row is not added.
- Wi-Fi shares 2.4 GHz with the drone's link: do not use it in flight.

## Developing

```sh
nix develop                                   # in the tinkerglass checkout: NDK r27, Node, pnpm
pnpm tg dev build --only=airplay --experimental
pnpm tg dev check airplay --target=g3
node_modules/.bin/tsx --test --import=./host/leftovers.ts mods/airplay/test/airplay.test.ts
pnpm tg dev push airplay --yes --no-boot-start     # with goggles; a restart brings back the stock ones
```
