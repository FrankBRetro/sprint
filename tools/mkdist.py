#!/usr/bin/env python3
"""mkdist.py [st|tt|mac] [OUT]: SpriNT as a folder and a zip, from drives/distro and dist/.
st: for the ST and STE, 4 MB: programs for a 68000, without themes, EdWord Lite, the usual XGDOS.
tt: for the TT and Falcon: programs for a 68030 (those made with SpIDE with their themes) and XGDOSHI, the smoothed one.
mac: drive C of SpriNTtoMac.app, only a folder: what its own drive has goes in, too, by name.
A program has the same name in both, so the desktop's settings are the same.
Only what is named here goes in: no test programs, logs, settings, histories, or anything that is not ours or free."""
import os, sys, shutil, zipfile, fnmatch, re, time
sys.dont_write_bytecode = True
top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(top, 'tools'))
import apps
D = os.path.join(top, 'drives', 'distro')
M = os.path.join(top, '..', 'SpriNTtoMac', 'drive')
arg = sys.argv[1:]
TT, MAC = arg[:1] == ['tt'], arg[:1] == ['mac']
if arg[:1] in (['st'], ['tt'], ['mac']): arg = arg[1:]
out = arg[0] if arg else os.path.join(top, 'build', 'SPR10MAC' if MAC else 'SPR10TT' if TT else 'SPR10ST')
# what a Mac leaves in folders and zips: never in a package
MACJUNK = ('.*', '__MACOSX', 'ICON\r', '*.DS_STORE')
NOT = ('*.LOG', '*.HIS', '*.INF', '*.TMP', '.*', 'output.txt', '*.BAK', '*030*.*', '*040*.*', '*CF.PRG', '*CF.APP', 'CPUS.TXT', '*.ROM', 'RUNTEST.REX', 'MANSHOTS', 'TASKOLD.APP',
       'EDWLITE.PRG', 'TEXTBAS.PRG', 'SPIDEMAC.PRG', 'SELFTEST*', 'STEST*', 'TESTS', 'TEST', 'docs')
if MAC:                                 # it has the ones for a 68030 beside the others, and SpIDE's versions
    NOT = tuple(x for x in NOT if x not in ('*030*.*', 'CPUS.TXT', 'SPIDEMAC.PRG')) + ('EXPORTS', 'TUNEZ', 'MUSIC', 'SRC', '*.ST', '*.MSA', '*.$$$', '*.KEY', '*.MOD', '*.XM', '*.S3M', '*.IT', '*.M3U', '*.MP3', '*.SNDH')
