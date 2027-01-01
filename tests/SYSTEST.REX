/* SYSTEST.REX - does the system work?  For a release, in an emulator and on a real machine.
 *
 *   RX SYSTEST [chapter ...] [LOOP n]
 *
 *   SYSTEM    the ports, the accessories, the memory
 *   SPACES    workspaces in each resolution, back and forth, and whether the colours are right each time
 *   CLOSING   a workspace with programs in it is closed: both have to go
 *   DESK      the desktop opens and closes folders
 *   APPS      each program of the launcher: starts, its window moves, its About, and it ends
 *   WORK      programs do something, and the result is looked at: TeXT, MShell, EdWord, TaskMan, Fbench
 *   MANY      three programs at once, and their windows change places
 *
 * Without a chapter it is all of them.  It needs no keyboard, no mouse and no more than 4 MB; please do not touch
 * anything meanwhile.  What is not installed is left out.
 *
 * SYSTEST.LOG beside this file (or in C:\ if that is not possible) has a line for each test: ok, FAIL or skip.
 * It is written line by line, with what comes next in front: after a crash the last line says where it was.
 *
 * It is nearly as long as a script can be that has to do with STREX's usual 256 KB (some 8000 words).
 *
 * SpriNT.  Copyright (C) 2027 Francis C Bullen
 * GNU GPL, version 2 or (at your option) any later version: see COPYING */
options results
parse source src
parse upper arg what
signal on syntax
signal on halt
signal on break_c
chapter = 'START'; nl = '0A'x; mine = ''; spaces = ''; id = 0; good = 0; wrong = 0

/* where SpriNT is */
root = 'C:'
if open('inf', 'C:\AUTO\SPRBOOT.INF', 'R') then do
  root = strip(compress(readln('inf'), '0D'x)); call close 'inf'
