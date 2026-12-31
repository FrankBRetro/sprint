/* TOURST.REX - Staple-y shows SpriNT on an ST with 4 MB.  STAPLEY.PRG starts it.
 *
 *   TOURST [chapter ...]     only these: MANY SHELLS LOW COLOURS THEMES FONTS DIALOGS NAMES
 *                            SPECTRUM GEORGE DUEL TASKS THREADS END
 *
 * He comes on a screen of his own (320 x 200) between the parts; those are on the desktop, in medium
 * resolution, or in workspaces of their own. Everything goes through ports that are there anyway:
 * AES.1 (windows, workspaces, keys), DESK.1 (the desktop), MSHELL.1 and others, and his own, STAPLEY.1.
 * What the tour starts it ends again. A part whose program is not there is left out.
 *
 * SpriNT.  Copyright (C) 2026 Francis C Bullen
 * GNU GPL, version 2 or (at your option) any later version: see COPYING */
options results
call rxwindow 'HIDE'
parse upper arg what
signal on syntax
signal on halt
signal on break_c
address 'AES.1'
nl = '0A'x; mine = ''; spaces = ''; id = 0
do 60 until show('P', 'STAPLEY.1'); call delay 25; end
if ~show('P', 'STAPLEY.1') then exit 10
'WORKSPACE'; home = result
call mouse 636, 196                     /* out of the way */
all = 'HELLO MANY SHELLS LOW COLOURS THEMES FONTS DIALOGS NAMES SPECTRUM GEORGE DUEL TASKS THREADS END'
if words(what) = 0 then what = all
n = 0; h_ = ''
next:                                   /* each part comes back here */
n = n + 1
if n <= words(what) then signal value word(what, n)
call stop_all
address 'STAPLEY.1' 'OVER'
exit 0

HELLO:
  call scene '{jump}Hello! I am Staple-y.|I hold things together.||This is an Atari ST.|One processor, 8 megahertz.|It is older than my staples.||{up}And this is SpriNT.|It runs many programs at once.||{round}Shall we see how many?'
  signal next

/* ---- three programs at once, and their windows ---- */
MANY:
  call caption 'A fractal, a calendar and a shell.', 'None of them waits for the others.'
  fr = open_('FFRACT\FFRACT.PRG'); fri = id; call put fr, 0, 12, 330, 118
  fc = open_('FCAL\FCAL.PRG'); fci = id; call put fc, 300, 20, 336, 112
  sh = open_('MSHELL\MSHELL.PRG'); shi = id; call put sh, 60, 60, 480, 84
  call delay 100
  call type shi, 'ps'; call delay 200
  call type shi, 'ls c:\apps'; call delay 200
  call caption 'The windows go where you want them.', 'The fractal goes on, whoever is in front.'
  call front fc; call delay 100
  call front fr; call delay 100
  do x = 0 to 200 by 40; 'WINDOW' fr 'MOVE' x (12 + x % 10); call delay 40; end
  do x = 200 to 0 by -50; 'WINDOW' fr 'MOVE' x (12 + x % 10); call delay 40; end
  'WINDOW' fr 'ICONIFY'; call delay 100
  'WINDOW' fc 'ICONIFY'; call delay 100
  'WINDOW' fr 'OPEN'; call delay 60
  'WINDOW' fc 'OPEN'; call delay 100
  call caption 'All windows, side by side:', 'in the menu at the right. A click chooses one.'
  'EXPOSE'
  if rc = 0 then do
    call delay 450
    'WINDOWS'; l_ = nl || result; p_ = pos(nl || fc' ', l_)
    if p_ > 0 then do
      l_ = substr(l_, p_ + 1)
      x = word(l_, 3) + word(l_, 5) % 2; y = word(l_, 4) + word(l_, 6) % 2
      call mouse x, y; call delay 100
      call mouseclick x, y
    end
    else 'EXPOSE'
    call delay 400
    call mouse 636, 196
  end
  call stop_all
  call scene '{left}Did you see that?|Nobody had to wait.||I can only do one thing myself.|But I do it with conviction.'
  signal next