FILES = {
    '': ['EMUDESK.PRG', 'SPRPANEL.ACC', 'ALERT.ACC', 'LAUNCH.ACC', 'LAUNCH.ICN', 'ASSIGN.SYS'],
    'AUTO': ['SPRINT.PRG', 'XGDOS.PRG'], 'GEM': ['GEMAES.SYS', 'TYNDRUM.PIC'], 'GEMSYS': ['*'], 'DRIVERS': ['*'], 'CPX': ['*.CPX'], 'DEMOS': ['*'],
    'SPRINT': ['EXT2.CNF', 'SPRINT.CNF', 'SPRWIN.PRG', 'ext2.xfs', 'ramfs.xfs'], 'STREX': ['*'],
}
APPS = 'BACKER DEBASE EDWORD FARCHIVE FBENCH FCAL FCAP FCONTACT FDIFF FDRAW FFRACT FSHEET FSOUND FVIEW GEORGE MSHELL SPECS SPIDE STOPUS TASKMAN TEXT XGDOS YCOPY'.split()
# never in these packages: only for SpriNTtoMac, or not ready
NEVER = ('*DOZE*', '*UAE*', 'AMIGA*', '*FMIDI*', '*FMUSE*', 'FMUS030*', '*MYBROWSE*', '*FMAIL*', '*JABBER*', 'XGDOSHI*', 'XGDOSMAC*', '*DASHER*', '*MARSHAL*', '*EDCOUNTS*', '*FPAINT*')
# TT and Falcon: what is there for a 68030, under the name that the 68000's has
P030 = {
    'BACKER': 'BACKR030', 'DEBASE': 'DEBAS030', 'EDWORD': 'EDW030', 'FARCHIVE': 'FAR030',
    'FCAL': 'FCAL030', 'FCONTACT': 'FCON030', 'FDIFF': 'FDIFF030', 'FDRAW': 'FDRAW030', 'FFRACT': 'FFRAC030',
    'FSHEET': 'FSHT030', 'FSOUND': 'FSND030', 'FVIEW': 'FVW030', 'STOPUS': 'STO030', 'TEXT': 'TXT030',
}
ONLY = 'BACKER DEBASE FCAL FCONTACT FDIFF FDRAW FFRACT FSHEET FSOUND TEXT'.split()    # they only exist as SpIDE programs
# the SpIDE versions of the others, in their folder SPIDE: the one for a 68030
SPIDE030 = {'EDWORD': 'EDWRD030', 'FARCHIVE': 'FAR030', 'FBENCH': 'FBNCH030', 'FVIEW': 'FVIEW030', 'MSHELL': 'MSH030', 'TASKMAN': 'TASKM030'}
# only for SpriNTtoMac: from its own drive (folder: the files)
MACAPPS = {'ATARI': 'ATARI.PRG', 'FMUSE': '*', 'FTRACKER': '*', 'MIXER': 'MIXER.APP', 'MIDI': '*', 'QUICKRT': '*', 'MARSHAL': 'MARSHAL.PRG', 'DASHER': 'DASHER.APP'}
TUNES = [n + '.MOD' for n in 'EFFECTS ELISE ENTERTNR GREENSLV GYMNOPED INVENT13 TOCCATA TURKISH'.split()]
UAECNF = ('GAMES.UAE', 'WB13.UAE', 'WB204.UAE', 'WB31.UAE')
MACACCS = ('PROCBAR.ACC', 'PULSE.APP', 'GPUPULSE.APP')          # what is in the menu bar
MACDEMOS = 'FIRE FLIGHT GALAXY LINES LOUPE PLANET PLASMA PROCS SCENES SHAPES SHAPEUI TEAPOT TEAPOTS WATER'.split()
XGDOSHI = os.path.join(top, '..', 'xgdos', 'XGDOSHI.PRG')
EMPTY = 'CLIPBRD HOME PRINTS'.split()
def bad(n): return any(fnmatch.fnmatch(n.upper(), p.upper()) for p in NOT + MACJUNK)
def put(src, dst):
    if os.path.isdir(src):
        for n in sorted(os.listdir(src)):
            if not bad(n): put(os.path.join(src, n), os.path.join(dst, n.upper()))
        return
    os.makedirs(os.path.dirname(dst), exist_ok=True); shutil.copyfile(src, dst)
if os.path.exists(out): sys.exit(out + ' is there already: move it away first')
for d, names in FILES.items():
    for n in sorted(os.listdir(os.path.join(D, d))):
        if any(fnmatch.fnmatch(n.upper(), p.upper()) for p in names) and not bad(n): put(os.path.join(D, d, n), os.path.join(out, d, n.upper()))
for a in APPS:
    for n in sorted(os.listdir(os.path.join(D, 'APPS', a))):
        if not bad(n) and (n != 'SPIDE' or MAC) and (a, n) != ('MSHELL', 'STREX'): put(os.path.join(D, 'APPS', a, n), os.path.join(out, 'APPS', a, n.upper()))
