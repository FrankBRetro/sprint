#!/usr/bin/env python3
# SpriNT - Sprint is Not TOS
# Copyright (C) 2027 Francis C Bullen - GNU GPL v2 or later, see COPYING
"""
installer-tests.py - Hatari machines for trying the installer, each with drives and a window name of its own.

   tools/installer-tests.py                 what there is, and how far each one is
   tools/installer-tests.py make [NN...]    make the drives (all of them, or those); what is there stays
   tools/installer-tests.py run NN          start Hatari; the first time the package starts by itself
   tools/installer-tests.py check [NN...]   what the installer has done: compares the drives with how they were
   tools/installer-tests.py auto [NN...]    the same by itself: installs, starts SpriNT, looks whether all of it is there,
                                            starts the usual system again, and shows drives/tests/RESULTS.html
   tools/installer-tests.py systest [NN...] [with CHAPTERS]
                                            tests/SYSTEST.REX in what "auto" has installed there: workspaces, all
                                            programs, and what they do (11 has the extras)
   tools/installer-tests.py again NN        begin again: the old drives go to drives/tests/old

They are in drives/tests/NN-NAME, with HD (the drives C and D) and a PLAN.TXT that says what to choose and what to expect.
"NN name.command" in drives/tests starts one with a double click.

The packages come from build/ST and build/TT (tools/mkdist.py).  A newer one replaces the one on D.
10 and 11 begin with a copy of 01 after its installation, so 01 has to be first.

Hatari has no option for the name of its window.  tools/hatari-title.m is a small library that is loaded into it
and gives it one; if that is not possible Hatari starts all the same, with its usual name.

"auto" begins each one again.  It reads what Hatari reports (--trace): which alert has come up, and then it presses the
keys (--cmd-fifo).  An alert that is not expected is a fault.  tests/uptest.prg looks at SpriNT from inside.

HATARI, ROMS, MTOS_ST, MTOS_FALCON: other places for Hatari, its ROMs, and the drives with MultiTOS that 06 and 13 copy.
"""
import glob
import hashlib
import json
import os
import shutil
import html
import re
import subprocess
import sys
import time

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HERE = os.path.join(TOP, 'drives', 'tests')
ATARI = os.path.expanduser('~/bin/emulator/Atari')
ROMS = os.environ.get('ROMS', ATARI + '/ROMS')
MTOS_ST = os.environ.get('MTOS_ST', ATARI + '/Drives/ST-MTOS-XGDOS')
MTOS_FALCON = os.environ.get('MTOS_FALCON', ATARI + '/Drives/Falcon-MTOS')

# all of them with 4 MB: what most people have
ST = '--machine st --cpulevel 0 --addr24 on --mmu off --memsize 4 --fpu none'
STE = '--machine ste --cpulevel 0 --addr24 on --mmu off --memsize 4 --fpu none'
FALCON = '--machine falcon --cpulevel 3 --addr24 off --mmu off --memsize 4 --ttram 0 --dsp none --fpu 68882'
TT = '--machine tt --cpulevel 3 --addr24 off --mmu off --memsize 4 --ttram 0 --monitor vga --fpu 68882 --country uk'
RGB, MONO, VGA = ' --monitor rgb', ' --monitor mono', ' --monitor vga'

# number, name, ROM, options, package, what is on C before, what to do, what to expect
TESTS = [
    ('01', 'STE empty', 'tos206uk.img', STE + RGB, 'ST', 'empty',
     ['Leave everything as it is, and Install.', 'Start again (in Hatari: reset).', 'Once Return, once Esc: SpriNT, and the usual system.'],
     ['C:\\SPRINT, and in AUTO only SPRBOOT.PRG and SPRBOOT.INF', 'ASSIGN.SYS in the root, for XGDOS', 'the desktop; Apps, TaskMan, TeXT and MShell start', 'TeXT offers the fonts of XGDOS']),
    ('02', 'STE own ASSIGN, XGDOS yes', 'tos206uk.img', STE + RGB, 'ST', 'assign',
     ['Install with XGDOS.  It asks about your ASSIGN.SYS: yes.'],
     ['the old one is ASSIGN.BAK, unchanged', 'APPS\\MINE and AUTO\\MYTOOL.PRG are as they were']),
    ('03', 'STE own ASSIGN, XGDOS no', 'tos206uk.img', STE + RGB, 'ST', 'assign',
     ['Take XGDOS out, then Install.', 'Under "From AUTO..." choose MYTOOL.PRG.'],
     ['your ASSIGN.SYS is not touched, no ASSIGN.BAK', 'no XGDOS in SPRINT\\AUTO, no GEMSYS, but MYTOOL.PRG']),
    ('04', 'STE to drive D, image, RAM disk', 'tos206uk.img', STE + RGB, 'ST', 'empty',
     ['Folder: D:\\TOOLS\\SPRINT (neither folder is there yet).', 'Disk for long names: yes, 8 MB.  RAM disk: yes.'],
     ['all of it in D:\\TOOLS\\SPRINT, on C only AUTO and ASSIGN.SYS', 'drive E with long names, drive R', 'the programs in Apps start from D']),
    ('05', 'STE mono', 'tos206uk.img', STE + MONO, 'ST', 'empty',
     ['Leave everything as it is, and Install.'],
     ['the installer and the desktop in 640x400, black and white']),
    ('06', 'STE with MultiTOS', 'tos206uk.img', STE + RGB, 'ST', 'mtos-st',
     ['"At start": Ask me.', 'It asks about ASSIGN.SYS, and whether SPRBOOT may come before XGDOS: yes to both.', 'Start again twice: once SpriNT, once the usual system.'],
     ['both start, MultiTOS as before', 'nothing else on C has changed']),
    ('07', 'ST TOS 1.04', 'tos104uk.img', ST + RGB, 'ST', 'empty',
     ['Leave everything as it is, and Install.'],
     ['the same as 01, on a machine without a blitter']),
    ('08', 'STE TOS 1.62', 'tos162uk-a.img', STE + RGB, 'ST', 'empty',
     ['Leave everything as it is, and Install.'],
     ['the same as 01']),
    ('09', 'STE stopped half way', 'tos206uk.img', STE + RGB, 'ST', 'empty',
     ['Install, and press Stop in the middle.', 'Look at the machine: it has to start as before.', 'Then start D:\\SPR10ST.PRG again, and let it finish.'],
     ['after Stop: no SPRBOOT in AUTO', 'after the second time: the same as 01']),
    ('10', 'STE update', 'tos206uk.img', STE + RGB, 'ST', 'installed',
     ['Start your usual system (Esc), and there D:\\SPR10ST.PRG.', 'The same folder; it asks whether to bring it up to date: yes.'],
     ['the settings stay: SPRINT.CNF has still the line "# my own line"', 'HOME\\MINE.TXT is still there']),
    ('11', 'STE extras', 'tos206uk.img', STE + RGB, 'ST', 'installed',
     ['In SpriNT start the packages on D, one after the other.', 'Then one in your usual system (Esc), FVIEWST for example.'],
     ['each one finds C:\\SPRINT by itself', 'MShell has VSH, CP/M and DOS; ls in MSH, LIST in the Amiga shell', 'EdWord and FView are in Apps; EdWord speaks German']),
    ('12', 'Falcon empty', 'TOS404.IMG', FALCON + RGB, 'TT', 'empty',
     ['Leave everything as it is, and Install.'],
     ['C:\\SPRINT with the programs for the 68030', 'the desktop in 16 colours; the programs start']),
    ('13', 'Falcon with MultiTOS', 'TOS404.IMG', FALCON + RGB, 'TT', 'mtos-falcon',
     ['As 06: yes to both questions, then start each of the two systems.'],
     ['both start, MultiTOS as before', 'nothing else on C has changed']),
    ('14', 'Falcon VGA, to drive D', 'TOS404.IMG', FALCON + VGA, 'TT', 'assign',
     ['Folder: D:\\SPRINT.  Disk for long names and RAM disk: yes.'],
     ['C only has AUTO, ASSIGN.SYS and ASSIGN.BAK', 'drive E with long names, drive R']),
    ('15', 'TT EmuTOS', 'etos512k.img', TT, 'TT', 'empty',
     ['Leave everything as it is, and Install.'],
     ['the same as 12']),
    ('16', 'ST mono TOS 1.04', 'tos104uk.img', ST + MONO, 'ST', 'empty',
     ['Leave everything as it is, and Install.'],
     ['the same as 05, on a machine without a blitter']),
]
KERNELS = ('MINT.PRG', 'MINTNP.PRG')