end
root = strip(root, 'T', '\')
parse var src . . here .
here = left(here, lastpos('\', here))
log = here'SYSTEST.LOG'
if here = '' | ~open('log', log, 'W') then do; log = 'C:\SYSTEST.LOG'; call open 'log', log, 'W'; end
call close 'log'
work = root'\SYSTEST.TMP'

loops = 1
p = wordpos('LOOP', what)
if p > 0 then do; loops = word(what, p + 1); what = delword(what, p, 2); if ~datatype(loops, 'W') then loops = 1; end
all = 'SYSTEM SPACES CLOSING DESK APPS WORK MANY'
if words(what) = 0 then what = all
call rxwindow 'HIDE'
call line 'SpriNT system test,' date() time() 'in' root
address 'AES.1'
call delay 50
if ~show('P', 'AES.1') then address command 'RUN' root'\STREX\REXXD.PRG'     /* it knows the ports */
do 120 until show('P', 'AES.1') & show('P', 'DESK.1'); call delay 25; end
if ~show('P', 'AES.1') then do; call check 0, 'the AES has its port'; signal done; end
'WORKSPACE'; home = result
call settle
colours0 = colours()
free0 = storage()
apps0 = names()
call line 'screen:' size(home)'; free memory:' free0 % 1024 'KB; running:' apps0

do turn = 1 to loops
  if turn = 2 then free0 = storage()    /* what is made once and kept does not count then */
  if loops > 1 then call line '---- round' turn 'of' loops
  do n_ = 1 to words(what)
    chapter = word(what, n_)
    if wordpos(chapter, all) = 0 then do; call check 0, 'there is no chapter' chapter; iterate; end
    call line ''
    call line chapter
    interpret 'call' chapter'_'
    call stop_all
    call same_colours 'the desktop has its colours after' chapter
    call line '     free memory:' storage() % 1024 'KB'
  end
end

/* all of it has to be as it was */
call line ''
call line 'THE END'
call settle
a_ = names()
call check a_ = apps0, 'the same programs are running as at the start:' a_
'WORKSPACES'; call check lines(result) = 1, 'there is one workspace again'
lost = (free0 - storage()) % 1024
call check lost < 150 - 130 * (loops > 1), 'the memory is back:' lost 'KB less than at the start' left('of round 2', 10 * (loops > 1))
signal done

/* ======== the chapters ======== */

SYSTEM_:
  'VERSION'; call check rc = 0, 'AES:' result
  call check show('P', 'DESK.1'), 'the desktop has its port'
  do i = 1 to 3; a_ = word('LAUNCH SPRPANEL ALERT', i); call check wordpos(a_, names()) > 0, a_'.ACC is running'; end
  'MENU'; call check rc = 0 & lines(result) > 5, 'the desktop has its menus'
  return

SPACES_:
  parse value size(home) with w_ h_ c_
  kinds = 'LOW MEDIUM'; if w_ >= 640 & h_ >= 400 & c_ = 2 then kinds = 'HIGH'
  else if h_ = 200 & length(word(colours0, 1)) = 3 then kinds = kinds '257'      /* an ST: medium with 2 colours */
  new = ''
  do k = 1 to words(kinds)
    kind = word(kinds, k)
    call next 'a workspace:' kind
    n = space_(kind)
    if n = 0 then do; if kind = 257 then call skip 'two colours'; else call check 0, 'a new workspace:' kind; iterate; end
    s_ = size(n)
    call check s_ ~= '', 'a new workspace' kind':' s_
    call check desk_here(n), '  the desktop is there'
    colour.n = colours(); new = new n
    'WORKSPACE' home; call settle
    call same_colours '  the first one has its colours again'
    'WORKSPACE' n; call settle
    call check colours() = colour.n, '  and so has the new one'
    'WORKSPACE' home
  end
  /* with a program that has colours of its own: that was a fault once */
  if exists(path_('MSHELL\MSHELL.PRG')) then do
    kind = word('ASH VSH', 1 + exists(path_('MSHELL\VSH.TTP')))
    call next 'MShell with the colours of' kind
    sh = start('MSHELL\MSHELL.PRG'); shi = id
    if sh > 0 & port('MSHELL.1') then do
      address 'MSHELL.1' 'NEWTAB SHELL' kind; r_ = rc
      address 'AES.1'
      if r_ ~= 0 then call skip kind
      else do
        call settle
        own = colours()
        do k = 1 to words(new)
          n = word(new, k)
          'WORKSPACE' n; call settle
          call check colours() = colour.n, 'from a shell with its own colours to workspace' n
          'WORKSPACE' home; call settle
          call check colours() = own, '  and back'
        end
      end
    end
    call gone shi
    call settle
    call same_colours 'the shell has gone, and its colours with it'
  end
  call next 'many changes'
  bad = 0
  do i = 1 to 20
    n = word(home new, i * 7 // (words(new) + 1) + 1)
    'WORKSPACE' n; r_ = rc
    call delay 15
    'WORKSPACE'
    if r_ ~= 0 | result ~= n then bad = bad + 1
  end
  'WORKSPACE' home; call settle
  call check bad = 0, '20 changes between' words(new) + 1 'workspaces'
  call same_colours '  and the colours are right'
  do while words(new) > 0
    parse var new n new
    call check close_(n), 'workspace' n 'closes'
  end
  return

CLOSING_:
  do k = 1 to 2
    prog = word('TEXT\TEXT.PRG MSHELL\MSHELL.PRG', k)
    if ~exists(path_(prog)) then do; call skip prog; iterate; end
    call next 'a workspace with' prog
    n = space_(word('MEDIUM LOW', k))
    if n = 0 then n = space_('HIGH')
    w_ = start(prog); i_ = id
    call check w_ > 0, 'in workspace' n':' prog 'starts'
    call check where(i_) = n, '  and is in that one'
    if k = 1 then 'WORKSPACE' home      /* from outside, or while it is shown */
    call settle
    call check close_(n), '  closed, with the program in it'
    call check where(i_) = 0, '  and the program has ended'
    mine = ''
    'WORKSPACE'; call check result = home, '  the first one is there'
  end
  return

DESK_:
  'WORKSPACE' home
  if ~port('DESK.1') then do; call check 0, 'the desktop answers'; return; end
  address 'DESK.1' 'CLOSE ALL'; address 'AES.1'; call settle       /* those that were open, too */
  before = lines(windows())
  do k = 1 to 3
    f_ = word(root'\ 'root'\APPS\ C:\', k)
    call next 'the folder' f_
    address 'DESK.1' 'OPEN' f_; r_ = rc; address 'AES.1'
    do 40 until lines(windows()) = before + k; call delay 12; end
    call check r_ = 0 & lines(windows()) = before + k, 'the desktop opens' f_
  end
  address 'DESK.1' 'CLOSE ALL'; address 'AES.1'
  do 40 until lines(windows()) = before; call delay 12; end
  call check lines(windows()) = before, '  they are closed again'
  return

APPS_:
  list = programs()
  do while list ~= ''
    parse var list prog (nl) list
    if prog = '' | pos('\GEORGE.', prog) > 0 | pos('\SPECS.', prog) > 0 then iterate     /* without a ROM they only ask for it */
    parse value reverse(prog) with e_ '\' .; name = reverse(e_); parse var name name '.'
    call next prog
    m0 = storage()
    w_ = start(prog); i_ = id
    if i_ = 0 then do; call check 0, name 'starts'; call alert; iterate; end
    call check 1, name 'starts'                 /* FCap has no window */
    call alert
    if w_ > 0 then do
      'WINDOW' w_ 'MOVE 8 24'; r1 = rc; call delay 50
      call check r1 = 0 & word(geometry(w_), 1) <= 16, '  its window moves'
      'WINDOW' w_ 'ICONIFY'; r1 = rc; call delay 50
      if r1 = 0 then do
        'WINDOW' w_ 'OPEN'; call delay 75
        call check geometry(w_) ~= '', '  it becomes an icon, and a window again'
      end
      'WINDOW' w_ 'FRONT'; call delay 25
    end
    call about_box name
    call alert
    call gone i_
    call check where(i_) = 0, '  it ends'
    call settle
    lost = (m0 - storage()) % 1024
    if lost > 48 then call check 0, '  its memory is free again:' lost 'KB are missing'
    call same_colours ''
  end
  return

WORK_:
  call makedir work
  call work_text; call work_edword; call work_taskman; call work_fbench; call work_shell      /* that cleans up */
  return

begin:                                  /* a program with a port: 1 if that is there */
  parse arg q_
  if ~exists(path_(q_)) then do; call skip q_; return 0; end
  call next q_ 'does something'
  parse var q_ '\' pn_ '.'
  w_ = start(q_); i_ = id
  if port(pn_'.1') then return 1
  if pn_ = 'EDWORD' & w_ > 0 then do    /* EdWord Lite has none */
    call type i_, 'A line for the Lite version.'; call delay 100
    call check where(i_) > 0, 'EdWord Lite takes a line'
    'QUIT' i_; call delay 150           /* its question is in a window of its own: the button in the middle */
    parse value geometry(window(i_)) with x_ y_ b_ c_
    'CLICK' x_ + b_ % 2 + 8 y_ + c_ - 14; call delay 100
  end
  else call check 0, pn_ 'has its port'
  call gone i_
  return 0
work_text:
  if ~begin('TEXT\TEXT.PRG') then return
  address 'TEXT.1'
  'TEXT "Three is one and two."'; 'NEWLINE'; 'TEXT "One more."'
  'REPLACEALL /one/ONE/'; n = result
  call check rc = 0 & n = 2, 'TeXT: REPLACEALL has found' n 'of 2'
  'SAVEAS' work'\A.TXT'; call check rc = 0, 'TeXT: saves'
  call check contents(work'\A.TXT') = 'Three is ONE and two. ONE more.', '  and that is in the file'
  'CLOSE FORCE'
  'OPEN' work'\A.TXT'; r_ = rc; 'LINE 1'; l_ = result
  call check r_ = 0 & l_ = 'Three is ONE and two.', '  and it can be opened again'
  'SELECTALL'; 'COPY'; 'CURSOR END'; 'PASTE'; 'LINES'; l_ = result
  call check l_ >= 3, '  copied and pasted:' l_ 'lines'
  'CLOSE FORCE'
  address 'AES.1'
  call gone i_
  return

work_shell:
  if ~begin('MSHELL\MSHELL.PRG') then return
  call delay 100
  call type i_, 'echo one two three > "'work'\B.TXT"'
  call check wait_file(work'\B.TXT'), 'MSH: a command is typed and has an effect'
  call check contents(work'\B.TXT') = 'one two three', '  and the right one'
  call type i_, 'ls "'work'" | cat > "'work'\C.TXT"'
  call check wait_file(work'\C.TXT') & pos('B.TXT', upper(contents(work'\C.TXT'))) > 0, '  two programs with a pipe'
  tab_ = ''
  do k = 1 to 4
    kind = word('ASH VSH DOS CPM', k)
    call next 'MShell:' kind
    if ~exists(path_('MSHELL\'kind'.TTP')) then do; call skip kind; iterate; end
    if tab_ ~= '' then do; address 'MSHELL.1' 'CLOSE' tab_; tab_ = ''; call delay 50; end      /* one at a time, for the memory */
    address 'MSHELL.1' 'NEWTAB SHELL' kind; r_ = rc
    if r_ = 0 then tab_ = result
    if r_ ~= 0 then do; address 'AES.1'; call skip kind; iterate; end
    call delay 150
    address 'MSHELL.1' 'TABS'; l_ = result; address 'AES.1'
    call check pos(' 'kind' ', upper(l_)' ') > 0, kind 'has its tab'
    if kind = 'DOS' then do
      call type i_, 'echo from dos > 'work'\D.TXT'
      call check wait_file(work'\D.TXT'), '  and a command of it has an effect'
    end
  end
  address 'MSHELL.1' 'SELECT 1'; address 'AES.1'; call delay 50
  call type i_, 'rm -r "'work'"'
  do 60 while exists(work'\B.TXT'); call delay 25; end
  call check ~exists(work'\B.TXT'), '  the first tab can be used again'
  call gone i_
  call check where(i_) = 0, '  and ends, with all its shells'
  return

work_edword:
  if ~begin('EDWORD\EDWORD.PRG') then return
  address 'EDWORD.1'
  'TEXT A letter from the system test.'; call check rc = 0, 'EdWord: types'
  'NEWLINE'
  'SAVEAS' work'\E.RTF'; r_ = rc
  call check r_ = 0 & pos('system test', contents(work'\E.RTF')) > 0, '  saves as RTF, with the text in it'
  'PDF' work'\E.PDF'; r_ = rc
  if r_ = 0 then call check wait_file(work'\E.PDF') & left(contents(work'\E.PDF'), 4) = '%PDF', '  writes a PDF'
  address 'AES.1'
  call alert
  call gone i_
  call check where(i_) = 0, '  ends'
  return

work_taskman:
  if ~begin('TASKMAN\TASKMAN.APP') then return
  address 'TASKMAN.1' 'TASKS'; l_ = result
  call check pos('TASKMAN', upper(l_)) > 0, '  it knows itself, and' words(translate(l_, ' ', ';')) % 3 'programs'
  address 'AES.1'
  call gone i_
  return

work_fbench:
  if ~begin('FBENCH\FBENCH.PRG') then return
  address 'FBENCH.1' 'TESTS'; t_ = word(result, 1)
  address 'FBENCH.1' 'RUN' t_; r_ = rc
  address 'FBENCH.1' 'SCORE' t_; s_ = result
  call check r_ = 0 & rc = 0, 'Fbench: the test' t_ 'has the result' s_
  address 'AES.1'
  call gone i_
  return

MANY_:
  ids = ''; wins = ''
  do k = 1 to 3
    prog = word('TASKMAN\TASKMAN.APP MSHELL\MSHELL.PRG TEXT\TEXT.PRG', k)
    if ~exists(path_(prog)) then iterate
    call next prog 'beside the others'
    w_ = start(prog)
    if w_ > 0 then do; ids = ids id; wins = wins w_; call put w_, 20 * k, 16 * k, 420, 110; end
    else call check 0, prog 'starts beside the others'
  end
  if words(wins) < 2 then do; call skip 'not enough programs'; return; end
  bad = 0
  call next 'their windows change places'
  do i = 1 to 24
    w_ = word(wins, i // words(wins) + 1)
    'WINDOW' w_ 'FRONT'
    do 60; if word(windows(), 1) = w_ then leave; call delay 5; end
    if word(windows(), 1) ~= w_ then bad = bad + 1
  end
  call check bad = 0, '24 times another window in front'
  do i = 1 to 10; 'WINDOW' word(wins, 1) 'MOVE' 20 + i * 12 20 + i * 6; call delay 8; end
  do 60 until word(geometry(word(wins, 1)), 1) > 99; call delay 10; end
  call check word(geometry(word(wins, 1)), 1) > 99, 'one moves while the others work'
  do i = 1 to words(ids); call check where(word(ids, i)) > 0, '  still there:' name_of(word(ids, i)); end
  return

/* ======== what the chapters use ======== */

line:                                   /* to the log at once, and to RX's window */
  parse arg t_
  say t_
  if open('log', log, 'A') then do; call writeln 'log', t_; call close 'log'; end
  return
next:                                   /* what comes now: if nothing comes after it, it was that */
  parse arg t_
  if open('log', log, 'A') then do; call writeln 'log', '     ... 't_; call close 'log'; end
  return
check:
  parse arg c_, t_
  if c_ then do; good = good + 1; if t_ ~= '' then call line 'ok  ' t_; end
  else do; wrong = wrong + 1; call line 'FAIL' t_; end
  return c_
skip:
  parse arg t_
  call line 'skip' t_
  return
settle: call delay 60; return
lines: procedure expose nl; parse arg l_; n = 0; do while l_ ~= ''; parse var l_ a_ (nl) l_; n = n + (a_ ~= ''); end; return n
windows: 'WINDOWS'; if rc ~= 0 then return ''; return result
names:                                  /* the programs in all workspaces, without us */
  'APPS'; l8_ = result; o8_ = ''
  do while l8_ ~= ''
    parse var l8_ . . . a8_ (nl) l8_
    if a8_ ~= '' & wordpos(a8_, 'RX REXXD SCRENMGR UPTEST') = 0 then o8_ = o8_ a8_
  end
  return strip(o8_)
row:                                    /* the line of a list that begins with this number */
  parse arg q_, rw_
  p_ = pos(nl || q_' ', nl || rw_)
  if p_ = 0 then return ''
  parse value substr(rw_, p_) with rw_ (nl)
  return rw_
name_of: 'APPS'; return word(row(arg(1), result), 4)
where: 'APPS'; return word(row(arg(1), result) '- 0', 2)       /* the workspace that it is in; 0: it has gone */
size: 'WORKSPACES'; return subword(row(arg(1), result), 3, 3)   /* width height colours */
geometry: return subword(row(arg(1), windows()), 3, 4)
colours:                                /* '' if they cannot be seen (an older AES, a Mac) */
  'COLOURS'; if rc ~= 0 then return ''
  return strip(result)
same_colours:
  parse arg t_
  'WORKSPACE' home
  do 20; now_ = colours(); if now_ = colours0 then leave; call delay 12; end
  if now_ = colours0 then do; if t_ ~= '' & now_ ~= '' then call check 1, t_; end
  else do
    if t_ = '' then t_ = 'the desktop has its colours'
    call check 0, t_ '('now_', not' colours0')'
  end
  return
port:                                   /* a program has its port a moment after its window */
  parse arg q_
  do 60; if show('P', q_) then return 1; call delay 25; end
  return 0
path_:
  parse arg q_
  if substr(q_, 2, 1) = ':' then return q_
  return root'\APPS\'q_
space_:                                 /* a new workspace; it is shown then */
  arg q_
  'WORKSPACE NEW' q_; if rc ~= 0 then return 0
  two_ = strip(result); spaces = spaces two_
  call settle
  return two_
desk_here:
  parse arg q_
  do 60
    'APPS'; l_ = result
    do while l_ ~= ''; parse var l_ . a_ . b_ (nl) l_; if a_ = q_ & left(b_, 7) = 'EMUDESK' then return 1; end
    call delay 25
  end
  return 0
close_:
  parse arg q_
  'WORKSPACE CLOSE' q_
  do 160; if size(q_) = '' then leave; call delay 12; end
  x_ = wordpos(q_, spaces); if x_ > 0 then spaces = delword(spaces, x_, 1)
  call settle
  return size(q_) = ''
programs:                               /* those of the desktop's list that are there, a line for each */
  o_ = nl
  if ~open('inf', root'\EMUDESK.INF', 'R') then return ''
  do while ~eof('inf')
    l_ = compress(readln('inf'), '0D'x)
    if left(l_, 2) ~= '#G' then iterate
    p_ = pos(':\', l_); if p_ < 2 then iterate
    l_ = substr(l_, p_ - 1); parse var l_ l_ '@'
    if ~exists(l_) then do; call check 0, 'the menu has a program that is not there:' l_; leave; end
    if pos(nl || l_ || nl, o_) = 0 then o_ = o_ || l_ || nl
  end
  call close 'inf'
  return substr(o_, 2)
/* starts a program where we are and waits for its window: that comes back, or 0.  id: its number, or 0 */
start:
  parse arg q_
  q_ = path_(q_); id = 0
  parse value reverse(q_) with e_ '\' .; parse value reverse(e_) with nm_ '.'
  'APPS'; before_ = nl || result
  'WORKSPACE'; here_ = result
  dk_ = ''
  do 60 until dk_ ~= ''
    if here_ = home then do; if show('P', 'DESK.1') then dk_ = 'DESK.1'; end
    else do j_ = 2 to 9; if show('P', 'DESK.'j_) then dk_ = 'DESK.'j_; end
    if dk_ = '' then call delay 25
  end
  if dk_ = '' then return 0
  address value dk_; 'RUN' q_; r_ = rc; address 'AES.1'
  if r_ > 0 then return 0
  do 240
    call delay 25
    'APPS'; l_ = result
    do while l_ ~= ''
      parse var l_ one_ (nl) l_
      if translate(word(one_, 4)) = translate(left(nm_, 8)) & pos(nl || word(one_, 1)' ', before_) = 0 then do
        id = word(one_, 1)
        if wordpos(id, mine) = 0 then mine = mine id
      end
    end
    if id > 0 then do
      w_ = window(id)
      if w_ > 0 then do; call settle; return w_; end
      'DIALOG'; if rc = 0 then return 0
    end
  end
  return 0
window:                                 /* its highest window, or 0 */
  parse arg i2_
  l2_ = windows()
  do while l2_ ~= ''
    parse var l2_ one2_ (nl) l2_
    if word(one2_, 2) = i2_ then return word(one2_, 1)
  end
  return 0
put:
  parse arg a_, x_, y_, b_, c_
  'WINDOW' a_ 'MOVE' x_ y_; call delay 10; 'WINDOW' a_ 'SIZE' b_ c_; call delay 10
  return
type:
  parse arg to_, text_
  'APP' to_
  do 60; l_ = windows(); if word(l_, 2) = to_ then leave; call delay 10; end
  call delay 25
  'TYPE' text_
  'KEY 1C0D 0'
  return
contents:                               /* a file as one line */
  parse arg q_
  if ~open('f_', q_, 'R') then return ''
  o_ = readch('f_', 4000); call close 'f_'
  return strip(space(translate(o_, '  ', '0D0A'x), 1))
wait_file:                              /* until it is there, and does not grow any more */
  parse arg q_
  was_ = -1
  do 120
    call delay 25
    if exists(q_) then do
      l_ = length(contents(q_))
      if l_ > 0 & l_ = was_ then return 1
      was_ = l_
    end
  end
  return 0
alert:                                  /* a question that nobody expected is written down, and answered */
  'DIALOG'; if rc ~= 0 then return 0
  o_ = ''; l_ = result
  parse var l_ . (nl) l_
  do while l_ ~= ''; parse var l_ . . . . . a_ (nl) l_; o_ = o_ strip(a_); end
  call line 'note   it says:' left(strip(o_), 100)
  'KEY 1C0D 0'; call delay 50
  return 1
about_box:                              /* the first entry of the first menu */
  parse arg q_
  'MENU'; if rc ~= 0 then return
  parse var result t_ i2_ . '|' a_ (nl)
  if pos('ABOUT', upper(a_)) = 0 then return
  before_ = lines(windows())
  'MENU' t_ i2_; if rc ~= 0 then return
  seen_ = 0
  do 40
    call delay 12
    'DIALOG'; if rc = 0 then do; seen_ = 1; leave; end
    if lines(windows()) > before_ then do; seen_ = 2; leave; end
  end
  call check seen_ > 0, '  its About comes'
  if seen_ = 0 then return
  call delay 50
  'KEY 1C0D 0'; call delay 50
  if lines(windows()) > before_ then do; 'WINDOW TOP CLOSE'; call delay 50; end
  'DIALOG'; call check rc ~= 0 & lines(windows()) <= before_, '  and goes'
  return
gone:                                   /* it ends, as the user would end it */
  parse arg g_
  if g_ = 0 then return
  x_ = wordpos(g_, mine); if x_ > 0 then mine = delword(mine, x_, 1)
  at_ = where(g_)
  if at_ = 0 then return
  'WORKSPACE' at_; call delay 25
  'QUIT' g_
  if rc ~= 0 then do
    'APP' g_; call delay 50
    'MENU File Quit'
    if rc ~= 0 then 'KEY 1011 4'
  end
  do k_ = 1 to 160
    call delay 12
    if where(g_) = 0 then leave
    if k_ // 40 = 0 then 'QUIT' g_
    'DIALOG'; if rc = 0 then do j_ = 1 to 4 until rc = 0; 'PRESS' word("Don't Discard No Quit", j_); end      /* "Save it?" */
  end
  return
stop_all:
  do while words(mine) > 0; call gone word(mine, words(mine)); end
  do while words(spaces) > 0; 'WORKSPACE' home; call close_ word(spaces, 1); end
  'WORKSPACE' home
  call settle
  return

/* ======== the end, and when the script itself is wrong ======== */
syntax:
  err_ = rc; at_line = sigl
  call check 0, 'the script stops in line' at_line':' errortext(err_) '-' strip(sourceline(at_line))
  signal off syntax
  address 'AES.1'
  call stop_all
  signal done
halt:
break_c:
  call line 'Stopped.'
done:
  call line ''
  call line good 'ok,' wrong 'wrong.' time()
  call line 'DONE'
  call rxwindow 'SHOW'
  exit (wrong > 0) * 10