if MAC:
    put(os.path.join(D, 'APPS', 'FDESK'), os.path.join(out, 'APPS', 'FDESK'))
    for a, p in MACAPPS.items():
        for n in sorted(os.listdir(os.path.join(M, 'APPS', a))):
            if fnmatch.fnmatch(n.upper(), p) and not bad(n): put(os.path.join(M, 'APPS', a, n), os.path.join(out, 'APPS', a, n.upper()))
    # the Amiga, by name: no Kickstart, Workbench, disk or setting of somebody's own. The settings are those of its repository
    for n in ('UAE.TTP', 'AMIGA.PRG', 'COPYING', 'README.TXT'): put(os.path.join(M, 'APPS', 'A-UAE', n), os.path.join(out, 'APPS', 'A-UAE', n))
    for n in UAECNF: put(os.path.join(top, '..', 'a-uae', 'configs', n), os.path.join(out, 'APPS', 'A-UAE', n))
    for n, t in (('KICK', 'Your Kickstart files (.ROM) go here: see README.TXT, one folder up.'), ('DISKS', 'The images of your disks (.ADF) go here: see README.TXT, one folder up.')):
        os.makedirs(os.path.join(out, 'APPS', 'A-UAE', n)); open(os.path.join(out, 'APPS', 'A-UAE', n, 'HERE.TXT'), 'w', newline='').write(t + '\r\n')
    # the PC and its disk: FreeDOS and OpenGEM (their sources: README.TXT there), and our own programs for it.  And fMIDI with its own piece
    for n in ('DOZE.PRG', 'C.IMG', 'LICENSE.TXT', 'README.TXT'): put(os.path.join(M, 'APPS', 'DOZE', n), os.path.join(out, 'APPS', 'DOZE', n))
    for n in ('FMIDI.PRG', 'FMID030.PRG', 'CPUS.TXT', 'DEMO.MID'): put(os.path.join(M, 'APPS', 'FMIDI', n), os.path.join(out, 'APPS', 'FMIDI', n))
    shutil.copyfile(os.path.join(top, '..', 'fMIDI', 'LICENSE'), os.path.join(out, 'APPS', 'FMIDI', 'LICENSE.TXT'))
    # FTracker's own tunes, by name: they are CC0 (its MUSIC/README.md); no other module gets into it
    for n in TUNES: shutil.copyfile(os.path.join(M, 'APPS', 'FTRACKER', 'MUSIC', n), os.path.join(os.makedirs(os.path.join(out, 'APPS', 'FTRACKER', 'MUSIC'), exist_ok=True) or out, 'APPS', 'FTRACKER', 'MUSIC', n))
    for n in MACACCS: put(os.path.join(M, n), os.path.join(out, n))
    for n in MACDEMOS: put(os.path.join(M, 'DEMOS', n + '.APP'), os.path.join(out, 'DEMOS', n + '.APP'))
if MAC:                                 # Stapley and the tour: what is in the repository, no game of anybody's
    T = os.path.join(top, '..', 'SpriNTtoMac', 'apps', 'tour')
    for n in sorted(os.listdir(T)):
        if n.upper() == n and n.split('.')[-1] in ('REX', 'WAV', 'ICS', 'RTF', 'TXT', 'VCF', 'CSV', 'XM'): put(os.path.join(T, n), os.path.join(out, 'TOUR', n))
    for n in ('MAIN.FRM', 'MARSHAL.C', 'MARSHAL.PRJ'): put(os.path.join(T, '..', 'marshal', n), os.path.join(out, 'APPS', 'MARSHAL', 'SRC', n))    # the tour builds it with SpIDE
    put(os.path.join(M, 'TOUR', 'TOUR.PRG'), os.path.join(out, 'TOUR', 'TOUR.PRG'))
    for n in ('STAPLEY.APP', 'STAPLEY.TXT'): put(os.path.join(M, 'STAPLEY', n), os.path.join(out, 'STAPLEY', n))
def app(a, n): return os.path.join(out, 'APPS', a, n)
if MAC:                                 # its processors are 68030s: what the usual name starts is made for them
    for a, n in [(a, P030[a]) for a in ONLY] + [('FDESK', 'FDESK030')] + [(a + '/SPIDE', n) for a, n in SPIDE030.items()]:
        f = app(a, n + '.PRG')
        if os.path.exists(f): shutil.copyfile(f, app(a, a.split('/')[0] + '.PRG'))
if TT:
    for a, n in P030.items():
        if not os.path.exists(app(a, a + '.PRG')): sys.exit('no ' + a + '.PRG to replace')
        shutil.copyfile(os.path.join(D, 'APPS', a, n + '.PRG'), app(a, a + '.PRG'))
    for a, n, m in (('FVIEW', 'FCV030.PRG', 'FCONV.PRG'), ('TASKMAN', 'TMAN030.APP', 'TASKMAN.APP'), ('TASKMAN', 'FLD030.APP', 'FLOAD.APP'), ('TASKMAN', 'FPL030.APP', 'FPULSE.APP')):
        if not os.path.exists(app(a, m)): sys.exit('no ' + m + ' to replace')
        shutil.copyfile(os.path.join(D, 'APPS', a, n), app(a, m))
    for x in ('PRG', 'TTP'): shutil.copyfile(os.path.join(D, 'STREX', 'RX030.' + x), os.path.join(out, 'STREX', 'RX.' + x))
    shutil.copyfile(XGDOSHI, os.path.join(out, 'AUTO', 'XGDOS.PRG'))