def die(text):
    sys.exit('installer-tests.py: ' + text)


def folder(t):
    return os.path.join(HERE, t[0] + '-' + t[1].replace(',', '').replace(' ', '-'))


def disks(t):
    """Hatari takes C and D for two drives only if nothing else is beside them"""
    return os.path.join(folder(t), 'HD')


def which(names):
    found = [t for t in TESTS if not names or t[0] in [n.zfill(2) for n in names]]
    if len(found) < len(names):
        die('there is no such test: ' + ' '.join(names))
    return found


def text(path, t):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', newline='') as f:
        f.write(t.replace('\n', '\r\n'))


def files(top):
    """{name: what it is} for everything below C and D, but not the packages"""
    out = {}
    for d in 'CD':
        for where, dirs, names in os.walk(os.path.join(top, d)):
            for n in names:
                p = os.path.join(where, n)
                r = os.path.relpath(p, top)
                if n == '.DS_Store' or (where == os.path.join(top, 'D') and n.upper().endswith('.PRG')):
                    continue
                with open(p, 'rb') as f:
                    out[r] = hashlib.md5(f.read()).hexdigest()
    return out


def installed(top):
    """the folder that SPRBOOT.INF names, as 'C/SPRINT', or None"""
    p = os.path.join(top, 'C', 'AUTO', 'SPRBOOT.INF')
    if not os.path.isfile(p):
        return None
    with open(p, 'rb') as f:
        for word in f.read().decode('latin-1').replace('=', ' ').split():
            if len(word) > 3 and word[1:3] == ':\\' and word[0].upper() in 'CD':
                r = word[0].upper() + '/' + word[3:].rstrip('\\').replace('\\', '/')
                if os.path.isdir(os.path.join(top, r)):
                    return r
    return None


def packages(t, top):
    """the newest ones on D"""
    src = sorted(glob.glob(os.path.join(TOP, 'build', t[4], '*.PRG')))
    if not any(os.path.basename(p) == 'SPR10%s.PRG' % t[4] for p in src):
        die('no build/%s/SPR10%s.PRG: python3 tools/mkdist.py %s' % (t[4], t[4], t[4].lower()))
    for p in src:
        to = os.path.join(top, 'D', os.path.basename(p))
        if not os.path.exists(to) or os.path.getmtime(p) > os.path.getmtime(to) + 1:
            shutil.copy2(p, to)


