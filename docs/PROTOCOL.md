# LINK protocol, version 1

Everything that goes over the network, for menus that do not use the library.

- UDP, port 38600. One packet is at most 1200 bytes.
- Players send to the host only. The host passes everything on.
- Numbers are little-endian. `f32` is an IEEE float. A float that is not a number, or not between -1,000,000 and 1,000,000, makes the packet invalid.
- `small(x)` is a number from -x to x as an `i16`: the value divided by x, times 32767.
- `text` is one byte for the length, then that many letters, without a zero. Only the letters 32 to 126. Others become `?`.
- Units are metres, seconds and radians. x is east, y is north, z is up. Heading 0 is north and grows to the west, as in the game.

## Joining

Each of these packets starts with a header:

| | |
|---|---|
| `58 4c 4e 4b` | "XLNK" |
| u8 | kind |
| u8 | version, 1 |

| Kind | From | After the header |
|---|---|---|
| 1 find | anybody | u32 token. Filled with zeros up to 128 bytes. Send it to 255.255.255.255 |
| 2 here | host | u32 token, u8 1 with a password, u8 players, u8 most players, text name |
| 3 hello | player | 32 bytes public key. Filled with zeros up to 128 bytes |
| 4 challenge | host | 24 bytes cookie, 32 bytes public key of the host, u8 1 with a password |
| 5 join | player | 32 bytes public key, 24 bytes cookie, 64 encrypted bytes, 16 bytes tag |
| 6 refused | host | the first 8 bytes of the player's public key, u8 reason |

Steps:

1. Make 32 random bytes, and the X25519 public key for them. Use them for one game only.
2. Send hello every 300 ms until the challenge comes.
3. Calculate the keys, and send join every 300 ms until the first encrypted packet comes. A cookie is good for 10 seconds and for one player. After 6 joins without an answer, go back to step 2.
4. Give up after 6 seconds.

The 64 encrypted bytes of a join: text name (at most 23 letters), text menu (at most 23 letters), u8 flags, then zeros. Flag 1 means that this one has no game of its own and cannot decide time and weather. Flag 2 means that this menu follows the orders of admins (0x52).

Reasons: 1 left, 2 no answer, 3 lost, 4 full, 5 wrong password, 6 other version, 7 removed, 8 closed.

After 10 wrong passwords the host ignores that IP address for 10 seconds.

### Keys

```
password = no password: 32 zeros
           otherwise:   SHA-256("XyraLink password" + password)
secret   = X25519(own secret, public key of the other) + password
info     = "XyraLink keys 1" + 00 + public key of the player + public key of the host
keys     = HKDF-SHA256(salt = cookie, secret, info), 64 bytes
```

The first 32 bytes encrypt what the player sends, the other 32 what the host sends. An X25519 result of only zeros is refused.

The encryption is ChaCha20-Poly1305 (RFC 8439). The nonce is four zeros and the packet's number as a u64. The join has the number 0, and everything before its encrypted bytes is the additional data.

## Encrypted packets

| | |
|---|---|
| `d7` | |
| u8 | version, 1 |
| u64 | number. 1 for the first packet, then always one more |
| | encrypted records |
| 16 bytes | tag |

The first 10 bytes are the additional data. Ignore a number that came before, or that is more than 63 behind the highest one.

A record is u8 type, u16 size, and the body. Skip types that you do not know.

