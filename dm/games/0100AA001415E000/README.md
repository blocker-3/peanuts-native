<!-- PEANUTS: new profile, provisional -->
# FINAL FANTASY VI (Pixel Remaster) (`0100AA001415E000`)

SQUARE ENIX CO., LTD. **Unity 2020.3.37f1** IL2CPP with FMOD, rendering with **NVN**, 64-bit. The version is the one in `Data/globalgamemanagers`; `main` also carries 2019.3.15f1 strings. SDK 14.3.0, from the SDK component strings (`NintendoSdk_nnSdk-14_3_0`, `NintendoSDK_NVN-14_3_0`). Modules `main`, `subsdk0` (`NintendoSDK_movie`) and `sdk`.

## Status

**Boots and plays on the system driver; the tables are still the generated ones.** One session of 63 s ran on a Retroid Pocket Duo (Adreno 722, Android 16), on the system driver (Qualcomm Adreno, build 061cb3b5d1), with the game at v458752. It ran as a test app built with `-PnxApp=peanuts` ([NEW-GAME.md](../../../peanuts/docs/NEW-GAME.md) step 6) and a pack made by `scripts/pack_android.py` on Windows. The run reached the title screen, a new game and the opening story scene, with the map and the text drawn. The only input was A every 2 s (`DM_KEYS`), so controlled movement was not tested. About 3,400 frames: median 59.9 fps, 60.0 in steady state, p95 frame time 18.72 ms, 73 long frames, the worst 324 ms. No crash and no abort. The only `[RED]` lines were the standing `mtl_*` stubs and one ADPF pipeline session that fell back to a plain one. `log_digest.py` flagged six frames that the game's own threads held for 200 ms or more while the GPU was idle ([a fixed-step mode chosen by a frame limit](../../../docs/reference/frame-rate.md#a-fixed-step-mode-chosen-by-a-frame-limit-catches-up-until-the-frame-rate-collapses-android)); they were not looked into further. The game footprint was 980 to 1,387 MiB, with 396 MiB of GPU memory. 26 pipelines were made in the background during play, since there is no prewarm seed. The Android shader library translated 3,753 of 3,753 shaders (3,796 SPIR-V modules, valid for Vulkan 1.3).

**On Turnip the picture is noise.** A second session of about 70 s ran on the same phone with Turnip 27.0.0-R2 (Mesa 27.0.0-devel, driver ID 18), picked in the launcher, with the same input. It ran as well as the first: about 4,200 frames, median 59.9 fps, p95 frame time 18.74 ms, 84 long frames, eight catch-up stalls. There was no crash, no abort, and no `[RED]` line beyond the first session's. But the whole picture was noise at 40 s and at 70 s: black, with horizontal rows of coloured pixels and a denser band of vertical streaks in the middle third. The first session showed the right picture at those points. The log flags nothing.

**On Turnip Duo v5.1 the picture is right.** A third session of about 70 s used Turnip Duo v5.1, a Turnip build for this phone's Adreno 722 (Mesa 27.0.0-devel, driver ID 18, a different Mesa commit from 27.0.0-R2's), with the same input. It reached the opening story scenes, drawn right. About 3,900 frames: median 59.9 fps, p95 frame time 18.65 ms, 69 long frames, the worst 348 ms at 5 s, during the load. Seven catch-up stalls, no crash and no abort. The only `[RED]` lines were the first session's. So the noise of the second session goes with Turnip 27.0.0-R2 on the Adreno 722, not with this profile or the host ([Open](#open)).

`game.tsv` and the shader tables come from `scripts/build_ipa_from_nsp.py --survey-only` and a provisional-profile run, with `dm/games/profile_guess.py` and `shader_split.py`. Four entries in `game.tsv` were changed by hand: `name`, `ipa`, `shader_note` and the memory keys (see [Memory](#memory)). The survey ran on Windows. Its prerequisite check stops on a machine without Xcode before the shader split, so `dm/gfx/tools/shader_split.py` was run by hand on the update's RomFS and `main`. The survey's heap check, which needs the Mac host, did not run.

The profile is for version 458752, the update, which is a whole snapshot of the app: its RomFS has 2,535 files (1.29 GB). The dump folder has no control data, so the display version is `?`.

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

## Memory

The memory keys are FINAL FANTASY (Pixel Remaster)'s, not the generated ones. The survey generated the same alias and stack values that crashed that game ([its Memory section](../01000EA014150000/README.md#memory)), and the two games ship the same `sdk` and `subsdk0`. These keys have not been measured on this game.

| Setting | Value | Survey value |
|---|---|---|
| `mem_reserve` | `0x440000000` | `0x140000000` |
| `mem_alias` | `0x400000000` | `0x118000000` |
| `mem_stack` | `0x28000000` | `0x10000000` |
| `app_pool` | `0xCD500000` | same |
| `sys_resource` | `0x1000000` (read from the NPDM: 16 MB of system resource) | same |

## Found on this game

- The `romfs_marker` is `Data/StreamingAssets/aa/Switch/ff6_bgm_60_assets_all.bundle` (76,940,775 bytes), as generated: an `ff6_` file, so only this game ships it. The RomFS has 111 `ff6_*` bundles under `Data/StreamingAssets/aa/Switch/`.
- `main` imports `nn::ro`, but the RomFS has no `.nro` or `.nrr` file.
- The companion's minimap readback (the 1024x1024 render target the game draws its minimap into) is the texture as of the present that took the request, and the camera sits at its centre ([the entry](../../../docs/reference/rendering.md#a-readback-copy-is-the-texture-as-of-the-present-that-took-it)). The map's back-steps came from the module cutting around the drawn box, which snaps to the 16 texel tile grid ([the entry](../../../docs/reference/rendering.md#a-render-targets-drawn-box-is-not-its-camera)); cut at the centre it walks smoothly in Narshe town (resolved on 2026-12-01).
- The companion's world-map minimap is the game's static 800x800 BC3 sprite, read once a session with the readback's block-decoding flag (the rendering reference's entry "A block-compressed texture is read back decoded on request", with the readback's block-decoding flag pull request); the dot's place is the player monitor's `uiPositoin` (+0x20 / +0x24, the game's 800 unit GPS space, y down). Checked against the game's own GPS on the Duo in all four directions, in and out of Narshe and across a fight (resolved on 2026-12-01).

## Open

- On Turnip 27.0.0-R2 on an Adreno 722 the whole picture is noise ([Status](#status)). The system driver and Turnip Duo v5.1 draw it right on the same phone, and 27.0.0-R2 drew [FINAL FANTASY (Pixel Remaster)](../01000EA014150000/README.md#status) right on an Adreno 740. So the noise goes with that driver build on this GPU. Its cause is unknown, and no other game has been run on 27.0.0-R2 on an Adreno 722 to confirm it.
- One session ran on each driver, 63 to 70 s; no longer session and no controlled play have been done.
- The six frames that the game's threads held for 200 ms or more, in the 63-second session on the system driver (above), have not been analysed.
- The memory keys are FINAL FANTASY (Pixel Remaster)'s, and the alias region's high-water mark has not been measured on this game. The 63-second session did not fail on them, but FF1's crashes came after minutes of play.
- The display version of v458752 is not known: the dump has no control data.
- The profile has one build row, `v458752`. A build packed from the v0 base dump alone has no build row; the update must be in the build.
