#!/usr/bin/env python3
"""apps.py EMUDESK.INF DRIVE [all]: what the launcher and the desktop know as installed programs.
Adds a line for each program of this list that is on the drive (a folder of the Mac) and not in the file yet; those that
are there stay as they are.  all: also what is in no package yet.  mkdist.py uses the same list.
SpriNT. Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING"""
import os, re, sys
APPS = [        # group, name in the launcher, file; the last ones with the same name only if the first is not there
    ('Office', 'EdWord', 'APPS/EDWORD/EDWORD.PRG'), ('Office', 'FSheet', 'APPS/FSHEET/FSHEET.PRG'), ('Office', 'FCal', 'APPS/FCAL/FCAL.PRG'),
    ('Office', 'FContact', 'APPS/FCONTACT/FCONTACT.PRG'), ('Office', 'Debase', 'APPS/DEBASE/DEBASE.PRG'),
    ('Writing', 'TeXT', 'APPS/TEXT/TEXT.PRG'),
    ('Pictures', 'FView', 'APPS/FVIEW/FVIEW.PRG'), ('Pictures', 'FDraw', 'APPS/FDRAW/FDRAW.PRG'),
    ('Pictures', 'FFract', 'APPS/FFRACT/FFRACT.PRG'), ('Pictures', 'QuickRT', 'APPS/QUICKRT/QUICKRT.PRG'), ('Emulators', 'Amiga', 'APPS/A-UAE/AMIGA.PRG'), ('Emulators', 'Doze', 'APPS/DOZE/DOZE.PRG'), ('Music', 'fMIDI', 'APPS/FMIDI/FMIDI.PRG'),
    ('Music', 'FMUSE', 'APPS/FMUSE/FMUSE.PRG'), ('Music', 'FTracker', 'APPS/FTRACKER/FTRACKER.PRG'), ('Music', 'FSound', 'APPS/FSOUND/FSOUND.PRG'),
    ('Music', 'Mixer', 'APPS/MIXER/MIXER.APP'), ('Music', 'MIDI Player', 'APPS/MIDI/MIDIPLAY.APP'), ('Music', 'RTPlay', 'APPS/RTPLAY/RTPLAY.PRG'), ('Music', 'RTPlay', 'DEMOS/RTPLAY.PRG'),
    ('System', 'MShell', 'APPS/MSHELL/MSHELL.PRG'), ('System', 'TaskMan', 'APPS/TASKMAN/TASKMAN.APP'), ('System', 'Dasher', 'APPS/DASHER/DASHER.APP'), ('System', 'Dasher', 'APPS/DASHER/DASHER.PRG'),
    ('System', 'Marshal', 'APPS/MARSHAL/MARSHAL.PRG'), ('System', 'Fprio', 'APPS/TASKMAN/FPRIO.APP'), ('System', 'FLoad', 'APPS/TASKMAN/FLOAD.APP'), ('System', 'FPulse', 'APPS/TASKMAN/FPULSE.APP'),
    ('System', 'XGDOS', 'APPS/XGDOS/XGDOSCFG.PRG'), ('System', 'FCap', 'APPS/FCAP/FCAP.PRG'),
    ('Tools', 'FArchive', 'APPS/FARCHIVE/FARCHIVE.PRG'), ('Tools', 'FConv', 'APPS/FVIEW/FCONV.PRG'), ('Tools', 'FDiff', 'APPS/FDIFF/FDIFF.PRG'), ('Tools', 'Backer', 'APPS/BACKER/BACKER.PRG'),
    ('Tools', 'YCopy', 'APPS/YCOPY/YCOPY.PRG'), ('Tools', 'ST Opus', 'APPS/STOPUS/STOPUS.PRG'), ('Tools', 'FDesk', 'APPS/FDESK/FDESK.PRG'), ('Tools', 'Fbench', 'APPS/FBENCH/FBENCH.PRG'),
    ('Programming', 'SpIDE', 'APPS/SPIDE/SPIDE.PRG'),
    ('Emulators', 'SPECS', 'APPS/SPECS/SPECS.PRG'), ('Emulators', 'GEORGE', 'APPS/GEORGE/GEORGE.PRG'),
    ('Demos', 'Tour', 'TOUR/TOUR.PRG'), ('Demos', 'Lines', 'DEMOS/LINES.APP'), ('Demos', 'Lines', 'DEMOS/LINES.PRG'), ('Demos', 'Passball', 'DEMOS/PASSBALL.APP'), ('Demos', 'Staple-y', 'DEMOS/STAPLEY/STAPLEY.PRG'),
    ('Demos', 'Teapot', 'DEMOS/TEAPOT.APP'), ('Demos', 'Teapots', 'DEMOS/TEAPOTS.APP'), ('Demos', 'Shapes', 'DEMOS/SHAPES.APP'), ('Demos', 'Shape UI', 'DEMOS/SHAPEUI.APP'),
    ('Demos', 'Plasma', 'DEMOS/PLASMA.APP'), ('Demos', 'Fire', 'DEMOS/FIRE.APP'), ('Demos', 'Water', 'DEMOS/WATER.APP'), ('Demos', 'Flight', 'DEMOS/FLIGHT.APP'),
    ('Demos', 'Planet', 'DEMOS/PLANET.APP'), ('Demos', 'Galaxy', 'DEMOS/GALAXY.APP'), ('Demos', 'Scenes', 'DEMOS/SCENES.APP'), ('Demos', 'Processes', 'DEMOS/PROCS.APP'), ('Demos', 'Loupe', 'DEMOS/LOUPE.APP'),
]
NOT_YET = [     # not in a package: only on drives of our own
    ('Pictures', 'FPaint', 'APPS/FPAINT/FPAINT.PRG'),
    ('Internet', 'MyBrowse', 'APPS/MYBROWSE/MYBROWSE.PRG'), ('Internet', 'FMail', 'APPS/FMAIL/FMAIL.PRG'), ('Internet', 'STJabber', 'APPS/STJABBER/STJABBER.PRG'),
]
TYPES = [       # which documents open with which program; a type that somebody has already stays with that one
    # (not TXT: without a program for it the desktop shows a text in SprWin)
    ('APPS/FVIEW/FVIEW.PRG', 'PDF PNG JPG GIF BMP IMG IFF LBM GEM NEO PI1 PI2 PI3 PC1 PC2 PC3 SPU SPC PCS MD'),
    ('APPS/EDWORD/EDWORD.PRG', 'RTF'), ('APPS/TEXT/TEXT.PRG', 'C H S REX INF CNF'), ('APPS/FSHEET/FSHEET.PRG', 'FSH CSV'), ('APPS/FCAL/FCAL.PRG', 'ICS'), ('APPS/FCONTACT/FCONTACT.PRG', 'VCF'),
    ('APPS/DEBASE/DEBASE.PRG', 'DEB'), ('APPS/FDRAW/FDRAW.PRG', 'FDR'), ('APPS/FFRACT/FFRACT.PRG', 'FFR'), ('APPS/QUICKRT/QUICKRT.PRG', 'QRT'), ('APPS/FSOUND/FSOUND.PRG', 'WAV'),
    ('APPS/FMUSE/FMUSE.PRG', 'MP3 MOD XM S3M IT SND M3U'), ('APPS/FTRACKER/FTRACKER.PRG', 'MOD XM S3M'), ('APPS/MIDI/MIDIPLAY.APP', 'MID'), ('APPS/FARCHIVE/FARCHIVE.PRG', 'ZIP LZH TGZ GZ TAR ARC ZOO LZX'),
    ('APPS/ATARI/ATARI.PRG', 'ST MSA STX DIM'), ('APPS/SPECS/SPECS.PRG', 'TAP TZX Z80 SNA'), ('APPS/GEORGE/GEORGE.PRG', 'CAS DGN PAK'), ('APPS/SPIDE/SPIDE.PRG', 'PRJ'),
]
def there(drive, name):                 # also if the Mac has it in small letters
    for part in name.split('/'):
        f = next((x for x in os.listdir(drive) if x.upper() == part), None)
        if not f: return False
        drive = os.path.join(drive, f)
    return True
