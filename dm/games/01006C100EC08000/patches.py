# Minecraft Dungeons' own code, keyed by the NSO build ID (main). The rewriter loads this file with the others (dm/tools/patch_nso.py, "Registered patches").
# LAN play prototype: dm/host/hle_lan_join.c, the notes in README.md ("LAN play prototype").

OBS = {
    # 1.17.0.0 main. Gate 39 = OBS_MCD_ONLINE (dm/host/dm.h). The main menu's Online button (a Blueprint, UMG_Menu) calls StartOnlinePrivilegeCheck through its native
    # thunk (main+0x14d9360, which then branches to the function at main+0x5e3240). The host's callback (hle_lan_join.c) does nothing unless LAN play is on for the run;
    # then it joins a LAN host. The word is the thunk's first instruction (position independent). With LAN play on, the option_patch rows of game.tsv also make the
    # function return at once, so the sign-in dialog does not follow
    '13f573e3017996e41e3018a128ea6944': [
        (0x14d9360, 39, 'f9401028', "ldr x8, [x1, #0x20]: the Online button's StartOnlinePrivilegeCheck thunk (UDungeonsGameInstance); with LAN play on the press joins a LAN host"),
    ],
}

# How general each patch is and could be (dm/tools/docs_patches.py "Binding", listed in docs/agents/game-patches.md)
BINDING = [
    {'what': "Minecraft Dungeons' Online button: StartOnlinePrivilegeCheck's thunk observed (LAN play)", 'now': 'build', 'goal': 'game', 'purpose': 'runtime',
     'why': "the thunk is found by its Blueprint-visible name in main's class tables and by disassembly, one build on hand; Unreal's native thunk and function are the same in a game's later builds, so a function-matched rule could carry it",
     'blocked': 'one build on hand: no second build to fingerprint against'},
]
