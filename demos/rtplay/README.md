# RTPlay

A small module player for the STE, TT, Falcon and SpriNTtoMac, to hear what SpriNT's real-time threads do. Three threads: the window, a worker that reads and unpacks, and the sound (nice -20). It is 30 KB, and plays a module where it was loaded, without a second copy.

- **Play, Stop, Next, Load, Dir**: Dir plays all modules of a folder, one after the other. The next one is unpacked while the last pattern of this one plays
- the last button chooses the rate: about 6, 12, 25 or 50 kHz (8, 12, 25 or 50 on a Falcon). An 8 MHz STE plays four channels at 12 kHz with time left; eight take nearly all of it, better at 6
- the line below the title: position, channels, how often the sound came too late, and how much was left at the worst moment
- M.K. and its relatives, 1 to 8 channels (nCHN, FLT4, OCTA, CD81...), the old ones with 15 samples, and all of them packed with PowerPacker; long names where the drive has them. No S3M or XM
- `RTPLAY.PRG C:\MUSIC\SONG.MOD` or a folder with a `\` at the end starts it with that

The player, mixer and sound are from [FTracker](https://github.com/FrankBRetro/ftracker). `make` with the spasm project beside this one. MIT licence, Copyright (c) 2026 Francis C Bullen.
