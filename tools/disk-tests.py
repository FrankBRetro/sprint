#!/usr/bin/env python3
# SpriNT - Sprint is Not TOS
# Copyright (C) 2027 Francis C Bullen
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
"""Does SpriNT damage a disk?

    tools/disk-tests.py                 all of them
    tools/disk-tests.py 1 3 SEED=7      some, with other numbers
    tools/disk-tests.py check IMAGE     only look at an image
    tools/disk-tests.py self            damages images in many ways: is each of them noticed?

Makes a disk image with three partitions (and an ext2 image on one of them),
starts SpriNT in Hatari with it, and lets several programs create, append,
overwrite, rename, copy and delete files at the same time.  Some of them are
killed while they write, and one partition is filled until it is full.  Then
it reads the image itself, and believes nothing that the Atari has said:

  * the two FATs are the same; no cluster is in two files, none is lost,
    and each file has as many as its size needs
  * each folder is in order, and there is no file that nobody made
  * every byte of every file is what was written there last
  * the files that were there before are as they were
  * nothing has been written outside the partitions, nor into boot sectors
  * e2fsck finds nothing in the ext2 image (if it is installed)

tests/acsidrv.c is the disk driver, so the file system is that of Atari's ROM.
Needs HATARI and ROMS as tools/installer-tests.py does."""
import array
import os
import random
import shutil
import struct
import subprocess
import sys
import time

TOP = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
OUT = os.environ.get('DISKTESTS', os.path.join(TOP, 'drives', 'tests', 'disk'))
ROMS = os.environ.get('ROMS', os.path.join(TOP, 'drives'))
S, BLOCK, NBLOCK = 512, 4096, 50
STE = '--machine ste --cpulevel 0 --addr24 on --mmu off --memsize 4 --fpu none --monitor rgb'
FALCON = '--machine falcon --cpulevel 3 --addr24 off --mmu on --memsize 14 --ttram 0 --dsp none --fpu 68882 --monitor rgb'
TT = '--machine tt --cpulevel 3 --addr24 off --mmu on --memsize 4 --ttram 0 --fpu 68882 --monitor vga'
ST = '--machine st --cpulevel 0 --addr24 on --mmu off --memsize 4 --fpu none --monitor rgb'

# what the image has: (first sector, sectors, bytes per logical sector).  Two sectors to a cluster, as TOS wants it
PARTS = [(64, 60000, 1024), (61000, 160000, 8192), (222000, 8000, 512)]
LETTERS = 'DEF'

WORK = """W D 1 {n} {s}1
W D 2 {n} {s}2
W D 3 {n} {s}3
W E 4 {n} {s}4
R D 5 {n} {s}5
R E 6 {n} {s}6
C D 7 {n} {s}15
V D 50 0 {s}7
GO
"""
FULL = """F F 1 0 {s}8
F F 2 0 {s}9
W D 7 {n} {s}10
GO
"""
LONG = """W G 8 {n} {s}11
W G 9 {n} {s}12
W D 10 {n} {s}13
V D 51 0 {s}14
GO
"""
ONE = ''.join('SEQ %s\n' % l for l in (WORK + FULL).split('\n') if l and l[0] in 'WRF')

# number, name, ROM, machine, with SpriNT, what to do, steps
TESTS = [
    ('1', 'STE, TOS 2.06: several programs at once', 'tos206uk.img', STE, True, WORK, 150),
    ('2', 'STE, TOS 2.06: the disk is full', 'tos206uk.img', STE, True, FULL, 120),
    ('3', 'STE, TOS 2.06: an ext2 image on the disk', 'tos206uk.img', STE, True, LONG, 120),
    ('4', 'STE, TOS 1.62: all of it', 'tos162uk-a.img', STE, True, WORK + FULL + LONG, 80),
    ('5', 'ST, TOS 1.04: all of it', 'tos104uk.img', ST, True, WORK + FULL + LONG, 80),
    ('6', 'ST, TOS 1.02: all of it', 'tos102uk.img', ST, True, WORK + FULL + LONG, 80),
    ('7', 'STE, TOS 1.06: all of it', 'tos106uk.img', STE, True, WORK + FULL + LONG, 80),
    ('8', 'Mega STE, TOS 2.05: all of it', 'tos205us.img', STE.replace('--machine ste', '--machine megaste'), True, WORK + FULL + LONG, 80),
    ('9', 'TT, TOS 3.06: all of it', 'tos36.rom', TT, True, WORK + FULL + LONG, 80),
    ('10', 'Falcon, TOS 4.04: all of it', 'TOS404.IMG', FALCON, True, WORK + FULL + LONG, 80),
    ('11', 'Falcon, TOS 4.00: all of it', 'tos400.rom', FALCON, True, WORK + FULL + LONG, 80),
    ('12', 'Falcon, TOS 4.92: all of it', 'Tos492.img', FALCON, True, WORK + FULL + LONG, 80),
    ('13', 'STE, TOS 2.06 without SpriNT, one after the other', 'tos206uk.img', STE, False, ONE, 80),
    ('14', 'ST, TOS 1.02 without SpriNT, one after the other', 'tos102uk.img', ST, False, ONE, 60),
    ('15', 'Falcon, TOS 4.04 without SpriNT, one after the other', 'TOS404.IMG', FALCON, False, ONE, 60),
]