elif not MAC:                           # with XGDOS and 4 MB it is the one for an ST
    shutil.copyfile(os.path.join(D, 'APPS', 'EDWORD', 'EDWLITE.PRG'), app('EDWORD', 'EDWORD.PRG'))
    for n in ['SPIDE/SPIDE', 'TEXT/TEXT'] + [a + '/' + a for a in ONLY if a != 'TEXT']:
        if b'\\THEME.INF' in open(os.path.join(out, 'APPS', n + '.PRG'), 'rb').read(): print('has themes, built before build-all.sh left them out:', n)
# the small Dasher; the one with the GPU's graphs is only for SpriNTtoMac
if not MAC: put(os.path.join(top, 'dasher', 'DASHER.PRG'), app('DASHER', 'DASHER.PRG'))
for n in ('e2tool.ttp', 'sprtest.ttp'): put(os.path.join(D, n), os.path.join(out, 'SPRINT', n.upper()))
# Staple-y's tour, and what he shows: a disk with long names, a program with its themes
S = os.path.join(top, 'demos', 'stapley')
for n in ('STAPLEY.PRG', 'ART.BIN', 'TOURST.REX', 'OHNO.WAV', 'BANG.WAV', 'FONTS.RTF'): put(os.path.join(S, n), os.path.join(out, 'DEMOS', 'STAPLEY', n))
put(os.path.join(S, 'LONG.E2F'), os.path.join(out, 'IMAGES', 'LONG.E2F'))
put(os.path.join(D, 'APPS', 'TASKMAN', 'SPIDE', ('TASKM030' if TT or MAC else 'TASKMAN') + '.PRG'), app('TASKMAN', 'SPIDE/TASKMAN.PRG'))
for d in EMPTY: os.makedirs(os.path.join(out, d), exist_ok=True)
# Window Movement (acc/motion.c) as it is at first, whatever was last saved on the drive that this is made from:
# whole windows while they are moved and sized, sliders that scroll, whole bytes, growing boxes, flying windows
f = os.path.join(out, 'CPX', 'MOTION.CPX'); b = bytearray(open(f, 'rb').read()); i = 540 + int.from_bytes(b[514:518], 'big')
if b[512:514] != b'\x60\x1a' or b[i:i + 2] not in (b'SM', b'\0\0'): sys.exit('MOTION.CPX is not as mkdist.py knows it')
b[i:i + 14] = b'SM' + b''.join(n.to_bytes(2, 'big') for n in ((1, 1, 1, 0, 0, 1) if MAC else (0, 0, 0, 1, 0, 1))); open(f, 'wb').write(b)
# the desktop as it is at first: our programs, no drives of somebody's own
keep = []
for l in open(os.path.join(D, 'EMUDESK.INF'), encoding='latin-1', newline=''):
    m = re.search(r'C:\\APPS\\([\w-]+)', l)
    if m and m.group(1) not in APPS + (['FDESK', 'A-UAE', 'DOZE', 'FMIDI'] + list(MACAPPS) if MAC else []) or 'FSELTEST' in l or l.startswith('#Z'): continue
    keep.append(l)
    if '*.TXT@' in l: keep[-1] = l.replace('*.TXT@ 200', '@ 300')        # texts: SprWin, as long as nobody else is chosen for them
open(os.path.join(out, 'EMUDESK.INF'), 'w', encoding='latin-1', newline='').write(apps.add(''.join(keep), out)[0])
p = os.path.join(out, 'SPRINT', 'SPRINT.CNF'); s = open(p, encoding='latin-1', newline='').read()
s = re.sub(r'(?m)^DEBUG_LEVEL=.*?(\r?)$', r'DEBUG_LEVEL=0\1', s); s = re.sub(r'(?m)^DEBUG_FILE=', '#DEBUG_FILE=', s)
if 'setenv STREX' not in s: s = s.replace('setenv TERM ', 'setenv STREX c:\\strex\r\nsetenv TERM ' if '\r\n' in s else 'setenv STREX c:\\strex\nsetenv TERM ', 1)      # where our programs find it
open(p, 'w', encoding='latin-1', newline='').write(s)
for n, t in (('COPYING', 'COPYING.TXT'), ('doc/manual/SpriNT-ST.pdf', 'SPRINT.PDF')):
    if os.path.exists(os.path.join(top, n)): shutil.copyfile(os.path.join(top, n), os.path.join(out, t))
