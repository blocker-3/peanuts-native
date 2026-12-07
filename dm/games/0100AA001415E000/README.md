<!-- PEANUTS: new profile, provisional -->
# FINAL FANTASY VI (Pixel Remaster) (`0100AA001415E000`)

SQUARE ENIX CO., LTD. **Unity 2020.3.37f1** IL2CPP with FMOD, rendering with **NVN**, 64-bit. The version is the one in `Data/globalgamemanagers`; `main` also carries 2019.3.15f1 strings. SDK 14.3.0, from the SDK component strings (`NintendoSdk_nnSdk-14_3_0`, `NintendoSDK_NVN-14_3_0`). Modules `main`, `subsdk0` (`NintendoSDK_movie`) and `sdk`.

## Status

**Boots and plays on the system driver and on Turnip Duo v5.1; the tables are still the generated ones.** The game reaches the title screen, a new game and the opening story scenes at about 60 fps. Turnip 27.0.0-R2 draws noise on the Adreno 722 ([Tested on](#tested-on), [Open](#open)). The Android shader library translated 3,753 of 3,753 shaders (3,796 SPIR-V modules, valid for Vulkan 1.3). No controlled play and no session longer than 70 s have been done.

The profile is for version 458752, the update, which is a whole snapshot of the app: its RomFS has 2,535 files (1.29 GB). The dump folder has no control data, so the display version is `?`.

## Tested on

Retroid Pocket Duo (Adreno 722, Android 16), the game at v458752. Each session ran as a test app built with `-PnxApp=peanuts` ([NEW-GAME.md](../../../peanuts/docs/NEW-GAME.md) step 6) and a pack made by `scripts/pack_android.py` on Windows. The only input was A every 2 s (`DM_KEYS`), so controlled movement was not tested. The only `[RED]` lines on every driver were the standing `mtl_*` stubs and one ADPF pipeline session that fell back to a plain one.

| Driver | Sessions | Result |
|---|---|---|
| Qualcomm Adreno system driver (build 061cb3b5d1) | 63 s, about 3,400 frames | title screen, a new game and the opening story scene, map and text drawn; median 59.9 fps, 60.0 in steady state, p95 frame time 18.72 ms, 73 long frames, the worst 324 ms; footprint 980 to 1,387 MiB, 396 MiB of GPU memory; 26 pipelines made in the background during play (no prewarm seed); no crash and no abort. `log_digest.py` flagged six frames that the game's own threads held for 200 ms or more while the GPU was idle ([a fixed-step mode chosen by a frame limit](../../../docs/reference/frame-rate.md#a-fixed-step-mode-chosen-by-a-frame-limit-catches-up-until-the-frame-rate-collapses-android)) |
| Turnip 27.0.0-R2 (Mesa 27.0.0-devel, driver ID 18), picked in the launcher | about 70 s, about 4,200 frames | **the whole picture was noise** at 40 s and at 70 s: black, with horizontal rows of coloured pixels and a denser band of vertical streaks in the middle third. Otherwise as the system driver: median 59.9 fps, p95 frame time 18.74 ms, 84 long frames, eight catch-up stalls, no crash and no abort. The log flags nothing |
| Turnip Duo v5.1 (Mesa 27.0.0-devel, driver ID 18, a different Mesa commit from 27.0.0-R2's) | about 70 s, about 3,900 frames | the opening story scenes, drawn right; median 59.9 fps, p95 frame time 18.65 ms, 69 long frames, the worst 348 ms at 5 s, during the load; seven catch-up stalls, no crash and no abort |

So the noise goes with Turnip 27.0.0-R2 on the Adreno 722, not with this profile or the host.

## Builds

| Module | Build ID |
|---|---|
| `main` | `e77331aa7883b5886f853491d38d61ef` |
| `subsdk0` | `c781dd63daf0ddcdb9975da50a198f93` |
| `sdk` | `2aef2cffb104ee7c9e212fd2f4c731e9` |

`subsdk0` and `sdk` are the same builds as in [FINAL FANTASY (Pixel Remaster)](../01000EA014150000/README.md#builds).

## Shaders

- `shader_split.py` found 3,753 programs, with no `[RED]` line: 56 compute, 1 geometry, 1,850 pixel and 1,846 vertex.
- 3,742 come from the RomFS's Unity bundles and assets, and 11 are GLSLC outputs in `main`, the Unity player's own. They come from 23 containers. The largest is `shaders_assets_all.bundle` with 2,862 programs, followed by `unity_builtin_extra` (309), the `defaultlocalgroup_unitybuiltinshaders` bundle (242) and `unity default resources` (157).
- `shader_map.tsv` has 3,753 rows. `shader_facts.tsv` has 56 rows: the compute shaders' thread group and shared memory, read from the control section. `shader_pairs.tsv` has 1,846 vertex/pixel pairs, and three single-stage vertex shaders are paired with a cover pixel shader. `pso_pairs.tsv`, `pso_manifest.tsv` and `bf_want.tsv` are headers only, and the conflicts table is empty.
- No prewarm seed is recorded, so a first start makes its pipelines on the frame path ([Pipelines made on the frame path](../../../docs/reference/rendering.md#pipelines-made-on-the-frame-path-on-the-vulkan-replay)).

## Found on this game

- The companion's minimap readback is the texture as of the present that took the request, and a cut around the game's drawn box steps by tiles where a cut at the render target's centre walks smoothly in Narshe town; the world map is a static BC3 sprite read back decoded (reference entries "A readback copy is the texture as of the present that took it", "A render target's drawn box is not its camera" and "A block-compressed texture is read back decoded on request", each in its own pull request; resolved on 2026-12-01).

## Open

- On Turnip 27.0.0-R2 on an Adreno 722 the whole picture is noise ([Tested on](#tested-on)). The system driver and Turnip Duo v5.1 draw it right on the same phone, and 27.0.0-R2 drew [FINAL FANTASY (Pixel Remaster)](../01000EA014150000/README.md#status) right on an Adreno 740. So the noise goes with that driver build on this GPU. Its cause is unknown, and no other game has been run on 27.0.0-R2 on an Adreno 722 to confirm it.
- One session ran on each driver, 63 to 70 s; no longer session and no controlled play have been done.
- The six frames that the game's threads held for 200 ms or more, in the 63-second session on the system driver ([Tested on](#tested-on)), have not been analysed.
- The memory keys are FINAL FANTASY (Pixel Remaster)'s, and the alias region's high-water mark has not been measured on this game. The 63-second session did not fail on them, but FF1's crashes came after minutes of play.
