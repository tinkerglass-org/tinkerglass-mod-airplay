# AirPlay (`airplay`)

An AirPlay receiver for the DJI Goggles 3 (firmware 01.00.1600) with [tinkerglass](https://github.com/tinkerglass-org/tinkerglass).
An iPhone, iPad or Mac mirrors its screen to the goggles; the goggles' hardware decoder (H.264, and H.265 when the sender uses it)
shows it on the video plane. Video only: there is no sound.

**Status: beta.** Mirroring from an Apple device to the Goggles 3 works, with both H.264 and H.265 on the hardware decoder (checked by the author on firmware 01.00.1600). What has not been
tried is under [Limits](#limits).

| Select Aircraft | Instructions while the receiver waits |
|---|---|
| ![AirPlay in DJI's Select Aircraft list](docs/screenshots/select-aircraft.png) | ![The instruction card](docs/screenshots/instructions.png) |

## Use

1. Bring up the goggles' network with the Network mod (hotspot, or join the network of your Apple device). The receiver turns the
   Network mod's mDNS responder on itself, so nothing else has to be switched on.
2. On the goggles open the Select Aircraft list (Status → Switch). **AirPlay** is the last row; choose it. An instruction card appears
   and stays until a session starts; the row stays marked while the receiver runs. Choosing an aircraft stops the receiver.
   More → tinkerglass → Mods → AirPlay has the same switch.
3. On the Apple device: Control Center → Screen Mirroring → **tinkerglass** (the setting `name`, default `tinkerglass`).
4. While a client mirrors, the UI is hidden. **Back** ends the session; the receiver goes on waiting and the card comes back.

The card says when Wi-Fi is not active. It is an overlay: it takes no button and is hidden while a menu is open.

Settings: `name` (what the Apple device lists) and `hevc` (accept H.265). They apply the next time the receiver starts.
Status: the mod's page and Home show *Ready* or *Mirroring*; the log is `run/airplay/airplay.log` (the web app's Logs tab).

## Security

What the mod changes on the goggles and what has been tried on hardware: [docs/safety.md](docs/safety.md).

The receiver has no PIN or password and listens on every network interface while it runs: anyone on the same network can send their screen to
the goggles, and a new client takes the screen from the one that has it. Use it on a network you trust, or on the goggles' own hotspot with
a changed password. The pairing key (`ed25519.key`, 32 bytes) is in the mod's data folder in plain text, readable by any process on the goggles.
Wi-Fi shares 2.4 GHz with the drone's link: do not use it in flight.

## How it works

| Path | What |
|---|---|
| [src/aircraft.c](src/aircraft.c) | preload: the AirPlay row in Select Aircraft, by wrapping four exported functions of DJI's UI (as `aircraft_list` does; class map in the `analog` mod's `RE-aircraft-switch.md`); a press leaves a launch request for core.menu. Only on the build 38460 (firmware 01.00.1600) |
| [src/main.c](src/main.c) | the program `airplay`: `toggle [start\|stop]`, `up`, `down`, `status`, `run` and `probe`; the receiver, the GUI lease, Back |
| [src/decode.c](src/decode.c) | one decoder process for each stream size and codec: the decoder cannot be closed on this firmware, so a new size ends the process |
| [src/guide.c](src/guide.c) | the instruction card, published as core.display's overlay card while no session runs |
| [src/uxplay/](src/uxplay) | the AirPlay protocol: UxPlay's `lib/` (pairing, FairPlay, RTSP, mirroring stream) |
| [src/vid/](src/vid) | PC Display's decoder and display output (copied through the Jellyfin mod) |
| [src/plist/](src/plist) | the part of libplist's API the protocol code uses (binary read and write, XML write) |
| [src/ossl/](src/ossl), [src/crypto.c](src/crypto.c) | OpenSSL's API as stubs that call the firmware's own `libcrypto.so` (Android 9's BoringSSL; Ed25519 and X25519 through its plain functions) with `dlopen`, because a mod may link only libc, libdl, libm and liblog. `airplay probe` says whether the library has every function |
| [src/dnssd.c](src/dnssd.c), [src/announce.c](src/announce.c) | the `_airplay._tcp` and `_raop._tcp` records, registered with the Network mod's mDNS responder through `tg_mdns.h` |
| [assets/](assets) | the picture of the row (`gen_tile.py` draws `tile.rgba`; standard library only) |

Why UxPlay: it is the maintained open receiver with AirPlay 2 mirroring, H.264 and H.265, and its protocol code (`lib/`) is separate from its
GStreamer renderers, which are left out. RPiPlay is unmaintained and has no H.265; shairport-sync is audio only.

## Limits

- **No sound.** Audio packets are accepted and dropped. Bluetooth headphones would go through the headphones mod.
- **Stream sizes.** Streams up to 1920 on each side are passed to the decoder; how the display output scales a size other than the panel's
  (an iPhone held upright sends a tall picture) has not been tried.
- **The row.** Its interplay with the `analog` and `aircraft_list` mods is untried. On any firmware other than 01.00.1600 it is not added.
- **mDNS.** No probing: two receivers of one name on a network are not noticed. The name needs the Network mod's responder, which this mod
  starts (and stops again on exit if it started it).
- **Needs** SDK 1.10.0 and core.network 1.0.0 (`tg_mdns.h`), which come with the next tinkerglass release.

## Developing

In a tinkerglass checkout (`nix develop` gives the NDK, Node and pnpm; the mod is checked out in `mods/airplay`):

```sh
pnpm tg dev build --only=airplay
pnpm tg dev check airplay --target=g3
node_modules/.bin/tsx --test --import=./host/leftovers.ts mods/airplay/test/airplay.test.ts   # on Linux (or tg dev test)
pnpm tg dev push airplay --yes --no-boot-start     # with goggles; a restart brings back the stock ones
```

`assets/gen_tile.py` redraws the row's picture; `test/guide_test.c [file.ppm]` renders the instruction card on the host.

## Publishing to the marketplace

1. **Add the repository topic:** in your GitHub repository's **About** settings, add the topic `tinkerglass-mod`. The mod proxy and CLI reject repositories without it.
2. **Keep [`.github/workflows/ci.yml`](.github/workflows/ci.yml):** it runs tinkerglass's reusable `mod-build.yaml` on pushes/PRs and `mod-release.yml` on `v*` tags (pinned to a `tinkerglass-org/tinkerglass` commit SHA).
3. **Tag a release:** set `"version"` in `mod.json` to a plain SemVer version (no prerelease suffix), commit, and push a matching `v<version>` tag:

   ```sh
   git tag v0.1.0
   git push origin main v0.1.0
   ```

   CI validates `mod.json`, builds `tinkerglass-mod.zip` (including any `web.panel`), attaches a GitHub Actions build-provenance attestation, publishes the GitHub release, and announces it to `https://api.tinkerglass.org`.
4. **Get listed:** open a [Mod review](https://github.com/tinkerglass-org/tinkerglass-mods/issues/new?template=mod-review.yml) issue in tinkerglass-mods with the release link.

### Trust and visibility

By default, the tinkerglass web app and CLI only list and install mods built in `tinkerglass-org` or attested by tinkerglass maintainers.

- Anyone can test or install third-party mods immediately by enabling **Developer mode → Show and install untrusted mods** in the web app (or passing `--allow-untrusted` to `./tg mod`).
- A maintainer attests a release after reviewing it; request that in [tinkerglass-mods](https://github.com/tinkerglass-org/tinkerglass-mods).
- Mods can also be added to the [`tinkerglass-org`](https://github.com/tinkerglass-org) GitHub organization on request so their releases are trusted by default.

## Further reading

- [Writing a mod (`docs/mods.md`)](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/mods.md) — `mod.json` schema, rules for code inside `dji_glasses`, web panels, contracts, and the hub
- [Home and status files (`docs/mods.md#home`)](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/mods.md#home) — cards, pills, footer, and logs
- [Local mod development (`docs/dev.md#local-mod-checkouts`)](https://github.com/tinkerglass-org/tinkerglass/blob/main/docs/dev.md#local-mod-checkouts) — toolchain setup, live web panels, and testing