# for those who write programs: the guide, headers, examples, and how it works inside
W = os.path.join(top, '..', 'SpriNTtoMac')
for f, n in (('doc/manual/SpriNT-Dev.pdf', 'DEVELOP.PDF'), ('develop/SPIDE.PDF', 'SPIDE.PDF'), ('develop/spraes.h', 'SPRAES.H'), ('include/sprthrd.h', 'SPRTHRD.H'), ('include/sprthrd.c', 'SPRTHRD.C'), ('include/sprthrd.S', 'SPRTHRD.S'),
             ('fullscr/sprfull.h', 'SPRFULL.H'), ('fullscr/fullscr.txt', 'FULLSCR.TXT'), ('src/mintfs.h', 'MINTFS.H'), ('doc/DESIGN.md', 'DESIGN.TXT'), ('doc/MEMORY-PROTECTION.txt', 'MEMPROT.TXT'),
             (W + '/kernel/spraudio.h', 'SPRAUDIO.H'), (W + '/doc/AUDIO.txt', 'AUDIO.TXT'), (W + '/doc/WINDOWS-AS-LAYERS.txt', 'WINDOWS.TXT'), (W + '/doc/SHAPES-FOR-SPIDE.txt', 'SHAPES.TXT'), (W + '/doc/LOCKS.txt', 'LOCKS.TXT'),
             ('develop/worker.c', 'EXAMPLES/WORKER.C'), ('demos/passball.c', 'EXAMPLES/PASSBALL.C'), ('fullscr/fullscr.c', 'EXAMPLES/FULLSCR.C'), ('xfs/ramfs.c', 'EXAMPLES/RAMFS.C'),
             *(('demos/rtplay/' + x, 'EXAMPLES/RTPLAY/' + x.upper()) for x in ('RTPLAY.C', 'PLAY.C', 'SONG.C', 'SOUND.C', 'UNPACK.C', 'LIST.C', 'LIST.H', 'TRACK.H', 'SPRAUDIO.H', 'MIX.S', 'FAST.C', 'FAST.S', 'RTPLAY.PRJ', 'LICENSE'))):
    q = os.path.join(out, 'DEVELOP', *n.split('/')); os.makedirs(os.path.dirname(q), exist_ok=True)
    b = open(os.path.join(top, f), 'rb').read()
    open(q, 'wb').write(b if n.endswith('.PDF') else b.replace(b'\r\n', b'\n').replace(b'\n', b'\r\n'))      # the lines of an Atari's text
if MAC:                                 # bundle.sh takes it from here; no installer
    bad_ones = [os.path.join(a, x) for a, ds, fs in os.walk(out) for x in ds + fs if x not in TUNES and any(fnmatch.fnmatch(x.upper(), p) for p in ('*MYBROWSE*', '*FMAIL*', '*JABBER*', 'LTR*', '*.MOD', '*.SNDH', '*.ROM', '*.ADF', '*.HDF'))]
    if bad_ones: sys.exit('must not be in the app: ' + ', '.join(bad_ones[:9]))
    print('drive C for SpriNTtoMac.app:', out); sys.exit()
# the installer, and what it puts into the AUTO folder: make installer
for f, n in (('install/INSTALL.PRG', 'INSTALL.PRG'), ('boot/sprboot.prg', 'SPRBOOT.PRG')):
    if not os.path.exists(os.path.join(top, f)): sys.exit(f + ' is not there: make installer')
    shutil.copyfile(os.path.join(top, f), os.path.join(out, n))
