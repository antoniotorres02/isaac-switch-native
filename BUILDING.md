# Building the native host from your own copy of the game

**To just build it, follow [GUIDE.md](GUIDE.md):** one Docker command does all of
this. What follows is the same work by hand, for development or to see what each
step does.

This is the exact sequence that produced the PC executable and the Switch NRO
described in [DESIGN.md](DESIGN.md). Every artifact stays under the ignored
`build/` folder: never commit or share the executable, the lifted C, the
memory image, the game files or the NRO.

The commands are run from the repository root on x86-64 Linux. Shell
variables used throughout:

```sh
R=$PWD                                   # this repository
U=$R/build/browsing-port/repo            # upstream checkout
V=$R/build/browsing-port/venv            # its Python environment
GAME="$HOME/.local/share/Steam/steamapps/common/The Binding of Isaac Rebirth"
```

## 1. Requirements

- **The game**: your own purchased copy of The Binding of Isaac: Rebirth with
  Repentance+, at a version listed as supported in [versions/](host/versions/README.md)
  (today **v1.9.7.20**), and its executable in the form described in step 2.
  Every address used here is tied to that exact binary.
- Python 3.12+ (pypcode 4.0.1 requires it), Git, GCC, GNU patch, Docker.
- Neither Ghidra nor Emscripten: the function list Ghidra finds is stored per
  version in `versions/<version>/functions.txt`, and `upstream_steps.py` does
  the part of upstream's web build the native one needs. Ghidra 12.1.2 is needed
  only to add a new game version (versions/README.md).
- PC build libraries (Debian/Ubuntu names): `libglfw3-dev libegl-dev
  libgles-dev libopenal-dev`.
- Disk: the measured footprint was 2.0 GB for upstream's `output/`, 1.1 GB for
  its `.scratch/` (the game bundle) and 2.8 GB for `build/browsing-native/`
  (all profiles plus test runs).

The pinned versions are also recorded in [upstream.json](upstream.json).

## 2. The executable

The pipeline reads the game's executable as a plain Windows PE image, the same
input the-browsing-of-isaac expects (`tools/isaac-ng.unpacked.exe`). Its
SHA256 has to be the `pe.sha256` of a supported version in `versions/` (for
v1.9.7.20, `b29ce1c1929fa263e492ed4131416f43253b71428693c59bb52926785fd79ace`).
A different file will not work.

**This project contains no game code or data, and no tool for removing the
game's copy protection.** Whether and how you obtain that image from your own copy
is your decision and your responsibility under the law that applies to you; check
it first. If you choose to, `build_all.py --steamless` runs
[Steamless](https://github.com/atom0s/Steamless) (a third-party tool by atom0s,
CC BY-NC-ND 4.0, that you download yourself) on a copy of Steam's `isaac-ng.exe`;
see "The executable" in [GUIDE.md](GUIDE.md).

```sh
sha256sum /path/to/isaac-ng.unpacked.exe   # v1.9.7.20: b29ce1c1929f…
```

## 3. Upstream checkout

```sh
git clone https://github.com/xreamm1/the-browsing-of-isaac "$U"
git -C "$U" checkout 22be498c60aad2f8abcf010cd408422385fb58a3
python3 -m venv "$V"
"$V/bin/pip" install pypcode==4.0.1 capstone pefile brotli pillow
mkdir -p "$U/tools"
cp /path/to/isaac-ng.unpacked.exe "$U/tools/isaac-ng.unpacked.exe"
```

