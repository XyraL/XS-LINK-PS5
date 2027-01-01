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

The 64 encrypted bytes of a join: text name (at most 23 letters), text menu (at most 23 letters), u8 flags, then zeros. Flag 1 means that this one has no game of its own and cannot decide time and weather.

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
| 0x20 stream | both | u32 offset, bytes |
| 0x21 confirm | both | u32 offset: everything before it has come in |

Send something at least every 250 ms. After 10 seconds without a packet the other side is lost. The host ignores more than 300 packets a second from one player.

`time` is in milliseconds of the sender's own clock, and tells when it was so. It may start anywhere.

### Player state, 40 bytes

u16 flags, 3 × f32 position, 3 × small(400) velocity, small(3.2) heading, 3 × small(600) aim (from the position), u32 weapon hash, u16 vehicle or 0, i8 seat (-1 drives), u8 health in %, u8 armour in %, u8 shots, u8 jumps, u8 hits.

The last three only count up, and start again after 255. So nothing is missed when a packet gets lost.

Flags: 1 dead, 2 aims, 4 shoots, 8 crouches, 0x10 swims, 0x20 falls, 0x40 climbs, 0x80 reloads, 0x100 parachute, 0x200 sprints, 0x400 paused, 0x800 hidden.

Send it 20 times a second.

### Vehicle state, 39 bytes

u16 flags, 3 × f32 position, 4 × small(1) rotation (x, y, z, w), 3 × small(400) velocity, 3 × small(40) spin, small(1) steering, small(1) throttle, u8 health in %.

Flags: 1 engine, 2 lights, 4 high beams, 8 siren, 0x10 siren sound, 0x20 horn, 0x40 brake, 0x80 handbrake, 0x100 left blinker, 0x200 right blinker, 0x400 wrecked, 0x800 roof open.

Only the owner of a vehicle sends its state.

## Messages that must arrive

They go one after the other through the stream: u8 type, u16 size, body, at most 1600 bytes together. The stream is cut anywhere into stream records. The other side confirms up to where it has everything. Send everything again from the last confirmed byte when nothing was confirmed for 100 ms plus two pings. The time starts with the oldest byte that is on its way, not with the newest. At most 4096 bytes may be on their way.

| Type | To the host | From the host |
|---|---|---|
| 0x40 welcome | | u8 your number, u8 most players, text name of the game |
| 0x41 settings | | u8 players can hurt each other, u8 most players |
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

The welcome comes first. Skip types that you do not know.

- **look**: u64 model, u16 count (at most 200), count × u32. These are the hashes of the clothing parts. `0, x, part` means: the part in the look x.
- **build**: u64 model, text plate, u16 count (at most 320), count × u32 parts.
- **hit**: you tell whom you have hit. Their own menu takes the health away. The host drops it when players cannot hurt each other.
- **animation**: file 0 stops it.
- **leader**: time and weather come from this player. It is the one who came first. Ignore a time of 86400 or more.
- **custom**: for anything that your menu wants to tell others with the same menu. Ignore kinds that you do not know.

Each player may spend 60 points a second: chat 10, look 5, vehicle 5, animation 4, custom 2, hit 1. A look or a changed vehicle can also be paid in the next two seconds. The host drops the rest, so do not send a changed vehicle more than five times a second.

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

## Before you give it to the game

Anything can come through a network. Check:

- **seat**: it exists in that vehicle.
- **model**: it is in the game, and it is a person or a vehicle.
- **animation**: the file exists. Stop waiting for it after some seconds.
- **weather**: it is one that the game has.

## Showing others

Show them a little late, so that there is always a newer state to move to. 100 ms is enough in most networks. The library finds the right delay by itself.