# README.TXT: what is in the package and where its source is
GH = 'https://github.com/FrankBRetro/'
REPOS = (
    ('SpriNT, Dasher, demos', 'sprint', 'kernel, SprWin, control panel, installer'), ('AES and desktop', 'fAES', 'based on EmuTOS'),
    ('XGDOS', 'xgdos', 'outline fonts and printing'), ('LINES', 'BlitBench2', 'lines: processor and blitter'), ('STREX', 'STREX', 'scripts'),
    ('Backer', 'backer', 'backups'), ('Debase', 'debase', 'database'), ('EdWord', 'edword', 'word processor'),
    ('FArchive', 'farchive', 'archives'), ('Fbench', 'fbench', 'benchmark'), ('FCal', 'fcal', 'calendar'), ('FCap', 'fcap', 'pictures of the screen'),
    ('FContact', 'fcontact', 'address book'), ('FDiff', 'fdiff', 'compares files'), ('FDraw', 'fdraw', 'drawing'), ('FFract', 'ffract', 'fractals'),
    ('FSheet', 'fsheet', 'spreadsheet'), ('FSound', 'fsound', 'sound editor'), ('FView', 'fview', 'viewer and converter'),
    ('GEORGE', 'george', 'Dragon 32 emulator'), ('MShell', 'mshell', 'console, shells, commands'), ('SPECS', 'SpeX', 'ZX Spectrum emulator'),
    ('SpIDE', 'spasm', 'programming: C and assembler'), ('STopus', 'STopus', 'file manager'), ('TaskMan', 'taskman', 'task manager'), ('TeXT', 'TeXT', 'text editor'),
    ('YCopy', 'ycopy', 'copies floppy disks'))
t = ['SpriNT 1.0 "Tyndrum" - Sprint is Not TOS', '=' * 40, '', 'For the ' + ('TT and Falcon.' if TT else 'ST and STE, 4 MB.'), '',
     'Start INSTALL.PRG: it asks where SpriNT should go. The manual is SPRINT.PDF.', '',
     'SpriNT is free software under the GNU General Public License, version 2 or', 'later (COPYING.TXT). The other programs have their own licence in their folder.', '',
     'Sources, news and a place to report problems:', '']
for a, r, w in REPOS: t += ['%s: %s' % (a, w), '  ' + GH + r, '']
t += ['The AES and the desktop are based on EmuTOS by the EmuTOS development team', '(https://emutos.sourceforge.io). Thank you! Please report problems with this', 'version to us and not to them.', '',
      'The fonts in GEMSYS were donated by Bitstream Inc.: see GEMSYS\\COPYING.TXT.', '', 'Copyright (C) 2026 Francis C Bullen', '']
if max(map(len, t)) > 79: sys.exit('README.TXT is too wide')
open(os.path.join(out, 'README.TXT'), 'w', encoding='ascii', newline='').write('\r\n'.join(t))
# what is on a TOS disk must have a TOS name
n = size = 0
with zipfile.ZipFile(out + '.ZIP', 'w', zipfile.ZIP_DEFLATED) as z:
    for a, ds, fs in os.walk(out):
        ds.sort()
        for x in ds + fs:
            if any(fnmatch.fnmatch(x.upper(), p) for p in NEVER) and os.path.join(a, x) not in (os.path.join(out, 'APPS', 'DASHER'), app('DASHER', 'DASHER.PRG')): sys.exit('must not be in the package: ' + os.path.join(a, x))
            if not re.fullmatch(r"[^.]{1,8}(\.[^.]{1,3})?", x): print('NOT a TOS name:', os.path.relpath(os.path.join(a, x), out))
        for f in sorted(fs) + ([] if ds or fs else ['']):       # an empty folder is an entry itself
            q = os.path.join(a, f)
            i = zipfile.ZipInfo(os.path.relpath(a, out).replace(os.sep, '/') + '/' if not f else os.path.relpath(q, out).replace(os.sep, '/'),
                                time.localtime(os.path.getmtime(q))[:6])
            i.create_system, i.external_attr, i.compress_type = 0, 0x20 if f else 0x10, zipfile.ZIP_DEFLATED if f else zipfile.ZIP_STORED     # as from a PC or an ST
            if not f: z.writestr(i, b''); continue
            with open(q, 'rb') as h: z.writestr(i, h.read())
            n += 1; size += os.path.getsize(q)
# look at the zip itself: nothing of a Mac in it, neither files nor what it adds to an entry
with zipfile.ZipFile(out + '.ZIP') as z:
    for i in z.infolist():
        if i.extra or i.comment or any(fnmatch.fnmatch(x.upper(), p) for x in i.filename.split('/') if x for p in MACJUNK): sys.exit('from a Mac, must not be in the zip: ' + i.filename)
        if z.open(i).read(4) == b'\0\5\26\7': sys.exit('an AppleDouble file: ' + i.filename)
    if z.testzip(): sys.exit('the zip is damaged')
print(n, 'files,', size >> 10, 'KB; zip', os.path.getsize(out + '.ZIP') >> 10, 'KB')