/* ---- the shells, and somebody who helps ---- */
SHELLS:
  call caption 'MShell: a window with tabs.', 'Each can have another shell.'
  sh = open_('MSHELL\MSHELL.PRG'); shi = id
  if sh = 0 then signal next
  call put sh, 0, 12, 632, 132
  call delay 100
  call type shi, 'lss'; call delay 150
  call scene '{up}"lss"? I know that word.|You want to see your files.||{hop}May I? I have no hands,|but I am very willing.'
  call type shi, 'ls -l /c/apps'; call delay 300
  call type shi, 'ls /c/apps | wc -l'; call delay 150
  call caption 'I did that! (The shell helped.)', 'Pipes, jobs, history: it is a Unix shell.'
  call type shi, 'sleep 8 &'; call delay 60
  call type shi, 'jobs'; call delay 150
  if exists('C:\APPS\MSHELL\BIN\OPEN.TTP') then do
    call caption '"open" is a double click.', '"close" is the opposite.'
    call type shi, 'open /c/apps'; call delay 450
    call type shi, 'close /c/apps'; call delay 250
    call caption 'A program in a workspace of its own,', 'from the shell.'
    call type shi, 'open -b -r low /c/apps/ffract/ffract.prg'; call delay 700
    call type shi, 'open -l'; call delay 300
    call type shi, 'open -w 2'; call delay 500
    'WORKSPACE' home; call delay 100
    call type shi, 'close -w 2'
    do 60 until pos(nl'2 ', nl || result) = 0; call delay 25; 'WORKSPACES'; end      /* it goes when its programs have ended */
    call delay 150
  end
  call tab 'ASH', 'dir dh0: dirs', 'For those who come from Workbench.'
  call tab 'DOS', 'dir c:\apps\e*.*', 'For those who come from a PC.'
  call tab 'VSH', 'show system', 'And for those who come from a VAX.'
  call stop_all
  signal next
tab:
  parse arg kind_, line_, words_
  if ~show('P', 'MSHELL.1') then return
  address 'MSHELL.1' 'NEWTAB SHELL' kind_
  if rc ~= 0 then return
  call caption 'Another tab, another shell.', words_
  'APP' shi
  call delay 100
  call type shi, line_
  call delay 300
  return

/* ---- the same in low resolution, with small letters ---- */
LOW:
  call caption 'Now in low resolution, 320 x 200.', 'The letters are 6 by 8 dots there.'
  call delay 100
  if ~space(0) then signal next
  sh = open_('MSHELL\MSHELL.PRG'); shi = id
  if sh > 0 then do
    call put sh, 0, 12, 316, 110
    call delay 50
    call type shi, 'date; uptime'; call delay 200
    if show('P', 'MSHELL.1') then do
      address 'MSHELL.1' 'NEWWINDOW'
      call delay 100
      wn = window(shi); call put wn, 20, 84, 296, 110
      call type shi, 'ps'; call delay 250
    end
  end
  call leave_
  call scene '53 letters in a line,|and I have read every one.||{left}Well. I have seen them.'
  signal next

/* ---- fewer colours: less memory, and more speed ---- */
COLOURS:
  call caption 'Every workspace has its own colours.', '320 x 200 with 2: that needs 8 KB.'
  call delay 200
  call few 256
  call caption 'With 4 colours...', '320 x 200 again, and 16 KB.'
  call delay 150
  call few 512
  call caption '...and 640 x 200 with 2.', 'That is the quickest one.'
  call delay 150
  call few 257
  signal next
few:
  arg mode_
  if ~space(mode_) then return
  w1 = open_('FCAL\FCAL.PRG')
  'WORKSPACES'; parse var result one (nl) .
  if w1 > 0 then do; 'WINDOW' w1 'MOVE 0 12'; call delay 50; 'WINDOW' w1 'FULL'; end
  call delay 250
  call leave_
  return

/* ---- programs made with SpIDE, and their colours ---- */
THEMES:
  call caption 'These programs are made with SpIDE.', 'In 16 colours they like to dress up.'
  call delay 150
  if ~space(0) then signal next
  p = '\APPS\FCAL\FCAL.PRG'
  w1 = open_(p)
  if w1 > 0 then do
    call put w1, 0, 12, 316, 184
    do 40 until show('P', 'FCAL.1'); call delay 25; end
    call wear 'FCAL.1', 'Dune Lagoon Aubergine Pine Tempest'
  end
  call quit_
  p = '\APPS\TASKMAN\SPIDE\TASKMAN.PRG'
  if exists('C:'p) then do
    w1 = open_(p); call put w1, 0, 12, 316, 150
    call delay 200
    call wear 'TASKMAN.1', 'Harvest Damson Nautical'
  end
  call leave_
  call scene '{warm}I was teal before it|was a theme.||I was here first.'
  signal next
