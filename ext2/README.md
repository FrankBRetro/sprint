# ext2 for SpriNT

`e2core.c` / `e2core.h`: reading, writing and making ext2 file systems, for an
image file on a TOS disk. Shared by `E2TOOL.TTP`, the image program with
windows (not written yet) and `EXT2.XFS`. No global variables, no libc, 16 bit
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

## EXT2.XFS: images as drives

Put `EXT2.XFS` next to `SPRINT.CNF`, and with it a text file `EXT2.CNF`:

    E: C:\IMAGES\APPS.E2F
    F: C:\IMAGES\OLD.E2F RO

A drive letter that is not in use, the image with its full path, and `RO` for
reading only. Up to four images. The driver needs SpriNT, not MiNT.

* Two seconds after the last change (ten at most) everything is written and the
  image is marked clean: then the machine can be switched off.
* An image that was in use when the machine went down is checked and repaired
  at the next start. A badly damaged one can only be read.
* While an image is mounted SpriNT lets nobody delete, rename or write to its
  file.
* Programs that know 8.3 names only see the short names. A whole path can have
  127 characters.

## The other parts

* `e2check.c`: finds and repairs what a crash leaves behind. Serious damage is
  reported and left alone.
* `e2img.c`: making and opening image files, copying folders in and out.
* `e2tool.c`: **E2TOOL.TTP**, for plain TOS. Without arguments it lists its
  commands; `e2tool TEST.IMG test` makes a 3 MB image and tests everything.

`test/run.sh` runs the tests on Linux (gcc, e2fsprogs).
