# RTPlay

A small module player for the STE, TT, Falcon and SpriNTtoMac, to hear what SpriNT's real-time threads do. Three threads: the window, a worker that reads and unpacks, and the sound (nice -20). It is 30 KB, and plays a module where it was loaded, without a second copy.

- **Play, Stop, Next, Load, Dir, List**: Dir plays all modules of a folder, one after the other; the next one is unpacked while the last pattern of this one plays. List shows the folder in a window: a click plays that one, and then those after it
- the last button chooses the rate: about 6, 12, 25 or 50 kHz (8, 12, 25 or 50 on a Falcon)
- an 8 MHz STE under SpriNT needs about 42% for four channels at 12 kHz, 49% at 25 and 60% at 50. For that FAST.C and FAST.S make code while the song plays: one piece for each pair of pitches. More than four channels are mixed the old way, at 12 kHz
- the sound is ready 0.6 s ahead: SpriNT cannot interrupt the TOS while that opens the screen of a new workspace
- the line below the title: position, channels, how often the sound came too late, and how much was left at the worst moment
- M.K. and its relatives, 1 to 8 channels (nCHN, FLT4, OCTA, CD81...), the old ones with 15 samples, and all of them packed with PowerPacker; long names where the drive has them. No S3M or XM
- `RTPLAY.PRG C:\MUSIC\SONG.MOD` or a folder with a `\` at the end starts it with that

The player, mixer and sound are from [FTracker](https://github.com/FrankBRetro/ftracker). `make` with the spasm project beside this one. MIT licence, Copyright (c) 2026 Francis C Bullen.