wear:
  parse arg port_, looks_
  if ~show('P', port_) then return
  do i_ = 1 to words(looks_)
    address value port_
    'THEME' word(looks_, i_); worn_ = rc    /* the small ones for an ST have none */
    if worn_ > 0 then do
      address 'AES.1'; return
    end
    address 'AES.1'
    call delay 160
  end
  return

/* ---- letters ---- */
FONTS:
  call caption 'Outline fonts, from XGDOS.', 'Any size, on the screen and on paper.'
  if exists(home_()'FONTS.RTF') then do
    w1 = open_('EDWORD\EDWORD.PRG' home_()'FONTS.RTF')
    if w1 > 0 then do; 'WINDOW' w1 'MOVE 0 12'; 'WINDOW' w1 'SIZE 636 134'; end
    call delay 500
    'MENU View "100%"'; call delay 400
  end
  call quit_
  signal next

/* ---- dialogs that nobody has to wait for ---- */
DIALOGS:
  call caption 'A dialog is open. And?', 'All the others go on, even its own program.'
  fr = open_('FFRACT\FFRACT.PRG'); call put fr, 300, 12, 330, 118
  fc = open_('FCAL\FCAL.PRG'); fci = id; call put fc, 0, 12, 336, 118
  call delay 50
  'APP' fci; call delay 50
  'MENU Edit "New event"'; call delay 150
  call typed fci, 'Oil the hinge'; call delay 100
  tx = open_('TEXT\TEXT.PRG'); txi = id
  call delay 50
  'APP' txi; call delay 50
  'MENU File Open'; call delay 250
  call front fr; call delay 150
  call caption 'Two dialogs, and a fractal that does not care.', 'On its own, the AES would have stopped them all.'
  call delay 200
  call stop_all
  signal next

/* ---- long names, and the desktop does as it is told ---- */
NAMES:
  if ~exists('E:\README.please') then signal next
  call caption 'Long file names, on drive E.', 'It is a file on C: SpriNT makes a disk of it.'
  if show('P', 'DESK.1') then do
    address 'DESK.1' 'OPEN E:\'
    call delay 150
    'WINDOWS'; parse var result dw .
    call put dw, 0, 12, 420, 100
    call delay 150
    address 'DESK.1' 'SELECT *.txt'; call delay 150
  end
  sh = open_('MSHELL\MSHELL.PRG'); shi = id; call put sh, 140, 56, 492, 88
  call type shi, 'cd /e; ls -l'; call delay 250
  call type shi, 'cat My*1.txt'; call delay 150
  call type shi, 'cp README.please "A copy with a very long name.txt"'; call delay 150
  if show('P', 'DESK.1') then do
    call caption 'The desktop sees the new one, too.', 'A script opens its windows and picks its files.'
    address 'DESK.1' 'REFRESH E:\'; call front dw; call delay 200
    address 'DESK.1' 'SELECT *copy*'; call delay 200
  end
  call type shi, 'rm "A copy with a very long name.txt"'; call delay 50
  tx = open_('TEXT\TEXT.PRG'); txi = id
  call caption 'And so do the file dialogs.', ''
  'APP' txi; call delay 50
  'MENU File Open'; call delay 100
  'DIALOG'; dl = result
  call typed 0, 'E:\*.*'; call key '1C0D', 0; call delay 300
  call key '011B', 0
  call stop_all
  if show('P', 'DESK.1') then do
    call caption 'The desktop has a port for scripts.', 'So it can tidy up after me.'
    call desk 'C:\APPS\', 0, 12, 300, 100
    call desk 'C:\DEMOS\', 180, 34, 300, 80
    call desk 'C:\STREX\', 330, 56, 300, 80
    address 'DESK.1' 'SELECT *.REX'; call delay 120
    'WINDOWS'; w = result
    do 3
      parse var w one (nl) w; parse var one h_ .
      'WINDOW' h_ 'BACK'; call delay 60
    end
    address 'DESK.1' 'CLOSE ALL'; call delay 100
  end
  call scene '{jump}Names with spaces in them!||Mine only has a hyphen.|It holds the y on.'
  signal next
