# Upstream files

`celeste.c`, `celeste.h` and `tilemap.h` are **ccleste 1.4.0**, byte for byte, from
<https://github.com/lemon32767/ccleste> (tag `v1.4.0`, commit `261d96f15af430b8111abc7a5250229246654f52`, 2021-11-24).
`test-tas.txt` is the same release's test input, used only by `tests/run_logic_test.sh`. Nothing in this folder is changed;
the one build-time change (`patches/gcc6-fixedp.patch`) is applied to a temporary copy.

| File | git blob sha1 |
|--|--|
| celeste.c | a6107f3f7268904b45b0af1b32ff66e92e435f68 |
| celeste.h | 360b647199ada4ce5fb0ef27c85ef47aa57c9ce1 |
| tilemap.h | 2ed7405c9b1852d32793d7f534786cc53d2e5cb4 |
| test-tas.txt | c0520b844ab4eeebc8d9d1a3c83213503afde0cb |

## Licence status

These files have no licence. ccleste's repository has none, and its author explains why in
[issue #11](https://github.com/lemon32767/ccleste/issues/11): `celeste.c` is "mostly a line-by-line translation of the original
source code" of the PICO-8 cartridge, which has no licence either (so its authors, Maddy Thorson and Noel Berry, keep the
copyright; the cartridge's page on the Lexaloffle BBS lists it as "No License"). The author of ccleste "doubts the original
developers care" how it is used, but does not offer a licence for the translated game code, and describes only "the fully
original source components (such as the SDL frontend code or the makefile)" as "WTFPL licensed or similar".

For that reason this repository's own licence (GPL-3.0-or-later, see `NOTICE.md`) does **not** cover this folder, and the
packaged port does not include the game's graphics, sounds or music: the player supplies them.
