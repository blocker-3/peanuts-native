# LAN play (Minecraft Dungeons): the host has no copy of the profile's DM_LAN code words, the address comes from DM_COOP=join:, the Players tab is upstream's,
# the option has one clear name, and the panel's strings keep to the plain wording rules
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
GAME = REPO / 'dm/games/01006C100EC08000/game.tsv'
HOST = REPO / 'dm/host/hle_lan_join.c'
PANEL = REPO / 'android/app/src/main/java/dev/nxnative/android/SidePanel.java'


def rows(key):
    return [l.split('\t') for l in GAME.read_text().split('\n') if l.startswith(key + '\t')]


class LanJoin(unittest.TestCase):
    def test_the_host_carries_no_copy_of_the_code_words(self):
        # the launcher's DM_OPTION_PATCHES is the one way the profile's option_patch rows reach the host (AGENTS.md: per-game values live in the profile, not in code)
        rows_ = [r for r in rows('option_patch') if r[1] == 'DM_LAN']
        self.assertEqual(len(rows_), 3, 'the cut of the DUNGEONS subsystem, the PreLogin level check and the sign-in check of the Online button')
        host = HOST.read_text() + (REPO / 'dm/host/loader.c').read_text()
        for r in rows_:
            self.assertNotIn(r[4], host, 'a code word of the profile copied into the host')
        self.assertNotIn('dm_lan_patch_spec', host)

    def test_a_shown_toggle_off_by_default_and_no_play_together(self):
        o = [r for r in rows('option') if r[1] == 'DM_LAN']
        self.assertEqual(len(o), 1)
        self.assertEqual(o[0][2], 'LAN play')
        self.assertNotIn('always', ' '.join(o[0][4:]).split(), 'LAN play is a normal Game options switch, off by default')
        self.assertEqual(o[0][-1].strip(), 'restart')
        self.assertNotIn('Menu settings', o[0][3])
        self.assertIn("quick menu's Players tab", o[0][3])
        self.assertEqual([r[1] for r in rows('local_play')], ['0'], 'no Play together: the game imports nn::ldn for GetState only')

    def test_players_tab_words(self):
        base = REPO / 'android/app/src/main/java/dev/nxnative/android/'
        tab = (REPO / 'android/app/src/main/java/dev/peanuts/ingame/PlayersTab.java').read_text(errors='replace')
        for s in ('Ready for LAN play', 'Your address: ', 'Last joined', 'Join with code or address'.split()[0]):
            self.assertIn(s, tab)
        play = (base / 'LanPlay.java').read_text(errors='replace')
        for s in ('No game answered at ', "Can't join yet. Wait for the title menu to finish loading.", 'Check the address. It must be on your Wi-Fi.'):
            self.assertIn(s, play)
        text = ' '.join(re.findall(r'"([^"\n]*)"', play + tab[tab.index('private void showLan'):tab.index('private static String lanIp')])).lower()
        for bad in ('beacon', 'socket', 'net driver', 'travel', 'probe', 'prototype', 'menu settings'):
            self.assertNotIn(bad, text)
        self.assertFalse((base / 'LanRooms.java').exists(), 'LAN play lives in upstream\'s Players tab')
        mods = (base / 'ModsPanel.java').read_text(errors='replace')
        self.assertIn('LanPlay.on()', mods)
        self.assertNotIn('lanRows', PANEL.read_text(errors='replace'), 'the LAN section is not in the General tab')

    def test_the_address_is_dm_coops(self):
        host = HOST.read_text()
        self.assertIn('coop_cfg_parse', host)   # DM_COOP=join:<IPv4>[:port] with the co-op module's own parser
        gone_switches = ('DM_LAN_' + 'JOIN', 'DM_LAN_' + 'LAST')   # written apart: the switch table's tool reads every quoted switch name
        for gone in gone_switches + ('BTN_L3',):
            self.assertNotIn(gone, host)
        coop = (REPO / 'dm/host/hle_coop.c').read_text()
        self.assertIn('dm_lan_on()', coop[coop.index('static void node_make'):coop.index('coop_node *dm_coop_node(void)')], 'no co-op node with LAN play')
        game = (REPO / 'android/app/src/main/java/dev/nxnative/android/GameActivity.java').read_text()
        self.assertIn('LanPlay.lines(this, id, LinkPlay.env(this, id))', game)
        self.assertIn('PlayMode.lines(this, id, LinkPlay.env(this, id))', game)   # upstream's own line stays as it is
        env = (REPO / 'peanuts-docs/reference/env_switches.tsv').read_text()
        for gone in gone_switches:
            self.assertNotIn(gone + '\t', env)

    def test_online_button_notice_texts(self):
        t = (REPO / 'android/app/src/main/java/dev/nxnative/android/LanNotice.java').read_text()
        for s in ('No LAN game found. Start an Offline Game on the other device first.', "Several LAN games found. Pick one in the quick menu's Players tab."):
            self.assertIn(s, t)
        # the host's codes and the launcher's agree
        self.assertIn('NOTICE_NONE = 1, NOTICE_SEVERAL = 2, NOTICE_NOT_READY = 3', HOST.read_text())

    def test_online_button_gate_and_label(self):
        patches = (REPO / 'dm/games/01006C100EC08000/patches.py').read_text()
        self.assertIn("(0x14d9360, 39, 'f9401028'", patches)
        self.assertNotIn('0x27b3d50', patches, 'the SetText gate never saw the button: removed')
        dm = (REPO / 'dm/host/dm.h').read_text()
        self.assertIn('OBS_MCD_ONLINE = 39', dm)
        self.assertIn('OBS_MCD_ONLINE\t39', (REPO / 'peanuts/obs-gates.tsv').read_text())
        self.assertNotIn('OBS_MCD_TEXT', dm)
        self.assertRegex(dm, r'OBS_MAX = 40')
        host = HOST.read_text()
        for s in ('Play LAN', 'games', 'pick_host', 'label_tick', 'game_playOnline', 'ButtonLabels'):
            self.assertIn(s, host)
        # the localization manager's functions of this build: Get, FindDisplayString, the FString assign, the revision bump
        self.assertIn('0x1780850, 0x1783600, 0x10240, 0x1783cb0, 0x177ed30', host)   # + FTextKey's constructor
        self.assertNotIn('/Game/Decor/Text', host, 'one namespace: ButtonLabels')
        self.assertNotIn('GetDisplayString(', host)
        self.assertNotIn('text_gate', host)

    def test_no_join_before_the_save_and_none_to_a_silent_address(self):
        host = HOST.read_text()
        fs = (REPO / 'dm/host/hle_fs.c').read_text()
        self.assertIn('int dm_fs_save_mounted(void)', fs)   # the game's save mount: a join at the first title screen ran the game without its save
        self.assertIn('atomic_store(&g_save_mounted, 1)', fs)
        step = host[host.index('static void join_pad_step'):host.index('static void label_tick(void);')]
        self.assertLess(step.index('dm_fs_save_mounted()'), step.index('join_go(ip, port, online)'), 'the save check comes before any travel')
        self.assertIn('heard_fresh(ip)', step)   # a host heard in the last 3 s is travelled to at once
        self.assertIn('g_probe_st', step)        # else the discovery thread asks it, unicast, and the pad hook waits for the answer without blocking
        self.assertIn('atomic_store(&g_state, 5)', step)   # no answer in 3 s: no travel, the panel says "No game answered at <ip>"
        self.assertIn('if (!dm_fs_save_mounted()) return 0;', host)   # the panel is told "not ready" at once
        self.assertIn('t - at >= 3000', host)
        self.assertIn('sendto(tx, qry, LF_LEN, 0, (struct sockaddr *)&d, sizeof d)', host[host.index('g_probe_st) == 1'):])   # the query goes straight to the host