desk:
  parse arg path_, x_, y_, b_, h_
  address 'DESK.1' 'OPEN' path_
  call delay 80
  'WINDOWS'; parse var result dw_ .
  call put dw_, x_, y_, b_, h_
  call delay 80
  return

/* ---- another computer, in a window. Its ROM is not ours to give away ---- */
SPECTRUM:
  if ~exists('C:\APPS\SPECS\48.ROM') then signal next
  call batman_
  call caption 'A ZX Spectrum, in a window.', 'Its Z80 becomes 68000 code while it runs.'
  call delay 200
  if ~space(0) then signal next
  sp = open_('SPECS\SPECS.PRG' game); spi = id
  if sp > 0 then do
    if game = '' then do
      call delay 1100                   /* it tests its memory, as it did then */
      call slowly spi, 'p1985'          /* PRINT 1985 */
      call slowly spi, 'b2'             /* BORDER 2 */
    end
    else do
      call delay 600
      call play_ spi
    end
    was = pause_(1)
    call away_ 'Nobody looks at it now: it waits.', 'It goes on where it was.', 300
    call delay 300
    'APP' spi; call delay 30
    call pause_ was
    'MENU Options "Full screen"'
    if game = '' then call delay 500; else call delay 1200
    call back_
  end
  call stop_all
  if game = '' then kb = 48; else kb = 128
  call scene '{left}'kb' kilobytes.|I have drawers|bigger than that.'
  signal next
GEORGE:
  if ~exists('C:\APPS\GEORGE\D32.ROM') then signal next
  game = 'C:\APPS\GEORGE\THE_KING.PAK'; if ~exists(game) then game = ''
  call caption 'GEORGE, a Dragon 32 from Wales.', 'A 6809 this time. It is green, and proud of it.'
  call delay 200
  if ~space(0) then signal next
  ge = open_('GEORGE\GEORGE.PRG' game); gei = id
  if ge > 0 then do
    call delay 700
    if game = '' then do
      call slowly gei, "10 i=i+1'print i;'goto 10"         /* the ' is where a Dragon has its : */
      call slowly gei, 'run'
    end
    else do                             /* normal speed, one player, no practice: then it shows its levels */
      'APP' gei; call delay 30
      do 7; 'TYPE n'; call delay 70; 'TYPE 1'; call delay 70; end
      call delay 1400
    end
    was = pause_(0)
    call away_ 'GEORGE goes on in the dark.', 'That is a choice in his menu.', 500
    call delay 300
    'APP' gei; call delay 30
    call pause_ was
    'MENU Options "Full screen"'
    if game = '' then call delay 500; else call delay 1200
    call back_
  end
  call stop_all
  signal next
play_:                                  /* Batman: from the title to the keyboard, and then right, and fire */
  parse arg to_
  'APP' to_; call delay 30
  'TYPE  '; call delay 500
  do 14; 'TYPE 1'; call delay 40; end
  call delay 700
  do 3
    do 25; 'TYPE p'; call delay 10; end
    do 8; 'TYPE  '; call delay 20; end
  end
  call delay 100
  return
away_:                                  /* to the desktop for a while, and back to the other workspace */
  parse arg one_, two_, long_
  'WORKSPACE' home
  call caption one_, two_
  call delay long_
  'WORKSPACE' two
  return
slowly:                                 /* a key at a time, for a machine that looks 50 times a second at most */
  parse arg to_, text_
  'APP' to_; call delay 30
  do i_ = 1 to length(text_); 'TYPE' substr(text_, i_, 1); call delay 45; end
  call key '1C0D', 0; call delay 250
  return

