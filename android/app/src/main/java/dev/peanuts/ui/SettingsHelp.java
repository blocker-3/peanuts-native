package dev.peanuts.ui;

import java.util.Collections;
import java.util.HashMap;
import java.util.Map;

/**
 * What each row of Settings does and its app default, for the bottom screen's explanation of the row the focus is on (SettingsPage, BottomPanel's
 * explanation page). Keyed by the row's title as Settings builds it (SettingsSections has the same titles). The default is the words the row's value
 * shows on a fresh install; null for a row that opens a page or does something (Rescan, Share log), and for a default that depends on the device.
 * Plain Java, no Android: peanuts/tests/test_settings_explain.py runs SettingsHelpJvmTest on it.
 */
public final class SettingsHelp {
    private SettingsHelp() {}

    /** A row's explanation and its default (null: none to name) */
    public static final class Help {
        public final String text, deflt;
        Help(String text, String deflt) { this.text = text; this.deflt = deflt; }
    }

    private static final Map<String, Help> ALL;

    private static void put(Map<String, Help> m, String title, String text, String deflt) { m.put(title, new Help(text, deflt)); }

    static {
        Map<String, Help> m = new HashMap<>();
        // Library
        put(m, "Game folder", "Games in this folder appear on Home. Supported formats include NSP, NSZ, XCI, XCZ, .nup files, and dump folders. To remove the folder from your library, open its entry. Your files stay on the device.", null);
        put(m, "Update and DLC folder", "The app matches NSP and NSZ updates and DLC to games by title ID. To remove this folder from your library, open its entry. Your files stay on the device.", null);
        put(m, "Build folder", "New builds are saved to the first folder in this list, on your phone or SD card. To use a different folder for a game, choose it on the game's page.", null);
        put(m, "Frontend pictures", "Use covers and banners from your frontend's artwork folder, such as the one used by ES-DE or Cocoon. To change the artwork for a game, open Game options › Pictures. The app only reads this folder.", null);
        put(m, "Saves folder", "Choose a folder to copy your saves to, with a subfolder for each game's title ID. You can sync or edit these saves with other apps, and they stay on your device if you uninstall Peanuts Native. If two saves differ, you'll be asked which to keep. Copying saves here doesn't delete any files. Games with a separate save folder keep using it. Open this setting to change folders or turn it off.", null);
        put(m, "Frontend folder", "Choose a folder for a frontend such as Cocoon. For each game that's ready to play, the app creates a launch file named after the game. The app keeps these files up to date and leaves other files alone. Open this setting to turn it off.", null);
        put(m, "Add folder", "Choose what the folder is for, then select it on your phone or SD card. You can add folders for games, updates and DLC, builds, saves, frontend artwork, or frontend launch files.", null);
        put(m, "Folders", "View the folders for a game's files, pack, and saves. If you have more than one game, select a game first.", null);
        put(m, "Rescan", "Refresh your library after adding or removing game files while the app is open.", null);
        put(m, "Load NSP / XCI directly", "Build and play supported NSP and XCI files directly to save storage space. Keep the original files in place and your keys in the app. Both are needed each time you start the game. NSZ and XCZ files are still imported as .nup files.", "Off");
        put(m, "Free up space", "Delete the original dump after building a game. You can still play the existing build. Keep the dump if you plan to update the game later.", null);
        put(m, "Storage", "Review files the app no longer needs and choose which to delete. Saves are never listed.", null);
        put(m, "Played", "Total time spent playing across all games. Time is counted only while a game is running. To see the time for one game, open its page or check its card on the second screen.", null);
        put(m, "Only while charging", "New builds start only while your phone is charging. If you unplug your phone during a build, the build will continue.", "Off");
        put(m, "Overnight", "New builds can start between 23:00 and 7:00. At 7:00, the current build continues and queued builds wait until the next night. On Android 14 and later, the app asks once for Alarms & reminders permission so builds can start on time.", "Off");
        put(m, "Ignore PCs", "Hide build progress and available games from computers connected over adb. Turn this off to show them on Home. You can still use adb commands either way.", "Off");
        // Console
        put(m, "Keys", "The app uses your console's prod.keys file to read NSP and XCI files and build games. Your keys are stored only in the app.", null);
        put(m, "Firmware", "Select your console's firmware folder or .zip file. Games use its fonts and Mii parts. Choose the firmware version that matches your keys.", null);
        put(m, "Console language", "Set the default language and region for games. By default, games use your phone's language. To override this for one game, change its Game language setting.", "Phone's language");
        put(m, "Time of day", "Set the time shown in games. Changes apply the next time you start a game.", "The phone's clock");
        // Graphics
        put(m, "GPU driver", "Choose your phone's Vulkan driver or one you've installed. You can also choose a driver for an individual game.", "System");
        put(m, "Console mode", "Docked mode supports up to 1080p. Handheld mode supports up to 720p and uses less GPU power. Leave this unset to use each game's own mode.", "Each game's own");
        put(m, "Resolution", "Choose the rendering resolution for games that support this setting.", "Phone 1080p");
        put(m, "Resolution scale", "At 1x, games render at their normal resolution. Higher values produce a sharper image but use more GPU power. Lower values reduce the GPU workload. Changes apply the next time you start a game.", "1x");
        put(m, "Upscaler", "How the game's picture is scaled up to the screen. FSR and SGSR also sharpen it, the plain filters only scale.", "SGSR 1");
        put(m, "FSR sharpness", "How strongly FSR sharpens the picture. Higher is crisper and can show hard edges.", "Default");
        put(m, "CRT filter", "Give games the look of a CRT television. Choose scanlines alone or add an aperture grille, darkened edges, and optional screen curvature. You can set the filter per game or change it in the quick menu while playing.", "Off");
        put(m, "CRT filter on the bottom screen", "Apply the CRT filter to the companion on the bottom screen. Companions shown beside the game are unaffected. Requires Android 13 or later.", "Off");
        put(m, "Dynamic resolution", "Allow games to lower their resolution during demanding scenes to help maintain a steady frame rate.", "40%");
        put(m, "Frame rate cap", "The highest frame rate games run at. A lower cap saves battery and keeps the device cooler.", "60 fps");
        put(m, "Frame generation", "Generate extra frames between the game's frames for smoother motion, with slightly more input delay. Requires Lossless.dll.", "Off");
        put(m, "Use fast cores", "Run the game's busiest threads on the processor's faster cores. This can improve performance, but your phone may get slightly warmer.", "Off");
        put(m, "Overlay", "Shows the frame rate and other values over the game. Tap the row to pick what it shows.", "On");
        // Controls
        put(m, "Controllers", "Assign a controller to each player and adjust button mappings, sticks, and rumble. Settings are saved separately for each controller.", null);
        put(m, "On-screen controller", "The touch controls over the game: their layout, when they show, their size and opacity, and vibration.", null);
        put(m, "Controller: in-game panel", "Choose how to open the menus with your controller. Press the menu button for the game menu or hold it for the quick menu. On the touchscreen, swipe in from the left edge for the game menu or from the right edge for the quick menu.", "Home, or hold − and +");
        put(m, "Quick menu button", "Assign a button to open the quick menu directly. Home (Back on the AYN Thor) still opens the game menu when pressed and the quick menu when held.", "Not set");
        // Screens
        put(m, "Bottom screen", "Show the selected game on the second screen while browsing the app. From there, you can start the game or open its page. Turn this off to let Android manage the second screen.", "On");
        put(m, "Games without a companion", "Choose what appears on the second screen during play: Android, live stats, or the game's cover. Tap the gear on the stats page to choose which stats to show or adjust OLED protection.", "Stats");
        put(m, "Swap screens", "Switch the game and companion between screens the next time you start a game. Use this with a clip-on top screen.", "Off");
        put(m, "Match main screen brightness", "Match the companion screen's brightness to the main screen. When this is off, Android manages each screen's brightness separately. Changes apply the next time you start a game.", "Off");
        put(m, "Dual-screen companions", "Dual-screen companions are pages made for one game that show while you play, like its map, items or stats: on a second screen, beside the game or from the in-game menu. Install, update or remove them here, also from a .dsmod.zip file without the internet.", null);
        put(m, "Companion beside the game", "On a single-screen device, connect a controller to show the game and companion together. To move or resize them, open Arrange screens in the in-game menu. Without a controller, the game uses the full screen for touch controls.", "On");
        put(m, "Companion on a TV", "Show the companion on a wired or wireless TV or monitor while you play on this device. Choose Play on the TV to play there and keep the companion on this device.", "Off");
        put(m, "TV and monitors", "Choose what appears on a connected display. System uses Android's display settings. Play on the TV shows the game full screen on the connected display and leaves this device's game screen black.", "System");
        put(m, "Screen rotation", "Whether a game keeps the screen in landscape (either side, or one fixed side), or turns with the phone.", "Landscape");
        put(m, "Keep the screen on while preparing", "Keep the screen on while Home is open and a game is being prepared. Some phones stop preparation when the screen turns off.", "On");
        // Users
        put(m, "Users", "The console's users, each with saves of their own, and the one games start with.", "Player");
        put(m, "Miis", "Make Miis of your own. Games that ask for a Mii list them as the console's.", null);
        put(m, "amiibo", "Use virtual amiibo without a figure or amiibo keys. To override this setting for a game, open Game options. Changes apply the next time you start a game.", "Off");
        put(m, "amiibo pictures", "When amiibo is on, download pictures from AmiiboAPI on GitHub (raw.githubusercontent.com) as you view them. Pictures are saved on this device. Turn this off to show a plain card without downloading pictures.", "Off");
        // App
        put(m, "Home view", "How Home shows your games: Grid, Row, Compact, Carousel or Covers. The View button on Home switches it too; hold it to choose.", "Grid");
        put(m, "Haptics", "The app's touch feedback. System follows Android's setting, Off turns the app's own feedback off.", "System");
        put(m, "Theme", "How the app looks: its background and its colours, on both screens. Games never change.", "Classic");
        put(m, "Motion", "The app's animations and the moving backgrounds. System follows Android's setting, Reduced keeps fades and progress only.", "System");
        put(m, "Sounds", "Soft sounds for each step, choice and Play, in the app and in the in-game menus. Silent when Android's touch sounds are off or the phone is on silent.", "Off");
        put(m, "Pop-ups", "Short messages over the game and in the app, like when the second screen hides or comes back. Off shows none.", "On");
        put(m, "Place in games", "Choose where pop-ups appear while you play. They slide in from the nearest edge. Short pop-ups stack with the newest closest to that edge. Longer ones appear alone. Outside games, pop-ups are grouped at the top center.", "Top center");
        put(m, "Pop-up time", "Set how long pop-ups stay on screen. Warnings stay 50% longer. When TalkBack is on, the app uses Android's accessibility timeout.", "3 seconds");
        put(m, "Pop-up size", "The size of a pop-up's text, and with it the pop-up.", "Normal");
        put(m, "Pop-ups at once", "How many pop-ups show at the same time. The others wait their turn.", "Up to four");
        put(m, "Pop-up sound", "The menus' soft open sound when a pop-up comes. Only while Sounds is on.", "On");
        put(m, "Mods tab", "The quick menu's Cheats and Mods tabs: the game's cheats and mods while it runs, each tab when the game has some. A game's own Mods & Cheats page can hide them for that game.", "On");
        put(m, "App update", "A newer version of the app: what it brings, the download and the installation. Games, builds, saves, mods and settings stay.", null);
        put(m, "Check for updates", "Looks for a newer version of the app on GitHub.", null);
        put(m, "Beta updates", "Get beta versions about a day before the full release. Turning this off removes any pending beta offer. If you've already installed a beta, you'll keep it until the next update.", null);
        put(m, "Changelog", "See what changed in your installed version. The app downloads the release notes from GitHub once so you can read them offline.", null);
        put(m, "Build kits", "A game's build kit holds its shader list and fixes. The app downloads it from its releases on GitHub to build the game, and keeps it. Ready ahead, a build starts at once and works without internet. Allow unsigned build kits, off unless you turn it on, also takes kit files no release names, each only after you say yes to it; the project has not checked them.", "For my games");
        put(m, "Mod kits", "A mod kit converts a whole mod, such as CTGP Deluxe, for your version of the game. The app brings mod kits. With downloads on, it looks for newer ones in its releases on GitHub, and an installed mod changes only when you update it in the game's Mods & Cheats.", "Off");
        put(m, "Smooth Experience", "Show the game's cover and a peanut icon during startup, and hide graphics notices while you play. Turn this on to adjust the options below. The full technical details are still available in the logs.", "On");
        put(m, "Start screen", "Part of Smooth Experience: the game's cover and a peanut instead of log lines, until the game shows.", "On");
        put(m, "Preparing graphics notice", "Part of Smooth Experience: no notice while a game makes graphics in the background. On a first run parts of the picture may be missing for a moment.", "On");
        put(m, "Graphics driver notice", "Part of Smooth Experience: no notice when the graphics driver left out parts of the picture.", "On");
        put(m, "Play with other apps' sound", "Keep music and videos from other apps playing during a game, including picture-in-picture video. When this is off, starting a game pauses that playback. Phone calls still pause game audio. Changes apply the next time you start a game.", "Off");
        // Help
        put(m, "Readiness check", "Checks whether this device can run your games: Android, memory, file access, the GPU and its driver, and each game's needs.", null);
        put(m, "Graphics self-test", "Draws a test picture for a few seconds, with no game, and says whether the GPU and its driver passed.", null);
        put(m, "Questions and answers", "Answers to common questions, and what to try when something fails. Opens the browser.", null);
        put(m, "Share log", "Sends the newest log of a game run or of a build, for a bug report.", null);
        // Developer
        put(m, "Advanced", "Every switch the app's host offers, by area, with a search. Each starts at Auto, which writes nothing.", "Auto");
        put(m, "Tester settings", "Shows the rows made for testing in a game's settings: advanced resolution, Upscaler and Dynamic resolution.", "Off");
        put(m, "ADB control (debug)", "Lets adb commands add games, start Prepare and install GPU drivers. Turn it on only while you use adb.", "Off");
        put(m, "Developer view", "Show diagnostic messages, such as warnings about unknown switches or ignored adb commands, and use technical labels in the in-game menu. Turn this off to use plain labels and send diagnostic messages only to the log.", null);
        ALL = Collections.unmodifiableMap(m);
    }

    /** The row's help, null for a row this table does not know */
    public static Help of(String title) { return title == null ? null : ALL.get(title); }

    /** Every title with help, for the test */
    static java.util.Set<String> titles() { return ALL.keySet(); }

    /** The line under a row's title on the explanation: its section, and for the game defaults whose a game can override, that they are for every game */
    public static String place(SettingsSections.Section s) {
        if (s == null) return "";
        return s.key.equals("graphics") || s.key.equals("controls") ? s.label + ", for every game" : s.label;
    }
}
