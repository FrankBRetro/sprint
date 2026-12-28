#!/usr/bin/env python3
"""mkdist.py [OUT]: SpriNT for the ST, STE, TT and Falcon as a folder and a zip, from drives/distro and dist/.
Only what is named here goes in: no test programs, logs, settings, histories, or anything that is not ours or free.
Programs for a 68000 (they run on all of them); those for a 68030 only where that is worth it."""
import os, sys, shutil, zipfile, fnmatch, re
top = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
D = os.path.join(top, 'drives', 'distro')
out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(top, 'build', 'SPRINT10')
NOT = ('*.LOG', '*.HIS', '*.INF', '*.TMP', '.*', 'output.txt', '*.BAK', '*030*.*', '*040*.*', '*CF.PRG', 'CPUS.TXT', '*.ROM', 'RUNTEST.REX', 'MANSHOTS', 'TASKOLD.APP',
       'EDWLITE.PRG', 'TEXTBAS.PRG', 'SPIDEMAC.PRG', 'SELFTEST*', 'STEST*', 'TESTS', 'TEST', 'docs')
FILES = {
    '': ['EMUDESK.PRG', 'SPRPANEL.ACC', 'ALERT.ACC', 'LAUNCH.ACC', 'LAUNCH.ICN', 'ASSIGN.SYS'],
    'AUTO': ['SPRINT.PRG', 'XGDOS.PRG'], 'GEM': ['GEMAES.SYS'], 'GEMSYS': ['*'], 'DRIVERS': ['*'], 'CPX': ['*.CPX'], 'DEMOS': ['*'],
    'SPRINT': ['EXT2.CNF', 'SPRINT.CNF', 'SPRWIN.PRG', 'ext2.xfs', 'ramfs.xfs'], 'STREX': ['*'],
}
APPS = 'BACKER DEBASE EDCOUNTS EDWORD FARCHIVE FBENCH FCAL FCAP FCONTACT FDIFF FDRAW FFRACT FMUSE FPAINT FSHEET FSOUND FVIEW GEORGE MSHELL SPECS SPIDE STOPUS TASKMAN TEXT XGDOS YCOPY'.split()
# never in this package: only for SpriNTtoMac or the Falcon, or not ready
NEVER = ('*DOZE*', '*UAE*', 'AMIGA*', '*FMIDI*', '*MYBROWSE*', '*FMAIL*', '*JABBER*', 'XGDOSHI*', 'XGDOSMAC*', '*DASHER*', '*MARSHAL*')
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
for n in ('e2tool.ttp', 'sprtest.ttp'): put(os.path.join(D, n), os.path.join(out, 'SPRINT', n.upper()))
for d in EMPTY: os.makedirs(os.path.join(out, d), exist_ok=True)
# the desktop as it is at first: our programs, no drives of somebody's own
keep = []
for l in open(os.path.join(D, 'EMUDESK.INF'), encoding='latin-1', newline=''):
    m = re.search(r'C:\\APPS\\(\w+)', l)
    if m and m.group(1) not in APPS or 'FSELTEST' in l or l.startswith('#Z'): continue
    keep.append(l)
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
            if any(fnmatch.fnmatch(x.upper(), p) for p in NEVER): sys.exit('must not be in the package: ' + os.path.join(a, x))
            if not re.fullmatch(r"[^.]{1,8}(\.[^.]{1,3})?", x): print('NOT a TOS name:', os.path.relpath(os.path.join(a, x), out))
        for f in sorted(fs):
            q = os.path.join(a, f); z.write(q, os.path.relpath(q, out)); n += 1; size += os.path.getsize(q)
        if not ds and not fs: z.write(a, os.path.relpath(a, out) + '/')
print(n, 'files,', size >> 10, 'KB; zip', os.path.getsize(out + '.ZIP') >> 10, 'KB')