/* both at once in one low resolution screen, and Fprio says who may run */
DUEL:
  if ~(exists('C:\APPS\SPECS\48.ROM') & exists('C:\APPS\GEORGE\D32.ROM')) then signal next
  call scene '{left}Two old computers and one|processor. Who gets it?||{up}Fprio decides. The busiest|one goes to "Later", then|the other to "When all is idle".||{warm}Watch the numbers in|their title bars.'
  if ~space(0) then signal next
  call batman_
  do turn_ = 1 to 2                     /* without the game, if there is no room for it */
    address 'STAPLEY.1' 'LEAVE 700'     /* SPECS takes what there is, but GEORGE is still to come */
    sp = open_('SPECS\SPECS.PRG' game); spi = id
    call delay 600
    address 'STAPLEY.1' 'LEAVE 0'
    if sp = 0 then leave turn_
    call no_dialog
    was = pause_(0)                     /* both are to run */
    call put sp, 0, 11, 208, 92
    fp = open_('TASKMAN\FPRIO.APP'); fpi = id            /* before GEORGE, who makes do with what is left */
    if fp > 0 then do; 'WINDOW' fp 'MOVE 8 150'; call delay 50; end
    ge = open_('GEORGE\GEORGE.PRG'); gei = id
    call delay 100
    if no_dialog() = 0 then leave turn_
    'APP' spi; call delay 50; call pause_ was
    call quit_; call quit_; call quit_
    sp = 0; ge = 0
    if game = '' then leave turn_
    game = ''
  end
  if (ge > 0) & (fp > 0) then do
    call delay 500
    ewas = pause_(0)
    call put ge, 112, 104, 208, 96
    call slowly gei, "10 i=i+1'print i;'goto 10"          /* one sees who gets on */
    call slowly gei, 'run'
    call delay 500
    'WINDOW' fp 'FRONT'; call delay 100
    call level_ 5; call delay 1000                         /* Later (10): the other one has most of it */
    call level_ 6; call delay 1000                         /* When all is idle (20): now that one stands still */
    'APP' gei; call delay 50; call pause_ ewas
  end
  if sp > 0 then do; 'APP' spi; call delay 50; call pause_ was; end
  call stop_all
  call scene '{right}One ran, one crawled.|Then the other way round,|and that one stood still.||{jump}I would make a splendid|scheduler. Everybody gets|a staple.'
  signal next
no_dialog:                              /* an alert that nobody asked for: 1 if there was one */
  'DIALOG'; if rc ~= 0 then return 0
  'PRESS OK'; call delay 100
  return 1
pause_:                                 /* "Pause in background" of the program in front, 1 or 0; returns how it was: it remembers that */
  arg on_
  'MENU'; l_ = result; is_ = 0
  p_ = pos('Pause in background', l_)
  if p_ = 0 then return 0
  l_ = left(l_, p_); l_ = substr(l_, lastpos(nl, l_) + 1)
  is_ = word(l_, 3) = 'C'
  if is_ ~= on_ then do; 'MENU Options "Pause in background"'; call delay 40; end
  return is_
level_:                                 /* the busiest program gets that line of Fprio's submenu */
  arg lev_
  'APP' fpi; call delay 50; call key '3920', 0
  call delay 900                        /* with two like these it takes a while until it is open */
  call mouse 60, 109; call delay 100    /* the first line; its submenu opens */
  call mouse 190, 109; call delay 100
  do i_ = 2 to lev_; call mouse 190, 101 + 8 * i_; call delay 25; end
  call delay 200
  call mouseclick 190, 101 + 8 * lev_
  call delay 100
  call mouse 316, 90                    /* out of the way */
  return
batman_:                                /* the user's own, if there is one */
  do i_ = 1 to 3
    game = 'C:\APPS\SPECS\' || word('BATMAN.Z80 BATMAN.SNA BATMA128.Z80', i_)
    if exists(game) then return
  end
  game = ''
  return