def pattern(seed):
    v = seed * 65599 & 0xffffffff
    return b''.join(struct.pack('>L', (v + i * 0x01000193) & 0xffffffff) for i in range(BLOCK // 4))


def contents(size, seeds):
    return b''.join(pattern(s) for s in seeds)[:size]


REF = {'R%d.DAT' % n: (n * 3001 + 17, [(1000 * n + i) & 0xffff for i in range(NBLOCK)]) for n in range(20)}


# ---- making an image -----------------------------------------------------

class Part:
    """A FAT16 partition of an image that is open"""
    def __init__(self, f, first, secs):
        self.f, self.first, self.secs = f, first, secs
        b = self.b = self.read(0, 512)
        self.bps, self.spc, self.res, self.nfat, self.root = struct.unpack_from('<HBHBH', b, 11)
        self.fs = struct.unpack_from('<H', b, 22)[0]
        self.clus = self.bps * self.spc
        self.rootat = (self.res + self.nfat * self.fs) * self.bps
        self.data = self.rootat + self.root * 32
        self.n = (secs * S - self.data) // self.clus

    def read(self, at, n):
        self.f.seek(self.first * S + at)
        return self.f.read(n)

    def write(self, at, b):
        self.f.seek(self.first * S + at)
        self.f.write(b)

    def fat(self, which=0):
        a = array.array('H', self.read((self.res + which * self.fs) * self.bps, (self.n + 2) * 2))
        if sys.byteorder == 'big':
            a.byteswap()
        return a

    def cluster(self, c):
        return self.read(self.data + (c - 2) * self.clus, self.clus)


def entry(name, attr, cluster, size):
    a, _, b = name.partition('.')
    n = name.ljust(11) if name in ('.', '..') else a.ljust(8) + b.ljust(3)
    return n.encode() + struct.pack('<B10xHHHL', attr, 12 << 11, 47 << 9 | 33, cluster, size)


def make(path, ext2):
    """the image, with \\REF in each partition and the ext2 image on the first"""
    with open(path, 'wb+') as f:
        f.truncate((PARTS[-1][0] + PARTS[-1][1] + 64) * S)
        mbr = bytearray(512)
        for i, (first, secs, bps) in enumerate(PARTS):
            struct.pack_into('<BBBBBBBBLL', mbr, 446 + 16 * i, 0, 1, 1, 0, 6, 254, 255, 255, first, secs)
            b = bytearray(512)
            total, root, spc, k = secs * S // bps, 512, 2, 1
            fs = ((total // spc + 2) * 2 + bps - 1) // bps
            b[0:11] = b'\xe9\0\0SPRINT  '
            struct.pack_into('<HBHBHHBHHHLL', b, 11, bps, spc, k, 2, root, total if total < 65536 else 0, 0xf8, fs, 63, 255,
                             first, total if total >= 65536 else 0)
            b[510:512] = b'\x55\xaa'
            f.seek(first * S)
            f.write(b)
            p = Part(f, first, secs)
            fat, nxt = array.array('H', [0]) * (fs * bps // 2), 2
            fat[0], fat[1] = 0xfff8, 0xffff

            def put(data):
                nonlocal nxt
                n, a = max(1, (len(data) + p.clus - 1) // p.clus), nxt
                for j in range(n):
                    fat[a + j] = a + j + 1 if j < n - 1 else 0xffff
                p.write(p.data + (a - 2) * p.clus, data)
                nxt += n
                return a
            ref = put(b'\0' * p.clus)
            d = entry('.', 16, ref, 0) + entry('..', 16, 0, 0)
            for n, (size, seeds) in REF.items():
                d += entry(n, 32, put(contents(size, seeds)), size)
            p.write(p.data + (ref - 2) * p.clus, d)
            shared = put(b'\0' * p.clus)
            p.write(p.data + (shared - 2) * p.clus, entry('.', 16, shared, 0) + entry('..', 16, 0, 0))
            top = entry('REF', 16, ref, 0) + entry('SHARED', 16, shared, 0)
            if not i and ext2:
                with open(ext2, 'rb') as e:
                    b = e.read()
                top += entry('LONG.E2F', 32, put(b), len(b))
            p.write(p.rootat, top)
            if sys.byteorder == 'big':
                fat.byteswap()
            for j in (0, 1):
                p.write((k + j * fs) * bps, fat.tobytes())
        mbr[510:512] = b'\x55\xaa'
        f.seek(0)
        f.write(mbr)
        for a, b in gaps():             # something to recognise between the partitions
            f.seek(a * S)
            f.write(b'\xa5\x5a' * ((b - a) * S // 2))


def gaps():
    at, out = 1, []
    for first, secs, _ in PARTS:
        out.append((at, first))
        at = first + secs
    return out + [(at, at + 64)]


def floppy(path, files):
    """a 720 KB disk with {name: contents}, one level of folders; Hatari has no folder as a drive before TOS 1.04"""
    img, fat, nxt = bytearray(1440 * S), [0xff9, 0xfff] + [0] * 711, [2]
    struct.pack_into('<HBHBHHBHHH', img, 11, 512, 2, 1, 2, 112, 1440, 0xf9, 3, 9, 2)

    def put(data, least=1):
        k, a = max(least, (len(data) + 1023) // 1024), nxt[0]
        if a + k > 713:
            sys.exit('too much for a floppy disk')
        for i in range(k):
            fat[a + i] = a + i + 1 if i < k - 1 else 0xfff
        img[14 * S + (a - 2) * 1024:14 * S + (a - 2) * 1024 + len(data)] = data
        nxt[0] += k
        return a
    top, dirs = b'', {}
    for n, b in files.items():
        d, _, n = n.rpartition('/')
        e = entry(n, 32, put(b), len(b)) if n else b''
        if d:
            dirs[d] = dirs.get(d, b'') + e
        else:
            top += e
    for d, b in dirs.items():
        a = nxt[0]
        put(entry('.', 16, a, 0) + entry('..', 16, 0, 0) + b, 2)
        top += entry(d, 16, a, 0)
    img[7 * S:7 * S + len(top)] = top
    for j in (1, 4):
        for i, v in enumerate(fat):
            p = j * S + i * 3 // 2
            if i & 1:
                img[p] |= (v & 15) << 4
                img[p + 1] = v >> 4
            else:
                img[p] = v & 255
                img[p + 1] |= v >> 8
    with open(path, 'wb') as f:
        f.write(img)


def from_floppy(path, folder, to):
    """the files of a folder of it"""
    with open(path, 'rb') as f:
        img = f.read()

    def chain(c):
        out = b''
        while 2 <= c < 713:
            out += img[14 * S + (c - 2) * 1024:14 * S + (c - 1) * 1024]
            p = S + c * 3 // 2
            v = img[p] | img[p + 1] << 8
            c = v >> 4 if c & 1 else v & 0xfff
        return out

    def names(b):
        for i in range(0, len(b), 32):
            e = b[i:i + 32]
            if e[0] and e[0] != 0xe5 and e[0] != 0x2e:
                yield (e[:8].decode().rstrip() + '.' + e[8:11].decode().rstrip()).rstrip('.'), struct.unpack_from('<HL', e, 26)
    for n, (c, size) in names(img[7 * S:14 * S]):
        if n == folder:
            for m, (c2, size2) in names(chain(c)):
                with open(os.path.join(to, m), 'wb') as f:
                    f.write(chain(c2)[:size2].replace(b'\r\n', b'\n'))


# ---- looking at it -------------------------------------------------------

def walk(p, say):
    """{name: (size, [cluster...])} of a partition; say() gets what is wrong"""
    fat, other = p.fat(0), p.fat(1)
    if fat != other:
        say('the two FATs differ, first at cluster %d' % next(i for i in range(len(fat)) if fat[i] != other[i]))
    if fat[0] & 0xff != 0xf8:
        say('the FAT does not begin as it did')
    owner, found = {}, {}

    def chain(c, name):
        out = []
        while True:
            if not 2 <= c < p.n + 2:
                say('%s: cluster %d does not exist' % (name, c))
                break
            if c in owner:
                say('cluster %d is in %s and in %s' % (c, owner[c], name))
                break
            owner[c] = name
            out.append(c)
            n = fat[c]
            if n >= 0xfff8:
                break
            if n in (0, 1):
                say('%s: its chain ends in a free cluster' % name)
                break
            c = n
        return out

    def folder(data, path, me, up):
        seen, ended = set(), False
        for i in range(0, len(data), 32):
            e = data[i:i + 32]
            if e[0] == 0:
                ended = True
                continue
            if ended:
                say('%s: an entry behind the end of the folder' % (path or '\\'))
                break
            if e[0] == 0xe5 or e[11] & 8:
                continue
            c, size = struct.unpack_from('<HL', e, 26)
            n = e[0:8].decode('latin-1').rstrip()
            x = e[8:11].decode('latin-1').rstrip()
            name = n + ('.' + x if x else '')
            if name in ('.', '..'):
                if c != (me if name == '.' else up):
                    say('%s%s points to cluster %d' % (path, name, c))
                continue
            if name in seen:
                say('%s%s is there twice' % (path, name))
            seen.add(name)
            if not all(ch.isalnum() or ch in '_~-$#' for ch in n + x):
                say('%s%r: no name of a file' % (path, name))
            if e[11] & 16:
                ch = chain(c, path + name)
                found[path + name + '\\'] = (0, ch)
                folder(b''.join(p.cluster(k) for k in ch), path + name + '\\', c, me)
            else:
                ch = chain(c, path + name) if c else []
                found[path + name] = (size, ch)
                need = (size + p.clus - 1) // p.clus
                if len(ch) != need and not (not size and len(ch) == 1):
                    say('%s%s: %d bytes in %d clusters' % (path, name, size, len(ch)))

    folder(p.read(p.rootat, p.root * 32), '', 0, 0)
    lost = [c for c in range(2, p.n + 2) if fat[c] and fat[c] != 0xfff7 and c not in owner]
    return found, lost


def compare(p, found, name, size, seeds, say):
    if name not in found:
        say('%s is missing' % name)
        return
    has, ch = found[name]
    if has != size:
        say('%s has %d bytes, not %d' % (name, has, size))
        return
    b, w = b''.join(p.cluster(c) for c in ch)[:size], contents(size, seeds)
    if b != w:
        b = b.ljust(size, b'\0') if b.ljust(size, b'\0') != w else b'\xff' * size    # (a chain that is too short)
        at = next(i for i in range(size) if b[i] != w[i])
        say('%s: wrong from byte %d on (%d bytes are)' % (name, at, sum(x != y for x, y in zip(b, w))))


def lists(man):
    """what the programs have noted: {(drive, who): {name: (size, seeds)}}"""
    out = {}
    for n in sorted(os.listdir(man)) if os.path.isdir(man) else []:
        with open(os.path.join(man, n)) as f:
            lines = f.read().split('\n')
        out[n[0], n[1:-4]] = {l.split()[0]: (int(l.split()[1]), [int(x) for x in l.split()[2:]]) for l in lines if l and l != 'END'}
        if 'END' not in lines:
            out[n[0], n[1:-4]]['(the list is not complete)'] = (0, [])
    return out


def check(path, man, killed, work):
    """all that is wrong with an image, and what was looked at"""
    bad, noted, nfiles, nbytes = [], lists(man), 0, 0
    with open(path, 'rb') as f:
        for a, b in gaps():
            f.seek(a * S)
            if f.read((b - a) * S) != b'\xa5\x5a' * ((b - a) * S // 2):
                bad.append('something was written between the partitions, sectors %d to %d' % (a, b - 1))
        f.seek(0)
        if f.read(512)[510:] != b'\x55\xaa':
            bad.append('the partition table is damaged')
        for i, (first, secs, bps) in enumerate(PARTS):
            def say(t, d=LETTERS[i]):
                bad.append('%s: %s' % (d, t))
            p = Part(f, first, secs)
            if (p.bps, p.spc, p.b[510:]) != (bps, 2, b'\x55\xaa'):
                say('the boot sector is damaged')
                continue
            found, lost = walk(p, say)
            if lost:
                say('%d clusters are lost: %s' % (len(lost), lost[:8]))
            want = {'REF\\' + n: v for n, v in REF.items()}
            for (d, who), l in noted.items():
                if d == LETTERS[i]:
                    want.update(l)
            for n, (size, seeds) in want.items():
                compare(p, found, n, size, seeds, say)
                nfiles, nbytes = nfiles + 1, nbytes + size
            for n in found:
                if n.endswith('\\') or n in want or n == 'LONG.E2F' or (killed and n.startswith('VICTIM\\')):
                    continue
                say('%s: nobody made it' % n)
            if 'LONG.E2F' in found:
                size, ch = found['LONG.E2F']
                with open(os.path.join(work, 'LONG.E2F'), 'wb') as e:
                    e.write(b''.join(p.cluster(c) for c in ch)[:size])
        if any(d == 'G' for d, _ in noted):
            e = os.path.join(work, 'LONG.E2F')
            if shutil.which('e2fsck'):
                r = subprocess.run(['e2fsck', '-fn', e], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if r.returncode:
                    bad.append('G: e2fsck: ' + ' / '.join(r.stdout.decode('latin-1').split('\n')[1:6]))
            if shutil.which('debugfs'):
                d = os.path.join(work, 'long')
                shutil.rmtree(d, ignore_errors=True)
                os.makedirs(d)
                subprocess.run(['debugfs', '-R', 'rdump / ' + d, e], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                have = {os.path.relpath(os.path.join(a, n), d).replace(os.sep, '\\').upper(): os.path.join(a, n)
                        for a, _, ns in os.walk(d) for n in ns}
                want = {n.upper(): v for (g, _), l in noted.items() if g == 'G' for n, v in l.items()}
                for n, (size, seeds) in want.items():
                    nfiles, nbytes = nfiles + 1, nbytes + size
                    if n not in have:
                        bad.append('G: %s is missing' % n)
                        continue
                    with open(have[n], 'rb') as g:
                        if g.read() != contents(size, seeds):
                            bad.append('G: %s has other contents' % n)
                bad += ['G: %s: nobody made it' % n for n in have if n not in want]
                shutil.rmtree(d, ignore_errors=True)
            else:
                bad.append('G: not looked at, debugfs is not installed')
    return bad, '%d files, %d KB' % (nfiles, nbytes >> 10)


# ---- running it ----------------------------------------------------------

def hatari():
    for p in [os.environ.get('HATARI', '')] + ['/Applications/Hatari.app/Contents/MacOS/' + n for n in ('Hatari', 'hatari')]:
        if p and os.path.isfile(p):
            return p
    return shutil.which('hatari') or sys.exit("can't find Hatari; set HATARI=/path/to/hatari")


def run(t, seed):
    num, name, rom, machine, sprint, what, steps = t
    work = os.path.join(OUT, num)
    shutil.rmtree(work, ignore_errors=True)
    c = os.path.join(work, 'C')
    os.makedirs(os.path.join(c, 'AUTO'))
    os.makedirs(os.path.join(c, 'SPRINT'))
    print('%s %s' % (num, name), flush=True)
    for a, b in [('tests/acsidrv.prg', 'AUTO/ACSIDRV.PRG'), ('tests/disktest.prg', 'DISKTEST.PRG')] + \
            ([('src/sprint.prg', 'AUTO/SPRINT.PRG'), ('ext2/ext2.xfs', 'SPRINT/EXT2.XFS')] if sprint else [('tests/disktest.prg', 'AUTO/ZTEST.PRG')]):
        shutil.copyfile(os.path.join(TOP, a), os.path.join(c, b))
    e2 = None
    if 'W G' in what:
        if not shutil.which('mke2fs'):
            print('   mke2fs is not installed: without the ext2 image')
            what = ''.join(l + '\n' for l in what.split('\n') if l and ' G ' not in l)
        else:
            e2 = os.path.join(work, 'new.e2f')
            with open(e2, 'wb') as f:
                f.truncate(6 << 20)
            subprocess.run(['mke2fs', '-q', '-F', '-t', 'ext2', '-b', '1024', '-I', '128', '-O', 'none,filetype,sparse_super', e2], check=True)
            # the folders that the programs expect
            subprocess.run(['debugfs', '-w', '-f', '-', e2], input=b'rmdir lost+found\nmkdir SHARED\n', stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            subprocess.run(['e2fsck', '-fy', e2], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            with open(os.path.join(c, 'SPRINT', 'EXT2.CNF'), 'w') as f:
                f.write('G: D:\\LONG.E2F\r\n')
    with open(os.path.join(c, 'SPRINT', 'SPRINT.CNF'), 'w') as f:
        f.write('PREEMPT_KERNEL=YES\r\nINIT=C:\\DISKTEST.PRG\r\n')
    with open(os.path.join(c, 'DISKTEST.INF'), 'w') as f:
        f.write(what.format(n=steps, s=seed).replace('\n', '\r\n'))
    os.makedirs(os.path.join(c, 'MAN'), exist_ok=True)
    img, fifo, log = os.path.join(work, 'disk.img'), os.path.join(work, 'fifo'), os.path.join(c, 'DISKTEST.LOG')
    make(img, e2)
    if e2:
        os.remove(e2)
    bad, _ = check(img, os.path.join(work, 'none'), False, work)
    if bad:
        sys.exit('the new image is not in order: ' + '; '.join(bad))
    boot, flop = ['--harddrive', c, '--gemdos-drive', 'C'], os.path.join(work, 'boot.st')
    if '102' in rom:
        log = os.path.join(work, 'printer.txt')
        d = {'MAN/': b''}
        for a, _, ns in os.walk(c):
            for n in ns:
                with open(os.path.join(a, n), 'rb') as f:
                    d[os.path.relpath(os.path.join(a, n), c).replace(os.sep, '/')] = f.read()
        floppy(flop, {k: d[k] for k in sorted(d)})          # AUTO in the order of the names
        boot = ['--disk-a', flop, '--fastfdc', 'on', '--printer', log, '--protect-floppy', 'off']
    a = [hatari(), '--tos', os.path.join(ROMS, rom)] + boot + ['--ide-master' if 'falcon' in machine else '--acsi', img if 'falcon' in machine else '0=' + img, '--fast-boot', 'on', '--confirm-quit', 'off',
         '--log-file', os.path.join(work, 'hatari.log'), '--cmd-fifo', fifo, '--sound', 'off', '--fast-forward', 'on', '--conout', '2',
         '--screenshot-dir', work] + machine.split()
    if 'USTEST' in os.environ:          # a Hatari that plays UltraSatan as device 1
        with open(os.path.join(work, 'us.img'), 'wb') as f:
            f.truncate(1 << 20)
        a += ['--acsi', '1=' + os.path.join(work, 'us.img')]
    began = last = time.time()
    with open(os.path.join(work, 'console.txt'), 'w') as out:
        p = subprocess.Popen(a, stdout=out, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    shown, bad, lines = 0, [], []
    while True:
        time.sleep(.3)
        if os.path.exists(log):
            with open(log, encoding='latin-1') as f:
                lines = f.read().replace('\r', '').split('\n')[:-1]
        for l in lines[shown:]:
            last = time.time()
            if l.startswith('FAIL'):
                bad.append(l[5:])
            print('   ' + l, flush=True)
        shown = len(lines)
        if 'DONE' in lines:
            break
        if p.poll() is not None or time.time() - last > 400:
            bad.append('Hatari has ended' if p.poll() is not None else 'nothing more comes')
            break

    def send(s):
        with open(fifo, 'w') as f:
            f.write(s + '\n')
    if p.poll() is None:
        try:
            send('hatari-shortcut screenshot')
            time.sleep(.5)
            send('hatari-shortcut quit')
            p.wait(10)
        except (OSError, subprocess.TimeoutExpired):
            p.kill()
            p.wait()
    if '102' in rom:
        from_floppy(flop, 'MAN', os.path.join(c, 'MAN'))
    wrong, looked = check(img, os.path.join(c, 'MAN'), 'V D' in what, work)
    for l in wrong[:20]:
        print('   DISK ' + l)
    if len(wrong) > 20:
        print('   and %d more' % (len(wrong) - 20))
    print('   the disk: %s; %s looked at; %d s' % ('%d FAULTS' % len(wrong) if wrong else 'in order', looked, time.time() - began), flush=True)
    bad += wrong
    if not bad:
        os.remove(img)                  # a bad one stays
    return not bad


def self_test():
    """what the check is worth"""
    work = os.path.join(OUT, 'self')
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    img, missed = os.path.join(work, 'disk.img'), 0
    p0, p1 = PARTS[0][0], PARTS[1][0]

    def fat_set(f, first, secs, c, v, both=True):
        p = Part(f, first, secs)
        for j in (0, 1) if both else (1,):
            p.write((p.res + j * p.fs) * p.bps + 2 * c, struct.pack('<H', v))

    def flip(f, at, x=1):
        f.seek(at)
        b = f.read(1)[0]
        f.seek(at)
        f.write(bytes([b ^ x]))

    def of(f, i, name):
        p = Part(f, *PARTS[i][:2])
        return p, walk(p, lambda t: None)[0][name][1]

    def dirent(f, i, name, off, x):
        p, ch = of(f, i, 'REF\\')
        n = 2 + list(REF).index(name)
        flip(f, p.first * S + p.data + (ch[0] - 2) * p.clus + 32 * n + off, x)

    def crossed(f):
        p, a = of(f, 0, 'REF\\R5.DAT')
        _, b = of(f, 0, 'REF\\R9.DAT')
        fat_set(f, *PARTS[0][:2], a[1], b[3])

    def bit(f, i, name, k, at):
        p, ch = of(f, i, name)
        flip(f, p.first * S + p.data + (ch[k] - 2) * p.clus + at, 4)

    ways = {
        'one bit in a file': lambda f: bit(f, 0, 'REF\\R19.DAT', 11, 77),
        'the last byte of a file': lambda f: bit(f, 1, 'REF\\R0.DAT', 0, 16),
        'two clusters of a file changed places': lambda f: [fat_set(f, *PARTS[0][:2], a, b) for ch in [of(f, 0, 'REF\\R9.DAT')[1]]
                                                           for a, b in ((ch[2], ch[4]), (ch[4], ch[3]), (ch[3], ch[5]))],
        'a cluster in two files': crossed,
        'a lost cluster': lambda f: fat_set(f, *PARTS[1][:2], 4000, 0xffff),
        'the second FAT only': lambda f: fat_set(f, *PARTS[0][:2], 4000, 0xffff, False),
        'a chain that is too short': lambda f: fat_set(f, *PARTS[0][:2], of(f, 0, 'REF\\R7.DAT')[1][3], 0xffff),
        'a chain into nowhere': lambda f: fat_set(f, *PARTS[0][:2], of(f, 0, 'REF\\R7.DAT')[1][3], 0xff00),
        'a chain into a free cluster': lambda f: fat_set(f, *PARTS[0][:2], of(f, 0, 'REF\\R7.DAT')[1][3], 5000),
        'the size of a file': lambda f: dirent(f, 0, 'R3.DAT', 28, 1),
        'the name of a file': lambda f: dirent(f, 1, 'R4.DAT', 1, 1),
        'a file is gone': lambda f: dirent(f, 1, 'R4.DAT', 0, ord('R') ^ 0xe5),
        'a folder that ends too early': lambda f: dirent(f, 0, 'R4.DAT', 0, ord('R')),
        'a boot sector': lambda f: flip(f, p1 * S + 13),
        'between the partitions': lambda f: flip(f, (p0 - 1) * S + 511),
        'behind the last one': lambda f: flip(f, (PARTS[-1][0] + PARTS[-1][1]) * S),
    }
    for name, damage in ways.items():
        make(img, None)
        with open(img, 'rb+') as f:
            damage(f)
        bad, _ = check(img, os.path.join(work, 'none'), False, work)
        print('%-8s%-40s%s' % ('noticed' if bad else 'MISSED', name, bad[0] if bad else ''))
        missed += not bad
    os.remove(img)
    print('\n%d of %d noticed' % (len(ways) - missed, len(ways)))
    sys.exit(bool(missed))


def main():
    args, seed = sys.argv[1:], 1
    if args and args[0] == 'check':
        bad, looked = check(args[1], os.path.join(os.path.dirname(os.path.abspath(args[1])), 'C', 'MAN'), True, os.path.dirname(os.path.abspath(args[1])))
        print('\n'.join(bad) or 'in order', looked)
        sys.exit(bool(bad))
    if args == ['self']:
        self_test()
    for a in args[:]:
        if a.upper().startswith('SEED='):
            seed = int(a[5:])
            args.remove(a)
        elif a in ('-h', '--help', 'help'):
            sys.exit(__doc__)
    todo = [t for t in TESTS if not args or t[0] in args]
    good = [run(t, seed) for t in todo]
    print('\n%d of %d in order' % (sum(good), len(good)))
    sys.exit(not all(good))


if __name__ == '__main__':
    main()