def make(t):
    home, top = folder(t), disks(t)
    plan = '%s %s\n\nTO DO\n%s\n\nEXPECTED\n%s\n' % (t[0], t[1], '\n'.join('- ' + x for x in t[6]), '\n'.join('- ' + x for x in t[7]))
    os.makedirs(HERE, exist_ok=True)
    start = os.path.join(HERE, '%s %s.command' % (t[0], t[1].replace(',', '')))
    with open(start, 'w') as f:
        f.write('#!/bin/sh\nexec python3 "$(dirname "$0")/../../tools/installer-tests.py" run %s\n' % t[0])
    os.chmod(start, 0o755)
    if os.path.isdir(os.path.join(top, 'C')):
        packages(t, top)
        return True
    c = os.path.join(top, 'C')
    if t[5] == 'installed':
        first = disks(TESTS[0])
        if not installed(first):
            print('%s %s: after 01, it begins with a copy of that one' % (t[0], t[1]))
            return False
        shutil.copytree(os.path.join(first, 'C'), c)
        cnf = os.path.join(top, installed(first), 'SPRINT', 'SPRINT.CNF')
        with open(cnf, 'ab') as f:
            f.write(b'\r\n# my own line\r\n')
        text(os.path.join(top, installed(first), 'HOME', 'MINE.TXT'), 'A file of my own.\n')
    elif t[5].startswith('mtos'):
        src = MTOS_ST if t[5] == 'mtos-st' else MTOS_FALCON
        if not os.path.isdir(src):
            print('%s %s: there is no %s' % (t[0], t[1], src))
            return False
        # Hatari starts AUTO in the order of the alphabet, and not of the directory: so the
        # kernel becomes SPRMINT.PRG: after SPRBOOT.PRG, and still before a GDOS
        shutil.copytree(src, c + '.new', symlinks=True, ignore=shutil.ignore_patterns('.DS_Store', *KERNELS))
        for where, dirs, names in os.walk(c + '.new'):      # a copy of something read-only
            for n in [where] + [os.path.join(where, n) for n in names]:
                if not os.path.islink(n):
                    os.chmod(n, os.stat(n).st_mode | (0o700 if n == where else 0o600))
        for k in KERNELS:
            if os.path.exists(os.path.join(src, 'AUTO', k)):
                shutil.copyfile(os.path.join(src, 'AUTO', k), os.path.join(c + '.new', 'AUTO', 'SPRMINT.PRG'))
        os.rename(c + '.new', c)
    else:
        os.makedirs(os.path.join(c, 'AUTO'))
        if t[5] == 'assign':
            text(os.path.join(c, 'ASSIGN.SYS'), '; an ASSIGN.SYS that was here before\nPATH = C:\\GEMSYS\n01p SCREEN.SYS\n')
            text(os.path.join(c, 'APPS', 'MINE', 'README.TXT'), 'This file was here before SpriNT.\n')
            with open(os.path.join(c, 'AUTO', 'MYTOOL.PRG'), 'wb') as f:    # only Pterm0()
                f.write(bytes.fromhex('601a 00000004 00000000 00000000 00000000 00000000 00000000 0000 4267 4e41 00000000'.replace(' ', '')))
    os.makedirs(os.path.join(top, 'D'), exist_ok=True)
    packages(t, top)
    with open(os.path.join(home, 'PLAN.TXT'), 'w') as f:
        f.write(plan)
    with open(os.path.join(home, 'before.json'), 'w') as f:
        json.dump(files(top), f)
    return True


# ---- Hatari, and its window ----
def hatari():
    for p in [os.environ.get('HATARI', '')] + ['/Applications/Hatari.app/Contents/MacOS/' + n for n in ('Hatari', 'hatari')]:
        if p and os.access(p, os.X_OK):
            return p
    die("can't find Hatari; set HATARI=/path/to/hatari")


def titled(prog):
    """the library for the window's name, and a Hatari that loads it: (library or None, program)"""
    if sys.platform != 'darwin':
        return None, prog
    src = os.path.join(TOP, 'tools', 'hatari-title.m')
    lib = os.path.join(HERE, 'title', 'hatari-title.dylib')
    os.makedirs(os.path.dirname(lib), exist_ok=True)
    if not os.path.exists(lib) or os.path.getmtime(src) > os.path.getmtime(lib):
        r = subprocess.run(['cc', '-dynamiclib', '-arch', 'arm64', '-arch', 'x86_64', '-o', lib, src, '-framework', 'Cocoa'],
                           capture_output=True, text=True)
        if r.returncode:
            print('The window keeps its usual name; the library for it could not be made:\n' + r.stderr)
            return None, prog
    # a hardened program does not load other libraries: then a copy of it, signed for this Mac only
    sign = subprocess.run(['codesign', '-d', '--verbose=2', prog], capture_output=True, text=True).stderr
    flags = [x for x in sign.split('\n') if 'flags=' in x]
    if not any('runtime' in x or 'library-validation' in x or 'restrict' in x for x in flags):
        return lib, prog
    app = prog.split('/Contents/MacOS/')[0]
    if not app.endswith('.app'):
        return None, prog
    copy = os.path.join(HERE, 'title', 'Hatari.app')
    new = copy + prog[len(app):]
    if not os.path.exists(new) or os.path.getmtime(new) < os.path.getmtime(prog):
        print('Making a copy of Hatari that can have a window name (only the first time)')
        if os.path.exists(copy):
            os.rename(copy, copy + '-' + str(int(time.time())))
        subprocess.run(['cp', '-Rp', app, copy], check=True)
        r = subprocess.run(['codesign', '--force', '--deep', '--sign', '-', copy], capture_output=True, text=True)
        if r.returncode:
            print('The window keeps its usual name: ' + r.stderr)
            return None, prog
    return lib, new


def command(t):
    """how Hatari is started: (program, options, environment)"""
    home, top = folder(t), disks(t)
    rom = os.path.join(ROMS, t[2])
    if t[2].startswith('etos') and os.path.isfile(os.path.join(TOP, 'drives', t[2])):
        rom = os.path.join(TOP, 'drives', t[2])
    if not os.path.isfile(rom):
        die('no ROM image: ' + rom)
    lib, prog = titled(hatari())
    a = ['--tos', rom, '--harddrive', top, '--gemdos-drive', 'C', '--fast-boot', 'on', '--confirm-quit', 'off',
         '--log-file', os.path.join(home, 'hatari.log')] + t[3].split()
    env = dict(os.environ)
    if lib:
        env['DYLD_INSERT_LIBRARIES'] = lib
        env['HATARI_TITLE'] = t[0] + ' ' + t[1]
    return prog, a, env


def run(t):
    if not make(t):
        return
    with open(os.path.join(folder(t), 'PLAN.TXT')) as f:
        print('\n' + f.read())
    prog, a, env = command(t)
    if '162' in t[2]:
        print('(This TOS crashes when Hatari starts the package: please start D:\\SPR10%s.PRG yourself.)' % t[4])
    elif not os.path.exists(os.path.join(disks(t), 'C', 'AUTO', 'SPRBOOT.PRG')):
        a += ['--auto', 'D:\\SPR10%s.PRG' % t[4]]
    sys.stdout.flush()
    os.execve(prog, [prog] + a, env)