/* ---- work in the background, and who looks after it ---- */
TASKS:
  call caption 'Fbench measures this machine,', 'in a workspace of its own.'
  call delay 200
  if ~space(1) then signal next
  fb = open_('FBENCH\FBENCH.PRG'); fbi = id
  if fb > 0 then do; 'APP' fbi; call delay 50; 'MENU Tests "Run selected"'; call delay 300; end
  'WORKSPACE' home
  call caption 'It goes on, behind this one.', 'The task manager can see it.'
  tm = open_('TASKMAN\TASKMAN.APP'); call put tm, 0, 12, 420, 132
  call delay 500
  call look_ two
  call quit_
  p = '\APPS\TASKMAN\SPIDE\TASKMAN.PRG'
  if exists('C:'p) then do
    call caption 'The task manager again,', 'this time the one made with SpIDE.'
    tm = open_(p); call put tm, 0, 12, 420, 124
    call delay 500
    call look_ two
    call quit_
  end
  call caption 'And Fprio, the small one.', 'A click shows who is busy.'
  fp = open_('TASKMAN\FPRIO.APP'); fpi = id
  if fp > 0 then do
    'WINDOW' fp 'MOVE 60 30'; call delay 50
    'APP' fpi; call delay 50; call key '3920', 0
    call delay 600
    call mouse 100, 87; call delay 100; call mouse 275, 87; call delay 100
    do i_ = 1 to 6; call mouse 275, 87 + 8 * i_; call delay 40; end
    call delay 200
    call mouseclick 600, 60             /* nothing is chosen */
    call delay 50; call key '011B', 0; call delay 50
    call mouse 636, 196
  end
  if exists('C:\APPS\DASHER\DASHER.PRG') then do      /* it makes its workspace itself */
    call quit_
    call caption 'Dasher: the whole machine at a glance,', 'in sixteen colours of its own.'
    call delay 150
    address 'DESK.1' 'RUN C:\APPS\DASHER\DASHER.PRG'
    call delay 1100
    'WORKSPACE'
    if result ~= home then do
      call key '3920', 0; call delay 900        /* the space bar: the graphs below */
      call key '3920', 0; call delay 900        /* and once more: each process and its threads, live */
      call key '3920', 0; call delay 200
      'QUIT DASHER'; call delay 150
    end
    'WORKSPACE' home; call delay 50
  end
  call stop_all
  call scene '{left}It measured, we looked,|and nobody was in the way.||I measure in staples.|One of them is one staple long.'
  signal next
look_:                                  /* a look at the other workspace, and back */
  arg n_
  'WORKSPACE' n_; call delay 250
  'WORKSPACE' home; call delay 200
  return

/* ---- threads ---- */
THREADS:
  p = '\APPS\SPIDE\EXAMPLES\QUARTET\QUARTET.PRG'
  if ~exists('C:'p) then signal next
  call scene '{round}One program can do four|things, too. In four threads,|each with its own priority.||{up}Watch how quickly|each quarter fills.'
  call caption 'Quartet: four threads, one program.', 'It has the whole screen for a while.'
  qu = open_(p); qui = id
  if qu > 0 then do
    call delay 50; 'APP' qui; call delay 50; 'MENU Show Start'
    call delay 1500
    'QUIT' qui; call delay 100          /* back to its window; and the next one ends it */
    call back_
  end
  call stop_all
  signal next

END:
  call stop_all
  address 'STAPLEY.1' 'DETONATE {jump}That was SpriNT 1.0, Tyndrum.|Free, and made for your ST.||{up}What is this button here?|It says: "Detonate".||{warm}I do not know that word.||{hot}It sounds helpful.'
  signal next

syntax:
  say 'TOURST: line' sigl errortext(rc)
halt:
break_c:
  signal off syntax; signal off halt; signal off break_c
  call stop_all
  if show('P', 'STAPLEY.1') then address 'STAPLEY.1' 'OVER'
  exit 10

/* he says it; if the user has had enough, that is the end of the tour */
scene:
  parse arg text_
  'WORKSPACE' home
  address 'STAPLEY.1' 'SCENE' text_
  if rc ~= 0 then signal halt
  return
/* his window on the desktop, below the others */
caption:
  parse arg one_, two_
  address 'STAPLEY.1' 'CAPTION' one_'|'two_
  if rc ~= 0 then signal halt
  'WINDOWS'; w_ = result
  p_ = pos('Staple-y', w_)
  if p_ > 0 then do
    l_ = left(w_, p_); h_ = word(substr(l_, lastpos(nl, l_) + 1), 1)
    'WINDOW' h_ 'MOVE 96 141'
    'WINDOW' h_ 'FRONT'
  end
  return
home_:                                  /* where this script is */
  return 'C:\DEMOS\STAPLEY\'
/* a workspace in that resolution: 0 low, 1 medium; + 256 with 2 colours, + 512 with 4 */
space:
  arg mode_
  'WORKSPACE NEW' mode_
  if rc ~= 0 then return 0
  two = result; spaces = spaces two
  call delay 100
  return 1
leave_:                                 /* it goes, and all in it */
  call stop_all
  return
back_:                                  /* from a program that has the whole screen */
  'WORKSPACE' home; call delay 100
  return
