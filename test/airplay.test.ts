// The mod's host tests: the plist code (src/plist, which reads what comes from the network), the manifest, and
// that the contract has what the sources use.
import assert from "node:assert/strict";
import { execFileSync } from "node:child_process";
import { mkdirSync, readFileSync, rmSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { hostC, linuxC } from "../../../host/testing.ts";
import { validateManifest } from "../../../host/core/src/mod/manifest.ts";
import { tmpDir } from "../../../host/leftovers.ts";

const { after, test } = hostC;

const HERE = dirname(fileURLToPath(import.meta.url));
const ROOT = resolve(HERE, "..");
const TMP = tmpDir("airplay-");
after(() => rmSync(TMP, { recursive: true, force: true }));

test("plist: binary round trip, XML output, hostile input", () => {
  const bin = join(TMP, "plist_test");
  execFileSync("cc", ["-O1", "-Wall", "-Wextra", "-Werror", "-std=gnu11", "-o", bin, join(HERE, "plist_test.c"), join(ROOT, "src/plist/plist.c")]);
  assert.equal(execFileSync(bin).toString().trim(), "ok");
});

linuxC.test("guide: the instruction card draws inside its frame, with a note when there is no Wi-Fi", () => {
  const REPO = resolve(ROOT, "../..");
  const bin = join(TMP, "guide_test");
  execFileSync("cc", [
    "-DTG_HOST", "-O1", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-Wno-format-truncation", "-std=gnu11",
    "-I", join(REPO, "device/sdk"), "-I", join(REPO, "device/runtime/common"), "-I", join(REPO, "device/lib/ui"), "-I", join(ROOT, "gen"), "-I", join(ROOT, "src"),
    "-o", bin, join(HERE, "guide_test.c"), join(ROOT, "src/guide.c"), join(REPO, "device/lib/ui/ui.c"), join(REPO, "device/lib/ui/draw.c"),
    join(REPO, "device/runtime/common/tgc.c"), "-lm", "-lpthread",
  ]);
  const root = join(TMP, "root");
  mkdirSync(join(root, "data/tinkerglass/log"), { recursive: true });
  mkdirSync(join(root, "data/tinkerglass/run"), { recursive: true });
  const out = execFileSync(bin, [], { env: { ...process.env, TG_ROOT: root, TG_UI_FONTS: join(REPO, "device/lib/ui/font") } }).toString();
  assert.equal(out, "inside=1 outside=0 text_rows=1\nok\n");
});

const manifest = validateManifest(JSON.parse(readFileSync(join(ROOT, "mod.json"), "utf8")));
const contract = JSON.parse(readFileSync(join(ROOT, "contract.json"), "utf8"));

test("mod.json: the receiver is a toggle whose state file is the status file the receiver writes", () => {
  const entry = manifest.menu?.find((m) => m.run === "airplay");
  assert.deepEqual([entry?.kind, entry?.args], ["toggle", ["toggle"]]);
  assert.equal(entry?.state, `airplay/${contract.airplay.status_file}`);
  assert.deepEqual(manifest.platforms, { zv902: "1.0.1600" });
});

test("contract: every value of the airplay block is used by a source file", () => {
  const sources = ["src/main.c", "src/decode.c", "src/guide.c", "src/announce.c", "src/dnssd.c", "src/aircraft.c"].map((f) => readFileSync(join(ROOT, f), "utf8")).join("\n");
  for (const key of Object.keys(contract.airplay).filter((k) => !k.startsWith("$"))) {
    const macro = `TG_AIRPLAY_${key.toUpperCase()}`;
    assert.ok(sources.includes(macro), `${macro} is not used`);
  }
});
