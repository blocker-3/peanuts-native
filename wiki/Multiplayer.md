# Multiplayer

You can play a game's local wireless multiplayer over Wi-Fi or the internet. Rooms work the same way as in Eden, so you can play with Eden on a PC or with
other phones running Peanuts Native. You don't need Nintendo online services or an account.

Games with this setting: FANTASY LIFE i: The Girl Who Steals Time (`0100755017EE0000`) and Mario Kart 8 Deluxe (`0100152000022000`, Wireless Play on the main menu).

## Status

Experimental. Both games work with the phone hosting a room and Eden on a PC joining over the same network: in Mario Kart 8 Deluxe, both get from the
character select into the race; in FANTASY LIFE i, the two play together. Joining an Eden room from the phone and two phones haven't been tried yet. If you try it, please open an issue with your phone, its GPU
driver, and what the other player used (Eden version, or their phone).

## What you need

- The same game, at the same version, for every player.
- The same Wi-Fi, or a VPN such as Tailscale. To play over the internet, the host has to forward UDP port 24872 (or the port they chose).
- On a PC: Eden and the game. Use **Multiplayer > Create Room** to host, or **Multiplayer > Direct Connect to Room** to join.
- In Eden, set **Emulation > Configure > Network > Network Interface** to your home network's adapter (Ethernet or Wi-Fi), not a VPN adapter such as Tailscale,
  even if you reach the room through the VPN. With a VPN adapter there the game waits at "Please wait" before the race.

## Set it up on the phone

1. Close the game if it is running. Changes take effect next time you start it.
2. Open the game's card menu, then **Game settings > Game > Multiplayer**.
3. Choose one:
   - **Off** (default). Your settings are kept for later.
   - **Join a room**: enter the host's IPv4 address, and `:port` if they don't use 24872. Turn on **Internet / Tailscale** if the address is outside your home network.
   - **Host a room**: give the other players one of the addresses listed in the dialog. Leave the port empty to use 24872.
4. If you like, set a nickname (4 to 20 letters, digits, spaces, `.`, `_` or `-`) and a room password. Without a nickname you get a random one. If the host sets a password, everyone who joins types the same one.
5. Start the game and pick local play. Whoever hosts has to be in the game first.

Use an IPv4 address (or `localhost` to test on one device). If something you typed is wrong, the dialog stays open and points to it.

## Privacy and safety

A password keeps strangers out of the room, but game traffic isn't encrypted: anyone between you and the host can read it. Logs include addresses and
nicknames, so remove them before you share a log.

A `DM_COOP=...` line you type in the game's environment settings wins over this setting. See [Game settings](Settings-Game) if the game doesn't do what you chose.
