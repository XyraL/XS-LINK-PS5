<p align="center"><img src="docs/card.jpg" alt="LINK, GTA 6 multiplayer for PS5 by XyraLScripts" width="100%"></p>

# LINK: GTA 6 multiplayer for PS5

Multiplayer for GTA 6 on jailbroken PS5s, for up to 32 players. At home, or with friends anywhere. With or without a mod menu.

See each other walk, drive and shoot, ride in the same car, talk and chat, and have the same time and weather. It never connects to Rockstar or Sony.

- **Voice chat:** those who are near hear you, and a radio reaches everybody on your channel
- **Server settings:** roleplay, world and fun for everybody, like a speed limit, no police, or high jumps
- **Admins:** bring, hold, heal, silence and ban players, also from the PS5
- **Roleplay:** your job beside your name, hands up, and handcuffs for admins
- **Meeting place:** a mark on everybody's map
- **Keyboard:** the game goes on while you type

[Download](https://github.com/XyraL/XS-LINK-PS5/releases) · [Website](https://xyralscripts.dev/xs-link-ps5) · [Discord](https://discord.gg/XRURAw4TM2)

| File | |
|---|---|
| `LINK.exe` | For Windows: runs a server, sends LINK to your PS5, sets up a server on a VPS |
| `LINK.elf` | For the PS5: the multiplayer, without a mod menu |

![The LINK program with six players](docs/program.png)

## What it supports

| Game version | Title ID | PS5 firmware |
|---|---|---|
| **V3** (`01.003.001`) | `PPSA01547`, `PPSA38500`, `PPSA29660` | 14.40 to 14.42 |
| **V2** (`01.002.001`) | `PPSA01547`, `PPSA38500` | 14.40 to 14.42 |

Works with PKG and retail (PSN) copies. On retail, load [kstuff-ng 14.xx](https://github.com/Fenix46/kstuff-ng-14.xx/releases) first. Use your own copy of the game.

## Play

Every PS5 needs to be jailbroken, with an ELF loader on port `9021`.

1. Open `LINK.exe` and press **Start the server**. If it says that Windows may keep others out, press **Allow LINK**.
2. On each PS5, start GTA 6 and load into the world.
3. In `LINK.exe`, open **Set up a PS5** and press **Send to the PS5**. It joins by itself.

On the PS5, LINK opens with **L1 + R3**.

**Without a PC server:** send `LINK.elf` with any sender. One player picks **Host a game**, the others **Games nearby**.

**With a mod menu:** send the menu first, then `LINK.elf`. Vexx has LINK built in since v1.2 and doesn't need it.

**Alone:** host a game and turn **Practice players** up.

**Updates:** keep your `LINK.elf`. When your PS5 has internet, it loads newer versions by itself from `xyralscripts.dev` and uses them from the next start on. To turn it off: **Settings > Update by itself**. For a new `LINK.exe`, come back here.

![LINK on the PS5](docs/menu.png)

![The keyboard of LINK](docs/keyboard.png)

## Voice chat

It is off at first. On the PS5: **LINK**, **Voice chat**, and turn it on. Use a headset or the microphone of the controller.

- **You talk:** when you speak, or while you hold a button.
- **Radio channel:** everybody on the same one hears you while you hold the button, wherever they are.
- **Hear yourself** tries your microphone, also without a game.

## Roleplay

![Roleplay, a meeting place, and the page of a player as an admin sees it](docs/roleplay.png)

- **Your job** stands beside your name: police, medic, mechanic, taxi driver and more.
- **Hands up:** everybody sees it. Move to take them down.
- **Handcuffs** and **Give them a gun like yours** are only for the host and the admins. Stand beside somebody and open **Players**, then their name.
- **Get out of handcuffs** always works.

Everybody needs LINK 1.4 or Vexx 1.6 for this. Older ones can still join.

## Server settings and admins

The host sets them on the PS5 under **LINK**, **Server settings**, or in `LINK.exe`. They count at once.

| | |
|---|---|
| Roleplay | How far voices and messages go, radio, names, map, guns, damage |
| World | Time, weather, length of a day, traffic, police, speed limit |
| Fun | Jump, run, faster cars, endless ammo, nobody can die, slow motion |

![Server settings in LINK for Windows](docs/server-settings.png)

For admins, set a **Password for admins**. They open **LINK**, **Admin** and log in with it. LINK logs them in by itself the next time.

In the chat, `/me` and `/do` are for what you act, and `/ooc` goes to everybody.

## Friends anywhere

One of you hosts and gets a friend code. The others type it in, wherever they live.

1. **Host on a PS5:** open LINK and pick **Host for friends anywhere**. **Host on a PC:** pick **Join through my router** in `LINK.exe`, then start the server.
2. Your router lets them in, and LINK shows a code like `7KQF-M2PX-9TRA-4WNB`.
3. Your friends open LINK, pick **Join with a friend code** and type it.

- Each PS5 needs internet. Keep Sony's servers blocked.
- Only the router of the host matters. It needs UPnP or NAT-PMP switched on.
- The code has the internet address of the host in it, so give it to friends only.
- It stays the same until your internet address changes, or until you pick **New friend code**.
- In the same house as the host, use **Games nearby**. The friend code works as the password there.

### With playit.gg

For when your router doesn't let friends in. Only the PC with the server needs it.

1. Install [playit](https://playit.gg/download) on the PC and make an account.
2. Add a tunnel there: Custom UDP, to port 38600 of this PC.
3. In `LINK.exe`, pick **Join through playit.gg**, paste the address of the tunnel, and start the server.

Friends need LINK 1.2 for this code. With LINK 1.1 they add the address under **My servers**.

### With a VPS

It runs all day, also while your PC and PS5s are off. 1 core and 512 MB are enough.

1. Rent a server with Ubuntu or Debian, near your friends.
2. Open **Internet server** in `LINK.exe`, type its address, and save the files.
3. Run the two lines that it shows. They ask for the password of your server.
4. Give the friend code to your friends.

It starts by itself after a restart. Some hosts have a firewall on their website: open UDP port 38600 there.

Set a password for admins before you save the files. Then you can change everything from the game. Changes and bans are kept.

**Update it:** a server from v1.2 on works with newer players. If you installed it from GitHub, this updates only the program and keeps your settings, rules and bans:

```sh
cd ~/XS-LINK-PS5 && git pull && sh app/linux/update.sh
```

## Problems

| What you see | Fix |
|---|---|
| Windows warns you about `LINK.exe` | Choose **More info**, then **Run anyway**. It isn't signed |
| No games nearby | All must be in the same network. Some routers keep Wi-Fi devices apart ("AP isolation"), turn that off |
| Nobody can join the server on the PC | Press **Allow LINK** in the program |
| Nobody can join the VPS | Open UDP port 38600 on the website of your host too |
| Nothing comes back through the tunnel | Check that playit runs on the PC, and that the tunnel is UDP and goes to port 38600 |
| Nobody hears you | Look at **Microphone** on the page **Voice chat**. It says when it is missing or muted |
| Your router does not answer | Turn on UPnP in the settings of your router, or open UDP port 38600 there for the PS5 or PC that hosts |
| Friends can not reach you | Your internet provider gives you no address of your own. Use playit.gg or a VPS, or let another friend host |
| Players jump around | Use a cable, or turn **Players shown** down |

Anything else: [open an issue](https://github.com/XyraL/XS-LINK-PS5/issues) with your firmware, game version and `/data/xyralink/loader.log`.

## Put it into your menu

Copy the `link` folder into your project. It is plain C, needs no other library and takes no memory of its own. It builds for the PS5 with the payload SDK, and for Windows and Linux.

```c
xl_client_join(&client, &address, "Name", "password", "My menu", random, send_packet, on_event, 0, now);

/* then, about 100 times a second */
xl_client_receive(&client, &from, packet, size, now);   /* each packet that came in */
xl_client_set_state(&client, &my_player, now);          /* where your player is */
xl_client_update(&client, now);
xl_player_now(&client, number, now, &their_player);     /* where another one is: move their person there */
```

- [example/menu.c](example/menu.c): all of it in one small program
- [link/xyralink.h](link/xyralink.h): every function
- [docs/PROTOCOL.md](docs/PROTOCOL.md): every byte, if you would rather write it yourself

To host from your menu, use the `xl_server_` functions in the same way. For friend codes, add [link/xl_router.h](link/xl_router.h) and [link/xl_code.h](link/xl_code.h). For voices, [link/xl_voice.h](link/xl_voice.h). The server settings are in [link/xl_rules.h](link/xl_rules.h). Jobs, handcuffs and meeting places are in [link/xl_together.h](link/xl_together.h).

## Build

```
make               the server for this computer, build/link-server
make test          the tests
make example       the example
make windows       the server part of LINK.exe, made on Linux with clang and lld
./build-app.sh     LINK.exe, on Windows with the .NET SDK
```

`LINK.exe` has `build/LINK.elf` inside. It comes from [Vexx](https://github.com/XyraL/XS-GTA6-PS5), with `make online RELEASE=1`.

## Credits

`LINK.elf` is built on [OpenLeonidaMenu](https://github.com/jamesst20/OpenLeonidaMenu) by James St-Pierre.

[MIT](LICENSE). Licenses of the parts inside are in [licenses](licenses). Not affiliated with Rockstar Games, Take-Two or Sony.