/* starts a program in C:\APPS and waits for its window: that is what comes back, or 0. id: its number */
open_:
  parse arg path
  if left(path, 1) ~= '\' then path = '\APPS\'path
  parse var path file rest
  file = substr(file, lastpos('\', file) + 1); parse var file name '.'
  id = 0
  if ~exists('C:'word(path, 1)) then return 0
  'APPS'; before = nl || result
  'WORKSPACE'; if result = home then address command 'RUN C:'path
  else do                               /* what we start comes up where we are: so the desktop there does it */
    do 60 until dk_ ~= ''
      dk_ = ''
      do i_ = 2 to 9; if show('P', 'DESK.'i_) then dk_ = 'DESK.'i_; end
      if dk_ = '' then call delay 25
    end
    if dk_ = '' then return 0
    address value dk_; 'RUN C:'path; r_ = rc; address 'AES.1'; rc = r_
  end
  if rc > 0 then return 0
  do 160
    call delay 25
    'APPS'; l = result
    do while l ~= ''
      parse var l one (nl) l
      if (word(one, 4) = name) & (pos(nl || word(one, 1)' ', before) = 0) then do
        id = word(one, 1)
        if wordpos(id, mine) = 0 then mine = mine id
      end
    end
    if id > 0 then do; h_ = window(id); if h_ > 0 then return h_; end
  end
  return 0
window:                                 /* its window on top, or 0 */
  arg id_
  'WINDOWS'; w_ = result
  do while w_ ~= ''
    parse var w_ one_ (nl) w_
    if word(one_, 2) = id_ then return word(one_, 1)
  end
  return 0
put:
  parse arg w_, x_, y_, b_, h_
  if w_ > 0 then do; 'WINDOW' w_ 'MOVE' x_ y_; call delay 10; 'WINDOW' w_ 'SIZE' b_ h_; end
  return
front:
  arg w_
  if w_ > 0 then 'WINDOW' w_ 'FRONT'
  return
/* a key at a time, so that one can read it; and Return */
type:
  parse arg to_, text_
  call typed to_, text_
  call key '1C0D', 0
  return
typed:
  parse arg to_, text_
  if to_ > 0 then do                    /* a busy machine: it may take a while until its window is on top */
    'APP' to_
    do 60; 'WINDOWS'; l_ = result; if (word(l_, 2) = to_) & (word(l_, 7) = 'A') then leave; call delay 10; end
    call delay 10
  end
  do i_ = 1 to length(text_); 'TYPE' substr(text_, i_, 1); call delay 5; end
  return
key:
  'KEY' arg(1) arg(2)
  return
quit_:                                  /* the last one ends */
  if words(mine) = 0 then return
  i_ = word(mine, words(mine)); mine = subword(mine, 1, words(mine) - 1)
  call gone i_
  return
gone:
  parse arg g_
  'WORKSPACE'; now_ = result
  'APPS'; l_ = nl || result; p_ = pos(nl || g_' ', l_)
  if p_ = 0 then return
  if word(substr(l_, p_ + 1), 2) ~= now_ then do    /* so that a question it asks can be seen */
    'WORKSPACE' word(substr(l_, p_ + 1), 2); call delay 25
  end
  'QUIT' g_
  if rc ~= 0 then do                    /* it has never told the AES that it knows AP_TERM */
    'APP' g_; call delay 50
    'MENU File Quit'
    if rc ~= 0 then call key '1011', 4  /* no such menu: Control Q */
  end
  do k_ = 1 to 120
    call delay 12
    if k_ // 30 = 0 then 'QUIT' g_
    'APPS'; if pos(nl || g_' ', nl || result) = 0 then return
    'DIALOG'; if rc = 0 then do       /* "Save it?" */
      d_ = result
      if pos("Don't", d_) > 0 then "PRESS Don't"; else if pos('Discard', d_) > 0 then 'PRESS Discard'; else if pos('|No', translate(d_, '|', ' ')) > 0 then 'PRESS No'
    end
  end
  return
stop_all:
  'WORKSPACE'; hid_ = (words(mine) > 1) & (result = home) & datatype(h_, 'W')
  if hid_ then do                       /* all at once out of sight: nobody draws what the next one that ends uncovers */
    'WINDOW' h_ 'FRONT'; call delay 25
    'HIDE OTHERS STAPLEY'; call delay 50
  end
  do while words(mine) > 0; call quit_; end
  if hid_ then do; 'WINDOW' h_ 'FRONT'; 'HIDE NONE'; call delay 25; end
  do while words(spaces) > 0; parse var spaces s_ spaces; 'WORKSPACE' home; 'WORKSPACE CLOSE' s_; call delay 50; end
  'WORKSPACE' home
  return
