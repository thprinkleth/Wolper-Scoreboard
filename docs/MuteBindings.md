# Scoreboard mute bindings

The buttons use Paladins' existing chat ignore list and Vivox preferences.
UI clicks queue copied player identities. Collection resolves and applies them
on the game thread; a session reset discards old requests. No engine pointers
cross into rendering.

Native tracing on 2026-10-02 used the Windows x64 executable with file version
`1, 0, 6890, 0` and SHA-256
`0c51d381dfe9ecbc1f571ab36603478626375704f4e4e40482524a1adafd6f75`.
Addresses below are preferred-image addresses used only as tracing evidence.
Runtime bindings use signatures and relative targets.

| Path | Evidence in that executable |
| --- | --- |
| Chat toggle | `0x1415bdc90`: manager call at +9, query +20, unmute +45, mute +66; name is a borrowed `FString` |
| Voice setter in native scoreboard | `0x14153e630`: singleton through RIP-relative load +10, client +0x480, service +0x1f8 |
| Voice player identity | Setter call +0x8d reaches `0x14006db70`; constructs the 20-byte Hi-Rez identity from the numeric player ID |
| Vivox mute | Interface slot +0xa8 reaches `0x1400fdac0`; applies participant mute then stores preference |
| Vivox query | Interface slot +0xd8 reaches `0x1400fced0`; the native scoreboard queries the same slot in `0x14152ed90` |
| Saved preference | Setter's call +0x45 reaches `0x1400f7130` on its map at +0x3dc; 0 is unspecified, 1 unmuted, 2 muted |

All four signatures had exactly one match in this executable. A read-only check
of the running game confirmed the client/service chain and the two Vivox vtable
slots. Native preference reads use the same map accessor used when Vivox restores
participant mute; the accessor creates an unspecified entry if none exists.
The saved preference lets the button reflect mute before a talker joins or
before an asynchronous Vivox reply arrives.

Tempest packaging does not verify receipt of chat or audio in a live match.
Freshly installed standalone and companion modules still require in-game
mute/unmute and native-scoreboard synchronization checks.
