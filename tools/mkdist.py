#!/usr/bin/env python3
"""mkdist.py [st|tt] [OUT]: SpriNT as a folder and a zip, from drives/distro and dist/.
st: for the ST and STE, 4 MB: programs for a 68000, without themes, EdWord Lite, the usual XGDOS.
tt: for the TT and Falcon: programs for a 68030 (those made with SpIDE with their themes) and XGDOSHI, the smoothed one.
A program has the same name in both, so the desktop's settings are the same.
Only what is named here goes in: no test programs, logs, settings, histories, or anything that is not ours or free."""
import os, sys, shutil, zipfile, fnmatch, re
top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D = os.path.join(top, 'drives', 'distro')
arg = sys.argv[1:]
TT = arg[:1] == ['tt']
if arg[:1] in (['st'], ['tt']): arg = arg[1:]
out = arg[0] if arg else os.path.join(top, 'build', 'SPR10TT' if TT else 'SPR10ST')
NOT = ('*.LOG', '*.HIS', '*.INF', '*.TMP', '.*', 'output.txt', '*.BAK', '*030*.*', '*040*.*', '*CF.PRG', '*CF.APP', 'CPUS.TXT', '*.ROM', 'RUNTEST.REX', 'MANSHOTS', 'TASKOLD.APP',
       'EDWLITE.PRG', 'TEXTBAS.PRG', 'SPIDEMAC.PRG', 'SELFTEST*', 'STEST*', 'TESTS', 'TEST', 'docs')
FILES = {
    '': ['EMUDESK.PRG', 'SPRPANEL.ACC', 'ALERT.ACC', 'LAUNCH.ACC', 'LAUNCH.ICN', 'ASSIGN.SYS'],
    'AUTO': ['SPRINT.PRG', 'XGDOS.PRG'], 'GEM': ['GEMAES.SYS', 'TYNDRUM.PIC'], 'GEMSYS': ['*'], 'DRIVERS': ['*'], 'CPX': ['*.CPX'], 'DEMOS': ['*'],
    'SPRINT': ['EXT2.CNF', 'SPRINT.CNF', 'SPRWIN.PRG', 'ext2.xfs', 'ramfs.xfs'], 'STREX': ['*'],
}
APPS = 'BACKER DEBASE EDCOUNTS EDWORD FARCHIVE FBENCH FCAL FCAP FCONTACT FDIFF FDRAW FFRACT FPAINT FSHEET FSOUND FVIEW GEORGE MSHELL SPECS SPIDE STOPUS TASKMAN TEXT XGDOS YCOPY'.split()
# never in these packages: only for SpriNTtoMac, or not ready
NEVER = ('*DOZE*', '*UAE*', 'AMIGA*', '*FMIDI*', '*FMUSE*', 'FMUS030*', '*MYBROWSE*', '*FMAIL*', '*JABBER*', 'XGDOSHI*', 'XGDOSMAC*', '*DASHER*', '*MARSHAL*')
# TT and Falcon: what is there for a 68030, under the name that the 68000's has
P030 = {
    'BACKER': 'SPIDE/BACKR030', 'DEBASE': 'SPIDE/DEBAS030', 'EDCOUNTS': 'SPIDE/EDCNT030', 'EDWORD': 'EDW030', 'FARCHIVE': 'FAR030', 'FBENCH': 'SPIDE/FBNCH030',
    'FCAL': 'SPIDE/FCAL030', 'FCONTACT': 'SPIDE/FCON030', 'FDIFF': 'SPIDE/FDIFF030', 'FDRAW': 'SPIDE/FDRAW030', 'FFRACT': 'SPIDE/FFRAC030', 'FPAINT': 'FPT030',
    'FSHEET': 'SPIDE/FSHT030', 'FSOUND': 'SPIDE/FSND030', 'FVIEW': 'FVW030', 'STOPUS': 'STO030', 'TEXT': 'SPIDE/TXT030',
}
XGDOSHI = os.path.join(top, '..', 'xgdos', 'XGDOSHI.PRG')
EMPTY = 'CLIPBRD HOME PRINTS'.split()
def bad(n): return any(fnmatch.fnmatch(n.upper(), p.upper()) for p in NOT)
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
        if not bad(n) and n != 'SPIDE' and (a, n) != ('MSHELL', 'STREX'): put(os.path.join(D, 'APPS', a, n), os.path.join(out, 'APPS', a, n.upper()))
def app(a, n): return os.path.join(out, 'APPS', a, n)
if TT:
    for a, n in P030.items():
        if not os.path.exists(app(a, a + '.PRG')): sys.exit('no ' + a + '.PRG to replace')
        shutil.copyfile(os.path.join(D, 'APPS', a, n + '.PRG'), app(a, a + '.PRG'))
    for a, n, m in (('FVIEW', 'FCV030.PRG', 'FCONV.PRG'), ('TASKMAN', 'TMAN030.APP', 'TASKMAN.APP'), ('TASKMAN', 'FLD030.APP', 'FLOAD.APP'), ('TASKMAN', 'FPL030.APP', 'FPULSE.APP')):
        if not os.path.exists(app(a, m)): sys.exit('no ' + m + ' to replace')
        shutil.copyfile(os.path.join(D, 'APPS', a, n), app(a, m))
    for x in ('PRG', 'TTP'): shutil.copyfile(os.path.join(D, 'STREX', 'RX030.' + x), os.path.join(out, 'STREX', 'RX.' + x))
    shutil.copyfile(XGDOSHI, os.path.join(out, 'AUTO', 'XGDOS.PRG'))