# ---- what has happened ----
def check(t, say=print):
    """says what the installer has done; gives the faults"""
    home, top = folder(t), disks(t)
    if not os.path.exists(os.path.join(home, 'before.json')):
        return ['not made yet']
    with open(os.path.join(home, 'before.json')) as f:
        was = json.load(f)
    now = files(top)
    at = installed(top)
    if not at:
        bad = ['SpriNT is not installed: there is no SPRBOOT.INF in AUTO, or its folder is missing']
    else:
        bad = []
    if at:
        say('   SpriNT is in %s:\\%s, %d files' % (at[0], at[2:].replace('/', '\\'), sum(n.startswith(at + '/') for n in now)))
        for n in ('AUTO/SPRINT.PRG', 'GEM/GEMAES.SYS', 'EMUDESK.PRG', 'SPRINT/SPRINT.CNF', 'SPRINT/SPRWIN.PRG', 'LAUNCH.ACC'):
            if at + '/' + n not in now:
                bad.append('missing in its folder: ' + n)
        if 'C/AUTO/SPRBOOT.PRG' not in now:
            bad.append('no SPRBOOT.PRG in AUTO')
        src = os.path.join(TOP, 'build', 'SPR10' + t[4])
        for n in ('AUTO/SPRINT.PRG', 'GEM/GEMAES.SYS', 'EMUDESK.PRG'):
            if os.path.isfile(os.path.join(src, n)) and at + '/' + n in now:
                with open(os.path.join(src, n), 'rb') as f:
                    if hashlib.md5(f.read()).hexdigest() != now[at + '/' + n]:
                        bad.append('not the one of the package that was built last: ' + n)
        xgdos = at + '/AUTO/XGDOS.PRG' in now
        say('   XGDOS: %s' % ('yes' if xgdos else 'no'))
        if xgdos and 'C/ASSIGN.SYS' not in now:
            bad.append('XGDOS, but no ASSIGN.SYS')
        old = was.get('C/ASSIGN.SYS')
        if old and t[5] != 'installed':
            keeps = [n for n, h in now.items() if h == old and n.startswith('C/ASSIGN.')]
            say('   the old ASSIGN.SYS is %s now' % (keeps[0][2:] if keeps else 'GONE'))
            if not keeps:
                bad.append('the old ASSIGN.SYS is gone')
            if not xgdos and 'C/ASSIGN.SYS' not in keeps:
                bad.append('ASSIGN.SYS has changed although XGDOS is not installed')
        if t[5] == 'installed':
            with open(os.path.join(top, at, 'SPRINT', 'SPRINT.CNF'), 'rb') as f:
                if b'# my own line' not in f.read():
                    bad.append('SPRINT.CNF has lost the line of its owner')
            if at + '/HOME/MINE.TXT' not in now:
                bad.append('HOME\\MINE.TXT is gone')
        apps = sorted({n[len(at) + 6:].split('/')[0] for n in now if n.startswith(at + '/APPS/')})
        say('   programs: ' + ' '.join(apps))
        for n in now:       # settings that still name the place where the package was made
            if at != 'C' and n.startswith(at + '/') and n.endswith('.INF') and '/STREX/' not in n:
                with open(os.path.join(top, n), 'rb') as f:
                    if b'C:\\APPS\\' in f.read().upper():
                        bad.append('still names C:\\APPS: ' + n)
    ours = lambda n: at and n.startswith(at + '/')
    lost = sorted(n for n in was if n not in now and not ours(n))
    changed = sorted(n for n in was if n in now and was[n] != now[n] and not ours(n))
    new = sorted(n for n in now if n not in was and not ours(n))
    left = [n for n in new if n.startswith('D/SPR10')]
    if left:
        say('   D:\\%s, what the package unpacked, is still there' % left[0].split('/')[1])
        new = [n for n in new if n not in left]
    for name, l in (('new beside its folder', new), ('changed', changed), ('gone', lost)):
        if l:
            say('   %s: %s%s' % (name, ' '.join(x.replace('/', '\\', 1).replace('/', '\\') for x in l[:12]), ' and %d more' % (len(l) - 12) if len(l) > 12 else ''))
    for n in lost:
        if n != 'C/ASSIGN.SYS':
            bad.append('a file of the owner is gone: ' + n)
    return bad


def again(t):
    top = folder(t)
    if os.path.isdir(top):
        os.makedirs(os.path.join(HERE, 'old'), exist_ok=True)
        os.rename(top, os.path.join(HERE, 'old', os.path.basename(top) + time.strftime('-%d%H%M%S')))
    if make(t):
        print('%s %s is new again' % (t[0], t[1]))


# ---- by itself ----
RETURN, ESC, LEFT, RIGHT, DOWN, DELETE, TAB, SPACE, UNDO = 0x1c, 0x01, 0x4b, 0x4d, 0x50, 0x53, 0x0f, 0x39, 0x61
ALT = {c: k for c, k in zip('QADSFRXOI', (0x10, 0x1e, 0x20, 0x1f, 0x21, 0x13, 0x2d, 0x18, 0x17))}
LETTERS = {c: 0x10 + i for i, c in enumerate('qwertyuiop')}
LETTERS.update({c: 0x1e + i for i, c in enumerate('asdfghjkl')})
LETTERS.update({c: 0x2c + i for i, c in enumerate('zxcvbnm')})
LETTERS['\\'] = 0x60                    # the key beside the left Shift, on a British keyboard

# what is done in the installer's window before Return, as keys: a number is a key, 'A+D' is Alternate D, other text is typed
CHOICES = {
    '03': ['A+X', 'A+O', TAB, DOWN, SPACE, RETURN],
    '04': ['A+D'] + [LEFT] * 9 + [DELETE, 'd'] + [RIGHT] * 2 + ['tools\\'],
    '14': ['A+D'] + [LEFT] * 9 + [DELETE, 'd'],
}
WANTED = {'04': 'D/TOOLS/SPRINT', '14': 'D/SPRINT'}
# the questions that have to come, besides those that always come
QUESTIONS = {
    '02': ['ASSIGN.BAK'], '14': ['ASSIGN.BAK'], '06': ['ASSIGN.BAK', 'has to start before'], '13': ['ASSIGN.BAK', 'has to start before'],
    '10': ['Bring it up to date'],
}
ALWAYS = ['is unpacked into this folder', 'SpriNT is installed', 'To take SpriNT away', 'Delete it?']


class Fault(Exception):
    pass