def add(text, drive, also=()):
    for i, (g, n, f) in enumerate(APPS):        # one that is there as the lesser of two with the same name: the first takes its place
        for g2, n2, f2 in APPS[i + 1:]:
            if (g2, n2) == (g, n) and there(drive, f): text = text.replace('\\%s@' % f2.replace('/', '\\'), '\\%s@' % f.replace('/', '\\'))
    old = re.findall(r'#[GPF] 04 \w\w ([^@]*)@', text); known = {p.split('\\')[-1].upper().replace('030.', '.') for p in old}
    root = next((m.group(1) for m in (re.match(r'(.*?)\\(APPS|DEMOS)\\', p) for p in old) if m), 'C:')
    new, names = [], {n.lower() for n in re.findall(r'/([^@/]*)@', ' '.join(l for l in text.splitlines() if l[:3] in ('#G ', '#P ', '#F ')))}
    for g, n, f in list(APPS) + list(also):
        if n.lower() in names or f.split('/')[-1] in known or not there(drive, f): continue
        names.add(n.lower()); new.append('#G 04 06 %s\\%s@ @ 300 @ 00 00 00 @ %s/%s@\r\n' % (root, f.replace('/', '\\'), g, n))
    taken = {t.upper() for t in re.findall(r'\*\.(\w+)@', text)}
    for f, types in TYPES:
        path = '%s\\%s@' % (root, f.replace('/', '\\')); line = next((l for l in text.splitlines() + new if path.lower() in l.lower()), None)
        name = line and re.search(r' ([^@/]+/[^@]+)@\s*$', line)
        for t in types.split() if name else ():
            if t not in taken: taken.add(t); new.append('#G 04 06 %s *.%s@ 300 @ 00 00 00 @ %s@\r\n' % (path, t, name.group(1)))
    lines = text.splitlines(True); at = max([i for i, l in enumerate(lines) if re.match(r'#[GPF] 04', l)] or [len(lines) - 1]) + 1
    return ''.join(lines[:at] + new + lines[at:]), new
if __name__ == '__main__':
    t = open(sys.argv[1], encoding='latin-1', newline='').read(); t2, new = add(t, sys.argv[2], NOT_YET if 'all' in sys.argv else ())
    if t2 != t: open(sys.argv[1], 'w', encoding='latin-1', newline='').write(t2)
    print(len(new), 'added,', len(t2), 'bytes:', ', '.join(re.search(r'/([^@/]*)@\r', x).group(1) for x in new))