| Type | | Body |
|---|---|---|
| 0x01 ping | both | u32, any time in milliseconds. About once a second |
| 0x02 pong | both | the same number |
| 0x03 bye | both | u8 reason. Sent three times |
| 0x10 player | both | u8 player, u32 time, player state |
| 0x11 vehicle | both | u16 vehicle, u32 time, vehicle state |
| 0x12 pings | host | for each player: u8 player, u16 milliseconds |
| 0x13 voice | both | see [Voices](#voices) |
| 0x20 stream | both | u32 offset, bytes |
| 0x21 confirm | both | u32 offset: everything before it has come in |

Send something at least every 250 ms. After 10 seconds without a packet the other side is lost. The host ignores more than 300 packets a second from one player.

`time` is in milliseconds of the sender's own clock, and tells when it was so. It may start anywhere.

### Player state, 40 bytes

u16 flags, 3 × f32 position, 3 × small(400) velocity, small(3.2) heading, 3 × small(600) aim (from the position), u32 weapon hash, u16 vehicle or 0, i8 seat (-1 drives), u8 health in %, u8 armour in %, u8 shots, u8 jumps, u8 hits.

The last three only count up, and start again after 255. So nothing is missed when a packet gets lost.

Flags: 1 dead, 2 aims, 4 shoots, 8 crouches, 0x10 swims, 0x20 falls, 0x40 climbs, 0x80 reloads, 0x100 parachute, 0x200 sprints, 0x400 paused, 0x800 hidden.

Send it about 30 times a second. While nothing of it changes, every 200 ms is enough, and every 500 ms for a parked vehicle. Send the first three after a stop at full speed.

### Vehicle state, 39 bytes

u16 flags, 3 × f32 position, 4 × small(1) rotation (x, y, z, w), 3 × small(400) velocity, 3 × small(40) spin, small(1) steering, small(1) throttle, u8 health in %.

Flags: 1 engine, 2 lights, 4 high beams, 8 siren, 0x10 siren sound, 0x20 horn, 0x40 brake, 0x80 handbrake, 0x100 left blinker, 0x200 right blinker, 0x400 wrecked, 0x800 roof open.

Only the owner of a vehicle sends its state.

## Messages that must arrive

They go one after the other through the stream: u8 type, u16 size, body, at most 1600 bytes together. The stream is cut anywhere into stream records. The other side confirms up to where it has everything. Send everything again from the last confirmed byte when nothing was confirmed for 100 ms plus two pings. The time starts with the oldest byte that is on its way, not with the newest. At most 4096 bytes may be on their way.

| Type | To the host | From the host |
|---|---|---|
| 0x40 welcome | | u8 your number, u8 most players, text name of the game |
| 0x41 settings | | u8 players can hurt each other, u8 most players, then for each rule: u8 rule, u16 value |
| 0x42 player | | u8 player, text name, text menu |
| 0x43 gone | | u8 player, u8 reason |
| 0x44 look | u8 0, u8 0, look | u8 player, u8 version, look |
| 0x45 vehicle | u16 vehicle, u8 0, u8 0, build | u16 vehicle, u8 owner, u8 version, build |
| 0x46 vehicle gone | u16 vehicle | u16 vehicle |
| 0x47 owner | | u16 vehicle, u8 player |
| 0x48 chat | u8 0, text | u8 player (255: the host itself), text |
| 0x49 hit | u8 who was hit, u8 damage in %, u32 weapon | u8 who did it, u8 damage in %, u32 weapon |
| 0x4a animation | u8 0, u32 file, u32 clip, u8 loops | u8 player, the same |
| 0x4b custom | u8 player or 255 for all, u32 kind, up to 256 bytes | u8 player, the same |
| 0x4c world | u32 seconds since midnight, u32 weather | the same |
| 0x4d leader | | u8 player |
| 0x50 command | u8 command, u8 player, u16 number, text | |
| 0x51 level | | u8 player, u8 level: 0 player, 1 admin, 2 owner |
| 0x52 order | | u8 order, u8 admin (255: the host itself), u16 number, 3 × f32 position, text |

The welcome comes first. Skip types that you do not know.

- **look**: u64 model, u16 count (at most 200), count × u32. These are the hashes of the clothing parts. `0, x, part` means: the part in the look x.
- **build**: u64 model, text plate, u16 count (at most 320), count × u32 parts.
- **hit**: you tell whom you have hit. Their own menu takes the health away. The host drops it when players cannot hurt each other.
- **animation**: file 0 stops it.
- **leader**: time and weather come from this player. It is the one who came first. Ignore a time of 86400 or more.
- **custom**: for anything that your menu wants to tell others with the same menu. Ignore kinds that you do not know. Kind `0x474c5458` is for jobs, hands up, handcuffs, guns and meeting places: [link/xl_together.h](../link/xl_together.h) reads and writes it. Take handcuffs and guns only from somebody whose level (0x51) is 1 or 2.

Each player may spend 60 points a second: chat 10, look 5, vehicle 5, animation 4, custom 2, hit 1. A look or a changed vehicle can also be paid in the next two seconds. The host drops the rest, so do not send a changed vehicle more than five times a second.

## Rules

What the host sets for everybody. Your menu does what they say. Ignore rules that you do not know, and values out of range.

| | Rule | Values | Usual |
|---|---|---|---|
| 0 | damage between players, in % | 0 to 300 | 100 |
| 1 | how far voices go, in metres | 0 to 1000 (everybody) | 40 |
| 2 | radio channels | 0 off, 1 on | 1 |
| 3 | how far messages go, in metres | 0 to 1000 (everybody) | 1000 |
| 4 | names above heads | 0 as each player likes, 1 only near, 2 none | 0 |
| 5 | players on the map | 0 as each player likes, 1 none | 0 |
| 6 | police | 0 as usual, 1 none | 0 |
| 7 | guns | 0 allowed, 1 not | 0 |
| 8 | traffic and people | 0 as each player likes, 1 none, 2 a few, 3 as usual | 0 |
| 9 | time | 0 from the leader, 1 runs on the host, 2 stands still | 0 |
| 10 | clock, in minutes since midnight | 0 to 1439 | 720 |
| 11 | a day, in real minutes | 10 to 1440 | 120 |
| 12 | weather | 0 changes, 1 to 14 | 0 |
| 13 | speed limit for cars, in km/h | 0 none, to 500 | 0 |
| 14 | how high everybody jumps, in metres | 0 as usual, to 20 | 0 |
| 15 | how many times as fast everybody runs | 1 to 5 | 1 |
| 16 | cars | 0 as usual, 1 fast, 2 very fast | 0 |
| 17 | ammo | 0 as usual, 1 endless | 0 |
| 18 | dying | 0 as usual, 1 nobody can | 0 |
| 19 | speed of the game, in % | 25 to 100 | 100 |

The host takes care of 0, 1, 2 and 3 itself. While rule 9 is not 0, time and weather come from the host as 0x4c, and nobody else decides them.

## Admins

Somebody becomes an admin with the password for admins (command 1), or when the owner makes them one. The owner is the player on the computer that hosts. Nobody can do anything to somebody of the same level or a higher one.

| | Command | player | number | text |
|---|---|---|---|---|
| 1 | log in | | | password |
| 2 | set a rule | the rule | its value | |
| 3 | players can hurt each other | | 1 or 0 | |
| 4 | remove | who | | |
| 5 | ban | who | | |
| 6 | silence | who | 1 or 0 | |
| 7 | bring here | who, or 255 for all | | |
| 8 | hold still | who, or 255 for all | 1 or 0 | |
| 9 | heal | who, or 255 for all | | |
| 10 | announce | | | the text |
| 11 | make an admin, only for the owner | who | 1 or 0 | |
| 12 | lift all bans | | | |

Orders, which your menu does to its own player: 1 go to the position, 2 stay where you are (number 1) or move again (number 0), 3 heal, 4 show the text large.

## Voices

They go in voice records and not through the stream, as a late one is of no use.

To the host: u8 flags (1: you want to hear others), u8 your radio channel or 0, and then, when you talk: u8 way (0 near, 1 radio), u16 number, piece. Send the first two bytes every 2 seconds while you listen. After 6 seconds without them you get no voices.

From the host: u8 player, u8 way, u16 number, piece.

- The number goes up by one with each piece, so that you know when one is missing.
- The host gives a voice to those within the reach of rule 1. With way 1 it also goes to everybody on the same channel.
- You get at most 6 voices at the same time, the nearest ones.
- At most 70 pieces a second, and 240 bytes each. Ignore pieces of a kind that you do not know.

A piece is 20 ms of sound, 320 samples with 16,000 a second: u8 kind (1), i16 first value, u8 step (0 to 88), and 160 bytes IMA ADPCM, the low four bits first.

## Vehicles

- A new vehicle gets the number `(your number + 1) * 256 + 1 to 255`. Each player can share 8, and a game has at most 64. Driving the vehicles of others can bring a player above 8.
- The host answers with "vehicle gone" when it has no room. In a full game it takes away a vehicle that nobody sits in. If that was yours and you get in again, share it under a new number.
- When somebody takes the driver's seat, the host makes them the owner, unless the owner still drives.
- When the owner leaves, somebody else who sits in it becomes the owner. Otherwise it goes.

## Friend code

16 letters that say where a game is, like `7KQF-M2PX-9TRA-4WNB`. Each letter is 5 bits of `0123456789ABCDEFGHJKMNPQRSTVWXYZ`, the highest first. When reading one, take small letters too, I and L as 1, O as 0, and leave out spaces and dashes.

| Bits | |
|---|---|
| 32 | IPv4 address |
| 4 | port minus 38600, 0 to 14 |
| 34 | password, 0 for none in the code |
| 10 | check sum |

The password is 7 letters of the same alphabet, and these bits are its last 34. A host with any other password leaves them at 0, and players are asked for it.

The check sum: FNV-1a (32 bits) over the 4 bytes of the address and then the 38 bits after it as 5 bytes, the lowest first. Then `(x ^ x >> 10 ^ x >> 20) & 1023`.

A game at any other port has 20 letters: the address, the port itself in 16 bits, the password, and a check sum of 18 bits. This one goes over the address and the 50 bits after it as 7 bytes, and then `(x ^ x >> 18) & 262143`. LINK 1.1 and older can not read those.

## Before you give it to the game

Anything can come through a network. Check:

- **seat**: it exists in that vehicle.
- **model**: it is in the game, and it is a person or a vehicle.
- **animation**: the file exists. Stop waiting for it after some seconds.
- **weather**: it is one that the game has.

## Showing others

Show them a little late, so that there is always a newer state to move to. The library finds the right delay by itself, and moves them on by what it knows of their speed. When a new state does not fit to what it showed, it goes over to it in a moment. Only what is more than 15 metres away is shown there at once.