class Machine:
    """a Hatari that is worked from here"""

    def __init__(self, t, pictures, start=None, trace=True):
        self.t, self.pictures, self.alerts = t, pictures, []
        self.dir = os.path.join(folder(t), 'auto')
        os.makedirs(self.dir, exist_ok=True)
        for f in glob.glob(self.dir + '/*'):
            os.remove(f)
        prog, a, env = command(t)
        fifo = '/tmp/installer-tests-%d' % os.getpid()
        if os.path.exists(fifo):
            os.remove(fifo)
        a += ['--sound', 'off', '--fast-forward', 'on', '--conout', '2', '--screenshot-dir', self.dir, '--screenshot-format', 'png', '--cmd-fifo', fifo]
        if trace:
            a += ['--trace', 'aes,gemdos', '--trace-file', self.dir + '/trace']
        if start:
            a += ['--auto', start]
        self.console = self.dir + '/console'
        with open(self.console, 'w') as out, open(self.dir + '/errors', 'w') as err:
            self.p = subprocess.Popen([prog] + a, env=env, stdin=subprocess.DEVNULL, stdout=out, stderr=err)
        self.at, self.rest, self.fifo = 0, '', None
        self.until(lambda: os.path.exists(fifo), 30, 'Hatari does not start')
        self.fifo = os.open(fifo, os.O_WRONLY)
        os.remove(fifo)

    def until(self, what, seconds, fault):
        end = time.time() + seconds
        while not what():
            if self.p.poll() is not None:
                raise Fault('Hatari has ended: ' + self.said()[-200:] + open(self.dir + '/errors', errors='replace').read()[-400:])
            if time.time() > end:
                raise Fault(fault)
            time.sleep(.1)

    def said(self):
        with open(self.console, errors='replace') as f:
            return f.read()

    def send(self, s):
        os.write(self.fifo, (s + '\n').encode())
        time.sleep(.12)

    def key(self, k):
        if isinstance(k, int):
            self.send('hatari-event keypress 0x%02x' % k)
        elif k.startswith('A+'):
            self.send('hatari-event keydown 0x38')
            self.key(ALT[k[2]])
            self.send('hatari-event keyup 0x38')
        else:
            for c in k:
                self.key(LETTERS[c])

    def shot(self, name):
        was = set(glob.glob(self.dir + '/*.png'))
        self.send('hatari-shortcut screenshot')
        end = time.time() + 5
        while time.time() < end:
            new = set(glob.glob(self.dir + '/*.png')) - was
            if new:
                time.sleep(.3)
                to = '%s-%02d-%s.png' % (self.t[0], len(self.pictures) + 1, re.sub(r'\W+', '-', name))
                shutil.move(new.pop(), os.path.join(HERE, 'results', to))
                self.pictures.append((to, name))
                return
            time.sleep(.1)

    def trace(self):
        """the new lines"""
        try:
            with open(self.dir + '/trace', errors='replace') as f:
                f.seek(self.at)
                s = f.read()
                self.at = f.tell()
        except FileNotFoundError:
            return []
        l = (self.rest + s).split('\n')
        self.rest = l.pop()
        return l

    def quit(self):
        try:
            self.send('hatari-shortcut quit')
            self.p.wait(5)
        except (OSError, subprocess.TimeoutExpired):
            self.p.kill()
            self.p.wait()
        if self.fifo:
            os.close(self.fifo)


def ask(line):
    '''the text of an alert, if this line of the trace is one'''
    m = re.search(r'form_alert\(addrin: "\[\d\]\[(.*)\]\[(.*?)\]"', line)
    return m and m.group(1).replace('|', ' ')


def past_boot(m, key):
    '''SPRBOOT asks: Return or Esc'''
    m.until(lambda: 'SpriNT starts in' in m.said() or 'usual system' in m.said(), 120, 'SPRBOOT does not ask')
    m.key(key)


def multitos(t, start):
    """MultiTOS does not look at what Hatari is to start: a line in its GEM.CNF does it, for as long as this takes"""
    if not t[5].startswith('mtos'):
        return None
    for p in ('MULTITOS/GEM.CNF', 'GEM.CNF', 'GEMSYS/GEM.CNF'):
        p = os.path.join(disks(t), 'C', p)
        if os.path.isfile(p):
            with open(p, 'rb') as f:
                was = f.read()
            with open(p, 'wb') as f:
                f.write(was.rstrip(b'\x1a\r\n') + b'\r\nrun ' + start.encode() + b'\r\n')
            return p, was
    raise Fault('there is no GEM.CNF: MultiTOS cannot start the package')


def multitos_back(gem):
    if gem:
        with open(gem[0], 'wb') as f:
            f.write(gem[1])


def install(t, pictures, say, stop=False):
    '''the package, and the installer in it.  stop: in the middle'''
    top = disks(t)
    start = 'D:\\SPR10%s.PRG' % t[4]
    if '162' in t[2] or t[5].startswith('mtos'):    # uptest.c says why
        put_uptest(top, ['!' + start])
        start = 'D:\\UPTEST.PRG'
    gem = multitos(t, start)
    m = Machine(t, pictures, start)
    questions, seen, state, last, tried = list(ALWAYS) + QUESTIONS.get(t[0], []), [], 'package', time.time(), 0
    try:
        if os.path.exists(os.path.join(top, 'C', 'AUTO', 'SPRBOOT.PRG')):
            past_boot(m, ESC)
        end, windows = time.time() + 900, 0
        while True:
            lines = m.trace()
            if lines:
                last = time.time()
            for l in lines:
                a = ask(l)
                if a:
                    seen.append(a)
                    say('   asks: ' + a)
                    time.sleep(.7)
                    if 'is installed' in a or not any(q in a for q in ALWAYS):
                        m.shot('asks')
                    if stop and 'Stopped' in a:
                        pass
                    elif not any(q in a for q in questions):
                        raise Fault('this was not expected: ' + a)
                    m.key(RETURN)
                    if 'To take SpriNT away' in a or 'Stopped' in a:
                        time.sleep(1)
                        m.send('hatari-event keydown 0x1d')
                        m.key(0x10)                                     # Control Q
                        m.send('hatari-event keyup 0x1d')
                    if 'Delete it?' in a:
                        state = 'end'
                elif state == 'package' and ('Pexec' in l and 'INSTALL.PRG' in l or 'AES' in l and '"INSTALL ' in l):
                    state = 'installer'
                    time.sleep(6 if t[5].startswith('mtos') else 0)     # there others wait for events, too
                elif state == 'installer' and 'evnt_multi' in l:
                    state = 'choices'
                elif state == 'end' and ('Pterm' in l or 'evnt_multi' in l or 'Dsetdrv' in l):
                    state = 'over'
            if state == 'choices':
                time.sleep(1.5)
                for k in CHOICES.get(t[0], []):
                    m.key(k)
                    if k in ('A+O', 'A+X', 'A+D'):
                        time.sleep(.6)
                time.sleep(.6)
                m.shot('choices')
                m.key(RETURN)
                state = 'installs'
                if t[5].startswith('mtos'):
                    windows_ask(m, top, say)
                    return
            if stop and state == 'installs' and len(glob.glob(os.path.join(top, 'C', 'SPRINT', 'A*', '*'))) >= 4:
                m.key(UNDO)
                state = 'stopping'
            if state == 'over':
                time.sleep(2)
                break
            if m.p.poll() is not None:
                raise Fault('Hatari has ended')
            if time.time() > end or time.time() - last > 90 or (not seen and time.time() > end - 840):
                raise Fault('nothing happens any more, after: ' + (seen[-1] if seen else 'the start'))
            time.sleep(.1)
        missing = [q for q in questions if not any(q in a for a in seen) and not (stop and q in ('SpriNT is installed', 'To take SpriNT away'))]
        if missing:
            raise Fault('it did not ask: ' + ', '.join(missing))
    except Fault:
        m.shot('fault')
        raise
    finally:
        m.quit()
        no_uptest(top)
        multitos_back(gem)