pypcode must be **4.0.1**, not the 3.3.3 upstream documents (see
[DESIGN.md](DESIGN.md#corrections-to-the-upstream-pipeline)).

Apply the version's overlay: the changes upstream's scripts need for this
executable, including the hash its PE toolkit expects:

```sh
for f in "$R"/host/upstream-patches/*.patch \
         "$R/host/versions/1.9.7.20/upstream.patch"; do
  patch -d "$U" -p1 < "$f" || break
done
```

The first ones apply to every version. `upstream-patches/0001` lets the lift
cut its work into small parts (`ISAAC_LIFT_BUCKETS_PER_PART`), because a worker's
memory grows with every part of the executable it lifts. One worker lifting
everything reached 12.5 GB.

Lua 5.3.3, extracted by hand (upstream's `lua_build.py` fails to extract it):

```sh
cd "$U/tools"
curl -sSLO https://www.lua.org/ftp/lua-5.3.3.tar.gz
echo "5113c06884f7de453ce57702abaac1d618307f33f6789fa870e87a59d772aca2  lua-5.3.3.tar.gz" | sha256sum -c
tar -xzf lua-5.3.3.tar.gz
cd "$R"
```

## 4. Upstream pipeline

All of this runs inside the upstream checkout with its virtual environment
on the `PATH`:

```sh
cd "$U"
export PATH="$V/bin:$PATH"
```

**Function list**, from the version folder (it is what Ghidra's export would
give the steps below; see `functions_data.py`):

```sh
python "$R/host/functions_data.py" write \
  "$R/host/versions/1.9.7.20" output/recomp/export
```

(A maintainer adding a version runs the real Ghidra export instead, with
Ghidra 12.1.2 and Node.js 20+: `node scripts/recomp/export-all.mjs --stage all
--threads 8 --timeout 240 --heap 6G`, about 25 minutes.)

**Host tables, memory image and shims**:

```sh
for s in census/run_all.py host/boot_tables.py host/memimage.py \
         host/verify_memimage.py host/gen_shims.py; do
  python scripts/recomp/$s || break
done
python scripts/decomp/tools/build-pe-index.py
```

`gen_shims.py` regenerates `scripts/recomp/host/generated/shim_*` for our
executable, so `git status` in the upstream checkout afterwards shows those
files and `pe.py` as modified. That is expected.

**Function starts**, plus the 519 code pointers the lift would otherwise
miss (mod APIs need them):

```sh
python scripts/recomp/lift/prepare_starts.py
cp output/recomp/lift/starts_union.txt output/recomp/lift/starts_union.orig.txt
python "$R/host/extra_code_pointer_starts.py" \
  --exe tools/isaac-ng.unpacked.exe --starts output/recomp/lift/starts_union.orig.txt \
  > output/recomp/lift/extra_code_pointer_starts.txt
cat output/recomp/lift/starts_union.orig.txt output/recomp/lift/extra_code_pointer_starts.txt \
  | sort -u > output/recomp/lift/starts_union.txt
wc -l output/recomp/lift/extra_code_pointer_starts.txt   # 519
```

**Lift** (93 s here with 6 jobs; 38 units, 26,968 functions):

```sh
ISAAC_LIFT_BUCKETS_PER_PART=3 python scripts/recomp/lift/lift_parallel.py --jobs 6 \
  --exe tools/isaac-ng.unpacked.exe \
  --ghidra-functions output/recomp/export/functions.jsonl \
  --fragments-tsv output/recomp/export/recovered-functions.tsv \
  --imports output/recomp/census/imports.json \
  --shim-table output/recomp/host/shim-table.json \
  --va-file output/recomp/lift/starts_union.txt \
  --hand-written scripts/recomp/host/src/missing_fns.c \
  --dispatch auto --max-insns 100000 --split-va 0x30000 --trace-va \
  --out output/recomp/lift/gu --module lifted \
  --stats output/recomp/lift/gu/stats.json
python scripts/recomp/lift/patch_reentry.py --dir output/recomp/lift/gu \
  --exe tools/isaac-ng.unpacked.exe
```

**Patched units**. `upstream_steps.py patch` runs the first half of upstream's
`build_boot.py` (its source patches, `check_lifted.py`, `mkstubs.py`,
`mkdispatch.py`) without the WebAssembly compile, with `ISAAC_CALL_SLIM=0`,
which keeps the EIP spills that exception and `longjmp` resumption need. It
rewrites `gu/` in place: to run it again, lift again first.

```sh
python "$R/host/upstream_steps.py" patch .
```

This leaves the patched lifted units, `dispatch_tbl.c` and `stubs.c` in
`output/recomp/lift/gu`; the memory image is in
`output/recomp/host/isaac.segs.bin`.

**Game bundle and file index**. The bundle hard-links the Steam files. The
native host only reads them, but editing a file inside the bundle would edit
your Steam install too; break the links into copies if you plan to touch it.

```sh
python scripts/recomp/assets/bundle.py build "$GAME" .scratch/game-bundle
python "$R/host/upstream_steps.py" index .
cd "$R"
```

`upstream_steps.py index` writes `.scratch/game-dist/instance_index.json` the
way upstream's `ship.py` does: the list of game files the Switch build embeds.

## 5. Native PC build

```sh
python3 host/build_native.py --profile gl
```

Profiles:

| Profile | Use |
| --- | --- |
| `gl` | real GLES3 on EGL plus OpenAL Soft: the one to play with (`build/browsing-native/gl/isaac_native`) |
| `release` | no GPU (fake GL), for fast headless runs |
| `debug` | `-O1 -g` |
| `asan` | AddressSanitizer + UBSan |
| `switch` | the Nintendo Switch NRO (next section) |

The first build compiles the 38 lifted units of generated C and takes a
while; later builds only recompile what changed (`--no-lifted` skips the
lifted units entirely when their objects are up to date).

A quick headless check that boots to the starting room (build the `release`
profile first):

```sh
IN=$(python3 -c "print(''.join('%d:enter,' % f for f in range(120, 841, 40)))")
ISAAC_INPUT="$IN" ISAAC_MAX_FRAMES=2000 ISAAC_NATIVE_AUDIO=0 ALSOFT_DRIVERS=null \
  build/browsing-native/release/isaac_native \
  "$U/output/recomp/host/isaac.segs.bin" "$U/.scratch/game-bundle" main
```

The scripted Enter presses start a run. The log should then reach
`Room 1.2(Start Room)` and show the game tick advancing. Without them it stays
in the menus with `tick 0`. To play on PC, see [PLAYING.md](PLAYING.md#playing-on-pc).

## 6. Switch NRO

```sh
docker pull devkitpro/devkita64@sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282
python3 host/build_native.py --profile switch
```

The script re-runs itself inside that pinned devkitA64 image, without
network, compiles everything for the Cortex-A57 and writes
`build/browsing-native/switch/isaac-repentance-ns1-recomp.nro` (title "ISAAC REPENTANCE+
NS1 RECOMP", with `isaac.segs.bin` and `instance_index.json` in its RomFS). It
prints the NRO's SHA256 at the end. Installation is described in
[PLAYING.md](PLAYING.md#installing-on-the-switch).

To leave out everything that talks to Steam (Cloud sync, QR sign-in, the ownership
check and the network code behind them), add `--no-steam`. The NRO goes to
`build/browsing-native/switch-nosteam/`; see
[STEAM-CLOUD.md](STEAM-CLOUD.md#building-without-steam).

## 7. Testing on hardware (developers)

The runs in [DESIGN.md](DESIGN.md#measured-results) used the repository's
test tools over the network (Sphaira's nxlink in Application mode; `nxlink`
is devkitPro's client, kept here in `build/sdk-tools/`):

```sh
python3 tools/probe_switch_nxlink.py --address <switch-ip>
python3 tools/run_switch_tests.py --address <switch-ip> \
  --nro build/browsing-native/switch/isaac-repentance-ns1-recomp.nro --nxlink build/sdk-tools/nxlink \
  --graphics --audio --return-to-sphaira --timeout 600
```

`--nro-args="--mods --no-script --frames 6000"` passes extra arguments to the
NRO: mount the mods, leave the game to the pad (driven remotely with
sys-botbase through `tools/switch_botbase.py`) and run for 6,000 frames. Test
runs always use `sdmc:/switch/isaac-recomp/saves-autotest/`, never the
player's saves. Probe nxlink with the UDP discovery tool above before sending;
never probe it by opening a TCP connection and closing it without completing
the protocol, because Sphaira's receiver then waits for a transfer that never
comes.

Benchmarks use the same transport: `tools/bench_native.py switch <scenario>`
sends the NRO with `--bench` and reads its `BENCH` line (see
[DESIGN.md](DESIGN.md#performance)). `build_native.py --tag NAME` builds a
variant in `build/browsing-native/<profile>-NAME/`. `--lift-flags`,
`--host-flags` and `--ld-flags` add compiler and linker flags to it, and
`--patches-upto N` builds a reference with only the first N patches (use it
with `--out`).
