# ext2 for SpriNT

`e2core.c` / `e2core.h`: reading, writing and making ext2 file systems, for an
image file on a TOS disk. Shared by the image program for plain TOS and by
`EXT2.XFS` (neither is written yet). No global variables, no libc, 16 bit
`int` safe.

* Files, folders, symbolic and hard links, names up to 255 characters, blocks
  of 1, 2 or 4 KB, images up to 2 GB. ext3 and ext4 are refused.
* **Order of writes**: stopped at any block written, an image has at worst lost
  space and what was being changed; `e2fsck` puts it right. An image that was
  not unmounted is not mounted for writing until it has been checked.
* **Short names** (`e2_short`): names that are 8.3 already stay, in upper case.
  Others become up to four letters or digits, four more worked out from the
  whole name, and the extension (`Long File Name.text` is `LONGGO13.TEX`).
  A-Z and 0-9 only, never `~`. The same name always gives the same short name,
  and a folder never gets two files with the same one (`E2_ECLASH`).
* Upper and lower case are kept but do not make names different.
* One caller at a time for now; the locks come with the driver.

`test/run.sh` runs the tests on Linux (gcc, e2fsprogs).