else:                                   # with XGDOS and 4 MB it is the one for an ST
    shutil.copyfile(os.path.join(D, 'APPS', 'EDWORD', 'EDWLITE.PRG'), app('EDWORD', 'EDWORD.PRG'))
    for n in ['SPIDE/SPIDE', 'TEXT/TEXT'] + [a + '/' + a for a, f in P030.items() if f.startswith('SPIDE/') and a not in ('FBENCH', 'TEXT')]:
        if b'\\THEME.INF' in open(os.path.join(out, 'APPS', n + '.PRG'), 'rb').read(): print('has themes, built before build-all.sh left them out:', n)
# the small Dasher; the one with the GPU's graphs is only for SpriNTtoMac
put(os.path.join(top, 'dasher', 'DASHER.PRG'), app('DASHER', 'DASHER.PRG'))
for n in ('e2tool.ttp', 'sprtest.ttp'): put(os.path.join(D, n), os.path.join(out, 'SPRINT', n.upper()))
# Staple-y's tour, and what he shows: a disk with long names, two programs with their themes
S = os.path.join(top, 'demos', 'stapley')
for n in ('STAPLEY.PRG', 'ART.BIN', 'TOURST.REX', 'OHNO.WAV', 'BANG.WAV', 'FONTS.RTF'): put(os.path.join(S, n), os.path.join(out, 'DEMOS', 'STAPLEY', n))
put(os.path.join(S, 'LONG.E2F'), os.path.join(out, 'IMAGES', 'LONG.E2F'))
for a, n in (('TASKMAN', 'TASKM030'), ('FCAL', 'FCAL030')): put(os.path.join(D, 'APPS', a, 'SPIDE', (n if TT else a) + '.PRG'), os.path.join(out, 'APPS', a, 'SPIDE', a + '.PRG'))
for d in EMPTY: os.makedirs(os.path.join(out, d), exist_ok=True)
# the desktop as it is at first: our programs, no drives of somebody's own
keep = []
for l in open(os.path.join(D, 'EMUDESK.INF'), encoding='latin-1', newline=''):
    m = re.search(r'C:\\APPS\\(\w+)', l)
    if m and m.group(1) not in APPS or 'FSELTEST' in l or l.startswith('#Z'): continue
    keep.append(l)
    if '\\TASKMAN.APP@' in l: keep.append(l.replace('TASKMAN\\TASKMAN.APP', 'DASHER\\DASHER.PRG').replace('/TaskMan@', '/Dasher@'))
open(os.path.join(out, 'EMUDESK.INF'), 'w', encoding='latin-1', newline='').write(''.join(keep))
p = os.path.join(out, 'SPRINT', 'SPRINT.CNF'); s = open(p, encoding='latin-1', newline='').read()
s = re.sub(r'(?m)^DEBUG_LEVEL=.*?(\r?)$', r'DEBUG_LEVEL=0\1', s); s = re.sub(r'(?m)^DEBUG_FILE=', '#DEBUG_FILE=', s)
open(p, 'w', encoding='latin-1', newline='').write(s)
for n, t in (('COPYING', 'COPYING.TXT'), ('doc/manual/SpriNT-ST.pdf', 'SPRINT.PDF')):
    if os.path.exists(os.path.join(top, n)): shutil.copyfile(os.path.join(top, n), os.path.join(out, t))
# what is on a TOS disk must have a TOS name
n = size = 0
with zipfile.ZipFile(out + '.ZIP', 'w', zipfile.ZIP_DEFLATED) as z:
    for a, ds, fs in os.walk(out):
        ds.sort()
        for x in ds + fs:
            if any(fnmatch.fnmatch(x.upper(), p) for p in NEVER) and os.path.join(a, x) not in (os.path.join(out, 'APPS', 'DASHER'), app('DASHER', 'DASHER.PRG')): sys.exit('must not be in the package: ' + os.path.join(a, x))
            if not re.fullmatch(r"[^.]{1,8}(\.[^.]{1,3})?", x): print('NOT a TOS name:', os.path.relpath(os.path.join(a, x), out))
        for f in sorted(fs):
            q = os.path.join(a, f); z.write(q, os.path.relpath(q, out)); n += 1; size += os.path.getsize(q)
        if not ds and not fs: z.write(a, os.path.relpath(a, out) + '/')
print(n, 'files,', size >> 10, 'KB; zip', os.path.getsize(out + '.ZIP') >> 10, 'KB')