def windows_ask(m, top, say):
    """with MultiTOS the questions of SpIDE's library are windows, and the trace does not have their text: when nothing
    has been written for a while there is a picture, and a Return"""
    quiet, n, end, quit_ = time.time(), 0, time.time() + 600, False
    while time.time() < end:
        for l in m.trace():
            if re.match('GEMDOS 0x(3C|3D|40|3F|56|41|39)', l):
                quiet = time.time()
        if time.time() - quiet > 5:
            if not os.path.isdir(os.path.join(top, 'D', 'SPR10' + m.t[4])):
                return                                  # the package has cleaned up: that is the end
            n += 1
            if n > 12:
                break
            m.shot('asks')
            done = os.path.exists(os.path.join(top, 'C', 'AUTO', 'SPRBOOT.INF'))
            m.key(RETURN)
            if done and not quit_:
                time.sleep(2)
                m.shot('asks')
                m.key(RETURN)                           # how to take it away again
                time.sleep(2)
                m.send('hatari-event keydown 0x1d')
                m.key(0x10)
                m.send('hatari-event keyup 0x1d')
                quit_ = True
            quiet = time.time()
        time.sleep(.2)
    raise Fault('the installer does not finish')


def report(m, say, bad, seconds, ready=None):
    '''follows UPTEST.TXT to its end; the alerts of packages get a Return'''
    top, done, end, norom = disks(m.t), 0, time.time() + seconds, []
    path = os.path.join(top, 'D', 'UPTEST.TXT')
    while True:
        for l in m.trace():
            a = ask(l)
            if a:
                say('   asks: ' + a)
                time.sleep(.7)
                if not any(x in a for x in ('goes into the folder', 'Ready.', 'needs a')):
                    bad.append('an alert: ' + a)
                    m.shot('alert')
                m.key(RETURN)
                if 'needs a' in a:                  # an emulator without its ROM: its file selector stays open then
                    norom.append(a.split()[0])
        lines = []
        if os.path.exists(path):
            with open(path, 'rb') as f:
                lines = f.read().decode('latin-1').split('\r\n')[:-1]
        for l in lines[done:]:
            end = time.time() + seconds
            if l.startswith('SHOT '):
                m.shot(l[5:])
                open(os.path.join(top, 'D', 'UPTEST.GO'), 'w').close()
            elif l != 'DONE':
                if l.startswith('FAIL') and l.split()[1] in norom:
                    l = 'ok   %s asks for its ROM' % l.split()[1]
                say('   ' + l)
                if l.startswith('FAIL'):
                    bad.append(l[5:])
        done = len(lines)
        if 'DONE' in lines:
            return lines
        if m.p.poll() is not None:
            raise Fault('Hatari has ended')
        if time.time() > end:
            m.shot('stands still')
            raise Fault('nothing more comes' + (' after: ' + lines[-1] if lines else ': the system is not up'))
        time.sleep(.1)


def put_uptest(top, inf):
    prg = os.path.join(TOP, 'tests', 'uptest.prg')
    if not os.path.isfile(prg):
        subprocess.run(['make', '-C', TOP, 'tests/uptest.prg'])
        if not os.path.isfile(prg):
            die('no tests/uptest.prg: make tests/uptest.prg')
    for n in ('UPTEST.PRG', 'UPSTART.PRG'):
        shutil.copyfile(prg, os.path.join(top, 'D', n))
    for n in ('UPTEST.TXT', 'UPTEST.GO'):
        if os.path.exists(os.path.join(top, 'D', n)):
            os.remove(os.path.join(top, 'D', n))
    text(os.path.join(top, 'D', 'UPTEST.INF'), ''.join(x + '\n' for x in inf))


def no_uptest(top):
    for n in ('UPTEST.PRG', 'UPTEST.INF', 'UPTEST.TXT', 'UPTEST.GO', 'UPSTART.PRG'):
        if os.path.exists(os.path.join(top, 'D', n)):
            os.remove(os.path.join(top, 'D', n))


def up(t, pictures, say, bad, extras=()):
    '''starts SpriNT, and looks at it from inside'''
    top = disks(t)
    at = os.path.join(top, installed(top))
    desk = os.path.join(at, 'EMUDESK.INF')
    with open(desk, 'rb') as f:
        was = f.read().replace(b'#Z 01 D:\\UPSTART.PRG@\r\n', b'')
    programs = []
    for p in re.findall(rb'#[GPF] \w\w \w\w ([C-Z]:\\[^@]+\.(?:PRG|APP))@', was):
        p = p.decode('latin-1')
        if p not in programs:
            programs.append(p)
    lines = ['+D:\\%s.PRG' % x for x in extras] or programs
    if not extras:
        e2 = os.path.join(at, 'SPRINT', 'EXT2.CNF')
        if os.path.isfile(e2):
            with open(e2) as f:
                lines += ['?' + x[0] for x in f.read().split('\n') if x[1:2] == ':']
    put_uptest(top, lines)
    i = was.index(b'#E')
    with open(desk, 'wb') as f:
        f.write(was[:i] + b'#Z 01 D:\\UPSTART.PRG@\r\n' + was[i:])
    m = Machine(t, pictures)
    try:
        past_boot(m, RETURN)
        l = report(m, say, bad, 600 if extras else 180)
        if not any(x.startswith('SYSTEM SpriNT') for x in l):
            bad.append('this is not SpriNT: ' + (l[0] if l else ''))
    finally:
        m.quit()
        # back to how it was, but for what a package has added meanwhile
        with open(desk, 'rb') as f:
            now = f.read()
        with open(desk, 'wb') as f:
            f.write(now.replace(b'#Z 01 D:\\UPSTART.PRG@\r\n', b''))
        no_uptest(top)


def usual(t, pictures, say, bad, start='D:\\UPTEST.PRG'):
    '''Esc: the system that was there before'''
    top = disks(t)
    put_uptest(top, [])
    gem = multitos(t, start)
    m = Machine(t, pictures, start)
    try:
        past_boot(m, ESC)
        if start.endswith('UPTEST.PRG'):
            l = report(m, say, bad, 120)
            if not l[0].startswith('SYSTEM MiNT' if t[5].startswith('mtos') else 'SYSTEM TOS'):
                bad.append('this is not the usual system: ' + l[0])
            m.shot('usual system')
        else:                               # a package
            end, ready = time.time() + 300, False
            while not ready:
                for l in m.trace():
                    a = ask(l)
                    if a:
                        say('   asks: ' + a)
                        time.sleep(.7)
                        m.key(RETURN)
                        ready = ready or 'Ready.' in a
                        if not ready and 'goes into the folder' not in a:
                            raise Fault('this was not expected: ' + a)
                if time.time() > end:
                    m.shot('stands still')
                    raise Fault('the package does not finish')
                time.sleep(.1)
            time.sleep(1)
    finally:
        m.quit()
        no_uptest(top)
        multitos_back(gem)


def one(t, say, pictures):
    '''all of a test; gives the faults'''
    bad = []
    top = disks(t)
    if os.path.isdir(folder(t)):
        shutil.rmtree(folder(t))
    if t[5] == 'installed' and not installed(disks(TESTS[0])):
        return ['it needs 01, which is not installed']
    if not make(t):
        return ['it could not be made']
    try:
        if t[0] == '09':
            say('Stopped half way')
            install(t, pictures, say, stop=True)
            if os.path.exists(os.path.join(top, 'C', 'AUTO', 'SPRBOOT.PRG')):
                bad.append('SPRBOOT.PRG is in AUTO although it was stopped')
            say('Once more')
        if t[0] == '11':
            say('Packages, in SpriNT')
            extras = [os.path.basename(p)[:-4] for p in sorted(glob.glob(os.path.join(top, 'D', '*.PRG')))]
            up(t, pictures, say, bad, [x for x in extras if not x.startswith(('SPR10', 'UP', 'FVIEW'))])
            say('A package, in the usual system')
            usual(t, pictures, say, bad, 'D:\\FVIEWST.PRG')
        else:
            say('The installer')
            install(t, pictures, say)
        say('The drives')
        bad += check(t, say)
        if not installed(top):
            return bad
        want = WANTED.get(t[0], 'C/SPRINT')
        if installed(top) != want:
            bad.append('it is in %s, and not in %s' % (installed(top), want))
        if t[0] == '03' and not os.path.exists(os.path.join(top, want, 'AUTO', 'MYTOOL.PRG')):
            bad.append('MYTOOL.PRG was chosen, but is not in the AUTO folder of SpriNT')
        if t[0] == '11':
            for p in ('APPS/EDWORD/EDWORD.PRG', 'APPS/FVIEW/FVIEW.PRG', 'APPS/MSHELL/BIN/GREP.TTP', 'APPS/MSHELL/C'):
                if not os.path.exists(os.path.join(top, want, p)):
                    bad.append('missing: ' + p)
        if t[0] in ('04', '14') and not os.path.isfile(os.path.join(top, want, 'SPRINT', 'EXT2.CNF')):
            bad.append('there is no disk for long names')
        say('SpriNT')
        up(t, pictures, say, bad)
        say('The usual system')
        usual(t, pictures, say, bad)
    except Fault as e:
        bad.append(str(e))
    return bad


def auto(tests):
    out = os.path.join(HERE, 'results')
    if os.path.isdir(out):
        for t in tests:
            for f in glob.glob('%s/%s-*' % (out, t[0])):
                os.remove(f)
    os.makedirs(out, exist_ok=True)
    faults = 0
    for t in tests:
        print('\n%s %s' % (t[0], t[1]), flush=True)
        log, pictures, began = [], [], time.time()

        def say(x):
            log.append(x)
            print('   ' + x, flush=True)
        bad = one(t, say, pictures)
        faults += bool(bad)
        for b in bad:
            print('   !! ' + b)
        print('   %s, %d s' % ('FAULT' if bad else 'in order', time.time() - began), flush=True)
        with open('%s/%s-result.json' % (out, t[0]), 'w') as f:
            json.dump({'bad': bad, 'log': log, 'pictures': pictures, 'when': time.strftime('%d.%m.%Y %H:%M'), 'seconds': int(time.time() - began)}, f)
        page(out)
    print('\n%d of %d in order.  drives/tests/RESULTS.html has the pictures.' % (len(tests) - faults, len(tests)))
    if sys.platform == 'darwin':
        subprocess.run(['open', os.path.join(HERE, 'RESULTS.html')])
    return 1 if faults else 0


def systest(tests, chapters):
    out = os.path.join(HERE, 'results')
    os.makedirs(out, exist_ok=True)
    faults = 0
    for t in tests:
        top, began, pictures = disks(t), time.time(), []
        print('\n%s %s' % (t[0], t[1]), flush=True)
        at = installed(top)
        if not at:
            print('   not installed: auto %s first' % t[0])
            faults += 1
            continue
        for n in ('SYSTEST.REX',):
            with open(os.path.join(TOP, 'tests', n)) as f:
                text(os.path.join(top, 'D', n), f.read())
        log = os.path.join(top, 'D', 'SYSTEST.LOG')
        if os.path.exists(log):
            os.remove(log)
        dos = at[0] + ':' + at[1:].replace('/', '\\')
        put_uptest(top, ['*%s\\STREX\\RX.PRG D:\\SYSTEST.REX %s' % (dos, ' '.join(chapters))])
        desk = os.path.join(top, at, 'EMUDESK.INF')
        with open(desk, 'rb') as f:
            was = f.read().replace(b'#Z 01 D:\\UPSTART.PRG@\r\n', b'')
        i = was.index(b'#E')
        with open(desk, 'wb') as f:
            f.write(was[:i] + b'#Z 01 D:\\UPSTART.PRG@\r\n' + was[i:])
        shown, bad, m = 0, 0, Machine(t, pictures, trace=False)
        try:
            past_boot(m, RETURN)
            last = time.time()
            while True:
                up = os.path.join(top, 'D', 'UPTEST.TXT')
                if os.path.exists(up) and not os.path.exists(os.path.join(top, 'D', 'UPTEST.GO')):
                    with open(up, 'rb') as f:
                        if f.read().rstrip().endswith(b'SHOT DESKTOP'):
                            open(os.path.join(top, 'D', 'UPTEST.GO'), 'w').close()
                lines = []
                if os.path.exists(log):
                    with open(log, 'rb') as f:
                        lines = f.read().decode('latin-1').replace('\r', '').split('\n')[:-1]
                for l in lines[shown:]:
                    last = time.time()
                    print('   ' + l, flush=True)
                    if l.startswith('FAIL'):
                        bad += 1
                        m.shot(l[5:45])
                    elif 'SHOTS' in os.environ and l.startswith('ok'):
                        m.shot(l[5:45])
                shown = max(shown, len(lines))
                if 'DONE' in lines:
                    time.sleep(1)
                    m.shot('the end')
                    break
                if m.p.poll() is not None:
                    raise Fault('Hatari has ended')
                if time.time() - last > (240 if shown else 60):
                    raise Fault('nothing more comes')
                time.sleep(.2)
        except Fault as e:
            print('   !! ' + str(e))
            bad += 1
            if m.p.poll() is None:
                m.shot('stands still')
        finally:
            m.quit()
            with open(desk, 'wb') as f:
                f.write(was)
            no_uptest(top)
            if os.path.exists(log):
                shutil.copyfile(log, '%s/%s-SYSTEST.LOG' % (out, t[0]))
        faults += bool(bad)
        print('   %s, %d s' % ('%d FAULTS' % bad if bad else 'in order', time.time() - began), flush=True)
    return 1 if faults else 0


def page(out):
    '''the results of all tests, those of an earlier run as well'''
    e = html.escape
    rows, parts = [], []
    for t in TESTS:
        p = '%s/%s-result.json' % (out, t[0])
        if not os.path.exists(p):
            continue
        with open(p) as f:
            r = json.load(f)
        how = '<b class="%s">%s</b>' % (('bad', 'fault') if r['bad'] else ('ok', 'in order'))
        rows.append('<tr><td>%s<td><a href="#t%s">%s</a><td>%s<td>%s<td>%s</tr>' % (t[0], t[0], e(t[1]), how, e('; '.join(r['bad'])), r['when']))
        parts.append('<h2 id="t%s">%s %s %s</h2>%s<div class="shots">%s</div><details><summary>What happened, %d s</summary><pre>%s</pre></details>' % (
            t[0], t[0], e(t[1]), how, ''.join('<p class="bad">%s</p>' % e(b) for b in r['bad']),
            ''.join('<figure><a href="results/%s"><img loading="lazy" src="results/%s"></a><figcaption>%s</figcaption></figure>' % (f, f, e(n)) for f, n in r['pictures']),
            r['seconds'], e('\n'.join(r['log']))))
    with open(os.path.join(HERE, 'RESULTS.html'), 'w') as f:
        f.write('''<!DOCTYPE html><meta charset="utf-8"><title>SpriNT installer tests</title><style>
body{font:15px/1.45 -apple-system,sans-serif;margin:2em auto;max-width:1100px;padding:0 1em;color:#222;background:#fff}
td{padding:.25em .8em .25em 0;vertical-align:top}.ok{color:#187a2f}.bad{color:#b3261e}h2{margin-top:2em;font-size:1.15em}
.shots{display:flex;flex-wrap:wrap;gap:12px}figure{margin:0;width:255px}img{width:100%;border:1px solid #bbb}figcaption{font-size:13px;color:#555}
pre{white-space:pre-wrap;font-size:12px}</style><h1>SpriNT installer tests</h1><table>''' + ''.join(rows) + '</table>' + ''.join(parts))


def main():
    what, names = (sys.argv[1] if len(sys.argv) > 1 else 'list'), sys.argv[2:]
    if what == 'list':
        for t in TESTS:
            top = disks(t)
            how = 'not made' if not os.path.isdir(os.path.join(top, 'C')) else \
                  'installed' if installed(top) and t[5] != 'installed' else 'ready'
            print('%s %-34s %-9s %s' % (t[0], t[1], how, t[6][0]))
        print('\nrun NN, check NN, again NN, make: see --help')
    elif what == 'make':
        for t in which(names):
            if make(t):
                print('%s %s: ready' % (t[0], t[1]))
    elif what == 'check':
        for t in which(names):
            if names or os.path.isdir(folder(t)):
                print('\n%s %s' % (t[0], t[1]))
                bad = check(t)
                print('\n'.join('   !! ' + b for b in bad) or '   in order')
    elif what == 'auto':
        sys.exit(auto(which(names)))
    elif what == 'systest':
        i = names.index('with') if 'with' in names else len(names)
        sys.exit(systest([t for t in which(names[:i]) if names[:i] or installed(disks(t))], names[i + 1:]))
    elif what in ('run', 'again') and names:
        for t in which(names[:1]):
            (run if what == 'run' else again)(t)
    else:
        print(__doc__.strip())


main()
