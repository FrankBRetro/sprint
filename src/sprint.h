/*
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2026 Frank C. Bullen
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/* sprint.h - central kernel definitions */

#ifndef SPRINT_H
#define SPRINT_H

#include "types.h"

#define SPRINT_NAME     "SpriNT"
#define SPRINT_MAJOR    1
#define SPRINT_MINOR    0
#define SPRINT_RELEASE  "Tyndrum"       /* each release has a name */

/* Version reported in the MiNT cookie.  MultiTOS 1.0x shipped MiNT 1.08,
 * so that is what applications and XGEM see by default.  MINT.CNF can
 * override it with MINT_VERSION=. */
#define DEFAULT_MINT_VERSION 0x0108

#define NSIG        32
#define MAX_OPEN    32          /* user handles 0..31                   */
#define MIN_HANDLE  (-5)        /* -1 CON -2 AUX -3 PRN -4 MIDIIN -5 MIDIOUT */
#define NHANDLES    (MAX_OPEN - MIN_HANDLE)
#define MAXPROC     64             /* on SpriNTtoMac more: maxproc */
#define MACPROC     28000          /* as good as unlimited: the memory ends first */
/* Per-process stacks, one block: the system stack the kernel runs on, and
 * above it the initial supervisor stack (trap frames, ROM VDI, the trap #2
 * handler of an AES).  They must be separate: see ENTER in entry.S. */
#define SYSSTACK_SIZE 4096
#define KSTACK_SIZE (SYSSTACK_SIZE + 4096)
#define PATH_MAX    128
#define NAME_MAX    PATH_MAX     /* one name can take up the whole path */
#define NDRIVES     32
#define HZ          200         /* Timer C rate                          */
#define PIPESIZ     4096

/* ---------- 68k exception / trap frame ---------- */

/* Saved by every kernel entry point (trap, timer, exception) in this
 * order: movem.l d0-d7/a0-a6,-(sp) on top of the CPU frame.  On 68010+
 * the CPU frame carries a format word after the PC. */
struct tframe {
    ulong d[8];
    ulong a[7];
    ushort sr;
    ulong pc;          /* word aligned only - fine on 68k            */
    ushort fmt;        /* valid only when cpu_level >= 10             */
} PACKED2;

#define TF_SIZE_BYTES 66   /* regs + sr + pc, without the format word */

#define SR_SUPER   0x2000
#define SR_IPLMASK 0x0700
#define SR_TRACE   0x8000

/* layout checks: the assembler code depends on these offsets */
typedef char tframe_pc_must_be_at_62[(offsetof(struct tframe, pc) == 62) ? 1 : -1];
typedef char tframe_sr_must_be_at_60[(offsetof(struct tframe, sr) == 60) ? 1 : -1];

/* ---------- basepage ---------- */

struct basepage {
    char *p_lowtpa;
    char *p_hitpa;
    char *p_tbase;
    long  p_tlen;
    char *p_dbase;
    long  p_dlen;
    char *p_bbase;
    long  p_blen;
    char *p_dta;
    struct basepage *p_parent;
    long  p_flags;     /* "reserved" in TOS; MiNT keeps prgflags here */
    char *p_env;
    char  p_stdfh[6];
    char  p_resrvd1;
    char  p_curdrv;
    long  p_resrvd2[18];
    char  p_cmdlin[128];
};

/* ---------- memory ---------- */

#define M_INUSE   0x0001
#define M_KEEP    0x0002   /* Ptermres'd                                 */
#define M_SHARED  0x0004   /* shared between processes (Pvfork / Pexec 4)*/
#define M_FORKED  0x0008   /* Pfork copy, swapped on context switch      */
#define M_TT      0x0010   /* lives in TT/alternate RAM                  */
#define M_KERNEL  0x0020
#define M_BASEPAGE 0x0040
#define M_SYSTEM  0x0080   /* VS_ROMMEM: process 0 has it, anybody may free it */

/* Protection modes from Mxalloc bits 4-6 / prgflags bits 4-5 (used by
 * the 030 MMU code in phase 3; recorded from phase 1). */
#define PROT_PRIVATE  0
#define PROT_GLOBAL   1
#define PROT_SUPER    2
#define PROT_READABLE 3

struct mregion {
    ulong base;
    ulong len;
    ushort flags;
    ushort prot;
    short links;            /* number of processes referencing it        */
    struct proc *in_place;  /* M_FORKED: whose contents are in memory    */
    struct mregion *next;   /* arena list, address ordered               */
};

/* per-process reference to a region */
struct pregion {
    struct mregion *reg;
    void *save;             /* M_FORKED save buffer when not in place     */
};

#define PREG_STEP 16          /* per-process region table grows by this */

typedef char basepage_cmdlin_at_128[(offsetof(struct basepage, p_cmdlin) == 128) ? 1 : -1];

/* ---------- files ---------- */

struct fdesc;
struct xattr;

struct devops {
    const char *name;
    long (*read)(struct fdesc *f, char *buf, long n);
    long (*write)(struct fdesc *f, const char *buf, long n);
    long (*lseek)(struct fdesc *f, long where, short how);
    long (*ioctl)(struct fdesc *f, short cmd, void *arg);
    long (*close)(struct fdesc *f, short pid);
    long (*select)(struct fdesc *f, short mode);   /* 0 read 1 write: 1 = ready */
    long (*datime)(struct fdesc *f, ushort *td, short set);
    short needs_lock;      /* touches ROM: take the big kernel lock       */
};

#define O_ACCMODE  0x0003
#define O_RDONLY   0x0000
#define O_WRONLY   0x0001
#define O_RDWR     0x0002
#define O_APPEND   0x0008
#define O_SHMODE   0x0070
#define O_NDELAY   0x0100
#define O_CREAT    0x0200
#define O_TRUNC    0x0400
#define O_EXCL     0x0800

struct fdesc {
    struct devops *ops;
    void *data;
    long pos;
    short flags;
    short links;
    short rom;             /* ROM GEMDOS handle (tosfs)                   */
    short drv;             /* drive for Dlock / Fxattr                    */
    char *name;
};

#define FD_CLOEXEC 1

/* MiNT ioctl codes */
#define FSTAT      (('F'<<8)|0)
#define FIONREAD   (('F'<<8)|1)
#define FIONWRITE  (('F'<<8)|2)
#define FTRUNCATE  (('F'<<8)|4)
#define TIOCGETP   (('T'<<8)|0)
#define TIOCSETN   (('T'<<8)|1)
#define TIOCGETC   (('T'<<8)|2)
#define TIOCSETC   (('T'<<8)|3)
#define TIOCGLTC   (('T'<<8)|4)
#define TIOCSLTC   (('T'<<8)|5)
#define TIOCGPGRP  (('T'<<8)|6)
#define TIOCSPGRP  (('T'<<8)|7)
#define TIOCFLUSH  (('T'<<8)|8)
#define TIOCSTOP   (('T'<<8)|9)
#define TIOCSTART  (('T'<<8)|10)
#define TIOCGWINSZ (('T'<<8)|11)
#define TIOCSWINSZ (('T'<<8)|12)
#define TIOCGFLAGS (('T'<<8)|22)
#define TIOCSFLAGS (('T'<<8)|23)
#define F_DUPFD    0
#define F_GETFD    1
#define F_SETFD    2
#define F_GETFL    3
#define F_SETFL    4
#define F_GETLK    5
#define F_SETLK    6
#define F_SETLKW   7

/* GEMDOS calls private to SpriNT, for an AES (cookie 'SprT'; other kernels
 * and older versions answer EINVFN).  See sched.c. */
#define SPR_SLEEP    0x1f0  /* (short *own, short *shared, short keys, ushort ms) */
#define SPR_WAKE     0x1f1  /* (short *own) */
#define SPR_SCREEN   0x1f2  /* (long front): sched.c                    */
#define SPR_RESCHED  0x1f3  /* address of need_resched                  */
#define SPR_EV_OWN     1    /* what SPR_SLEEP returns: *own is set           */
#define SPR_EV_SHARED  2    /* *shared is set                                */
#define SPR_EV_KEYS    4    /* a key is waiting, or the shift state changed  */
#define SPR_EV_EXIT    8    /* a process has ended                           */

/* Dcntl codes private to SpriNT */
#define SPR_CONCAP   (('S'<<8)|0x43)   /* arg: handle (pipe) or -1 to stop */
#define SPR_GETINFO  (('S'<<8)|0x49)   /* arg: struct sprinfo *          */

struct xattr {
    ushort mode;
    long index;
    ushort dev;
    ushort reserved1;
    ushort nlink;
    ushort uid;
    ushort gid;
    long size;
    long blksize;
    long nblocks;
    short mtime, mdate;
    short atime, adate;
    short ctime, cdate;
    short attr;
    short reserved2;
    long reserved3[2];
} PACKED2;

#define S_IFCHR  0020000
#define S_IFDIR  0040000
#define S_IFREG  0100000
#define S_IFIFO  0120000

/* ---------- processes ---------- */

#define S_RUN    0     /* on CPU                                          */
#define S_READY  1
#define S_WAIT   2     /* sleeping, interruptible by signals              */
#define S_IOWAIT 3     /* sleeping, not interruptible (vfork parent)       */
#define S_STOP   4
#define S_ZOMBIE 5
#define S_FREE   6

struct sigaction_k {
    void (*handler)(long);
    ulong mask;
    ushort flags;
};
#define SIG_DFL ((void (*)(long))0)
#define SIG_IGN ((void (*)(long))1)

#define SIGNULL  0
#define SIGHUP   1
#define SIGINT   2
#define SIGQUIT  3
#define SIGILL   4
#define SIGTRAP  5
#define SIGABRT  6
#define SIGPRIV  7
#define SIGFPE   8
#define SIGKILL  9
#define SIGBUS  10
#define SIGSEGV 11
#define SIGSYS  12
#define SIGPIPE 13
#define SIGALRM 14
#define SIGTERM 15
#define SIGURG  16
#define SIGSTOP 17
#define SIGTSTP 18
#define SIGCONT 19
#define SIGCHLD 20
#define SIGTTIN 21
#define SIGTTOU 22
#define SIGIO   23
#define SIGXCPU 24
#define SIGXFSZ 25
#define SIGVTALRM 26
#define SIGPROF 27
#define SIGWINCH 28
#define SIGUSR1 29
#define SIGUSR2 30
#define SIGPWR  31

#define UNMASKABLE ((1UL<<SIGKILL)|(1UL<<SIGSTOP)|(1UL<<SIGCONT))

struct sigctx {          /* pushed on the user stack for a handler    */
    ulong magic;
    struct tframe tf;
    ulong oldmask;
} PACKED2;
#define SIGCTX_MAGIC 0x5350524EUL   /* "SPRN" */

struct context {
    ulong ksp;             /* saved supervisor sp (switch_to)            */
    ulong usp;
    uchar fpu[332];        /* fsave + fp0-7 + control regs                */
    short fpu_used;
    short pad;             /* keep the size a multiple of 4           */
};

/* a process waiting in Pmsg (proc.c) */
struct msgslot {
    struct msgslot *next;
    long mbox;
    short writer;
    short done;
    struct proc *p;
    long m1, m2;
    short pid;
    short then_read;             /* mode 2: wait for the reply next     */
};

/* What belongs to the program and not to one of its threads.  A process has at least
 * one thread, itself. */
struct task {
    short users;                 /* threads that are not at their end */
    short ending;                /* Pterm: the others stop, too */
    short system;                /* the AES: no limit as for an old program */
    long code;
    struct sigaction_k sa[NSIG];
    struct basepage *base;
    short curdrv;
    ushort umask;
    char *cwd[NDRIVES];          /* kmalloc'd, NULL = root              */
    struct fdesc *fd[NHANDLES];
    uchar fdflags[NHANDLES];
    struct pregion *mem;         /* kmalloc'd, grows as needed           */
    short memcap;
    short nmem;
    long memused;
    long lim_mem, lim_data;      /* Psetlimit, 0 = unlimited            */
    char *env_copy;
};

struct proc {
    struct context ctx;          /* must stay first: used by switch.S  */
    ulong syslo, systop;         /* system stack; used by entry.S       */
    short sysbusy;               /* system stack in use                 */
    long  oldssp;                /* what Super() gave the program last; used by entry.S */
    struct task *tk;             /* what its threads have together       */
    struct proc *leader;         /* of a thread: the first one.  Else NULL */
    void *tstack;                /* of a thread: its stack, if it is ours */
    short joined, detached;      /* somebody waits for its end; nobody will */
    short pid, ppid, pgrp;
    short tgid;                  /* the number of the process: that of the first thread */
    short uid, gid, euid, egid;
    short state;
    short nice;
    short slice;                 /* ticks left                          */
    short domain;
    long exitcode;
    void *wchan;                 /* what we sleep on                    */
    long wakeval;                /* value passed by wakeup              */
    long tmo_when;               /* sleep_timeout deadline (ticks)      */
    short timed_out;
    short hog;                   /* has used up its last slice: sched.c */
    ulong sigpending;
    ulong sigmask;
    short sigdepth;
    ulong oldmasks[8];           /* masks to restore, per handler depth */
    ulong pause_oldmask;         /* Psigpause                           */
    short pause_restore;
    short stopsig;               /* reported once to Pwait3            */
    char name[16];
    char fname[PATH_MAX];
    long alarm;                  /* tick of pending Talarm, 0 = none   */
    ulong systime, usrtime;      /* ticks                               */
    ulong chsys, chusr;
    long lim_cpu;                /* Psetlimit, 0 = unlimited           */
    long usrval;
    ulong *kstack;               /* base of kernel stack                */
    struct proc *vfork_child;    /* parent waits for this one           */
    struct proc *vfork_parent;   /* we run in this one's memory (Pvfork) */
    void *selkey[8];             /* Fselect: what this process waits on  */
    short nselkey, selall;       /* selall: woken by anything            */
    short selecting, sel_woken;
    ulong sig_noted;             /* debug: last pending set reported    */
    struct proc *qnext, *qprev;  /* run queue / wait queue links        */
    struct proc *gnext;          /* all-process list                    */
    struct tframe *tf;           /* frame of the current kernel entry   */
    ushort *uargs;               /* its argument pointer                */
    short superreq;              /* Super(): 1 enter, 2 leave           */
    ulong supersp;
    short in_rom;                /* >0: inside non re-entrant ROM code  */
    short kpreempt;              /* kernel code may be preempted        */
    short lockdepth;             /* depth of big lock held              */
    short midiin, midiout;       /* Fmidipipe                           */
    long sel_timeout;
    ulong *vecs;                 /* vectors when it was made: sched.c    */
    void *mintview;              /* MiNT 1.08 style proc image (procfs)  */
    ulong start_tick;            /* when the process was created         */
    ulong ready_at;              /* tick it was put in the run queue     */
    long logbase;                /* its _v_bas_ad, and                   */
    struct vscreen *vs;          /* ... its workspace, see spr_vscreen() */
    short intos;                 /* it began in a TOS workspace: see video_repair() */
    struct vscreen *tosvs;       /* a program of a TOS workspace */
    ulong starting;              /* tick it was loaded, 0 once it has    */
                                 /* given back what it does not need     */
    short *evown;                /* SPR_SLEEP: its own flag              */
    short evexit;                /* a child has ended, tell SPR_SLEEP    */
    ulong semturn;               /* Psemaphore: place in the queue       */
    struct msgslot msg;          /* Pmsg: the wait, while a signal handler */
    short msg_active, msg_depth; /* runs (see msg_wait)                    */
    short msg_mode;
    long msg_mbox, *msg_buf;
    struct tframe *wtf;          /* frame watch (proc.c), debugging only */
    ulong wpc;
    ushort wsr, wfmt, wfn;
    short rommem;                /* what it allocates is the system's (VS_ROMMEM) */
    short lost;                  /* turn time owed, 1/192 tick (sched.c) */
    short away;                  /* on another processor, 1..., or 0 (smp.c) */
    short recall;                /* and shall come back                 */
    short hogs;                  /* ticks in supervisor mode: hog()      */
    short burns;                 /* ticks without a system call          */
    short span;                  /* between two of them, 1/192 ticks     */
    ulong out;                   /* when it left the kernel, the same    */
    ulong left;                  /* when it was switched out, the same   */
    ulong home;                  /* stays here until then, ticks         */
};

extern struct proc *curproc;
extern struct proc *proclist;

/* what spr_list(1, ...) gives for each process and each thread */
struct plist {
    short pid, tgid;             /* a thread has the process's number in tgid */
    short ppid;
    char  state, cpu;            /* 'R', 'S'...; 0, 1...: the processor it is on, -1: none */
    ulong user, sys;             /* 200 Hz ticks */
    ulong mem;                   /* bytes; 0 for the second thread and those after it */
    char  name[16];
    short nice;                  /* -20 to 20; both ends are special: see sched.c */
    short reserved[3];
};
long spr_list(short what, void *buf, short max);
extern struct proc *rootproc;    /* pid 0                               */
extern short cpu_level;          /* 0, 10, 20, 30, 40, 60               */
extern short fpu_present;
extern short mmu_present;
extern volatile ulong ticks;
extern short need_resched;
extern short kernel_preempt;     /* MINT.CNF PREEMPT_KERNEL             */
extern short slices_base;
extern short shown_boost;
#define SPRINT_VERSION 0x0100       /* 1.0 */
/* spr_setting() */
#define SET_VERSION 0
#define SET_SLICES  1       /* time slice, in 5 ms */
#define SET_BOOST   2       /* 0 - 2: programs of the workspace that is shown first */
#define SET_PREEMPT 3       /* 0, 1: PREEMPT_KERNEL */
#define SET_DEBUG   4       /* 0 - 3: DEBUG_LEVEL */
#define SET_CPUS    5       /* processors that are used, 1... */
#define SET_MAXCPUS 6       /* how many there are; cannot be changed */
#define SET_CPU     7       /* one processor, 2...: n: on, n | CPU_OFF: off.  Returns those that
                             * are on, bit 0 for the first, which always is */
#define CPU_OFF     0x100
#define SET_COUNT   8
#define THREAD_DETACHED 1   /* spr_thread(): nobody will ask for its end */
long  spr_setting(short which, short value);
extern long maxmem_default, oldmem;
extern ushort mint_version;
extern short debug_level;
extern short boot_drive;
extern struct basepage *kbase;   /* our own basepage                    */
extern char sig_tramp[];         /* user mode signal return stub        */

typedef char context_fpu_at_8[(offsetof(struct context, fpu) == 8) ? 1 : -1];
typedef char proc_syslo_at_344[(offsetof(struct proc, syslo) == 344) ? 1 : -1];
typedef char proc_systop_at_348[(offsetof(struct proc, systop) == 348) ? 1 : -1];
typedef char proc_sysbusy_at_352[(offsetof(struct proc, sysbusy) == 352) ? 1 : -1];
typedef char sysstack_size_is_4096[(SYSSTACK_SIZE == 4096) ? 1 : -1];

/* ---------- several processors: smp.c ---------- */

#define SMP_MOST 16
extern short smp_others, smp_use;
extern ulong cpu0_user, cpu0_sys;
void  smp_init(void);
short tick_gone(void);           /* sched.c */
short sched_waiting(void);
short smp_away(struct tframe *tf);
short smp_tick(struct tframe *tf);
void  smp_clock(void);
void  smp_recall(struct proc *p);
long  smp_set(short n, short on);
short smp_count(void);
void  smp_shared(struct mregion *r);
short smp_info(short i, ulong *user, ulong *sys, ulong *idle);

/* ---------- instruction cache ---------- */

/* Call after writing code to memory (loading, relocating, swapping):
 * the 68020 and up may still hold the old instructions.  Supervisor mode
 * only.  Opcode words, so the kernel still builds for the 68000. */
INLINE void icache_flush(void)
{
    if (cpu_level >= 40)
        __asm__ volatile (".word 0xf4f8" ::: "memory");   /* cpusha bc */
    else if (cpu_level >= 20)
        __asm__ volatile (
            ".word 0x4e7a,0x0002\n\t"           /* movec cacr,d0 */
            "or.w #0x0008,%%d0\n\t"             /* CI: clear instruction cache */
            ".word 0x4e7b,0x0002"               /* movec d0,cacr */
            ::: "d0", "cc", "memory");
}

/* ---------- spl / atomic ---------- */

INLINE ushort spl7(void)
{
    ushort sr;
    __asm__ volatile ("move.w %%sr,%0; or.w #0x0700,%%sr" : "=d"(sr) :: "memory");
    return sr;
}
INLINE void spl(ushort sr)
{
    __asm__ volatile ("move.w %0,%%sr" :: "d"(sr) : "memory");
}
INLINE ushort getsr(void)
{
    ushort sr;
    __asm__ volatile ("move.w %%sr,%0" : "=d"(sr));
    return sr;
}

/* ---------- function prototypes ---------- */

/* util.c */
void  kmemcpy(void *d, const void *s, ulong n);
void  kmemset(void *d, int c, ulong n);
long  kstrlen(const char *s);
void  kstrcpy(char *d, const char *s);
void  kstrncpy(char *d, const char *s, long n);
int   kstrcmp(const char *a, const char *b);
int   kstricmp(const char *a, const char *b);
int   kstrnicmp(const char *a, const char *b, long n);
char *kstrcat(char *d, const char *s);
char *kstrchr(const char *s, int c);
char *kstrrchr(const char *s, int c);
int   ktoupper(int c);
long  katol(const char *s);
char *kstrdup(const char *s);
void  ksprintf(char *buf, const char *fmt, ...);

/* kprintf.c */
void  kprintf(const char *fmt, ...);
void  kdebug(short lvl, const char *fmt, ...);
void  kputs(const char *s);
NORETURN void panic(const char *fmt, ...);

/* kmalloc.c */
void *kmalloc(ulong n);
void *kcalloc(ulong n);
void  kfree(void *p);
void  kmalloc_init(void);

/* mem.c */
void  mem_init(void);
struct mregion *mem_alloc(ulong len, short mode, short tt_flags);
void  mem_free_region(struct mregion *r);
long  mem_largest(short mode);
long  mem_limit(void);
long  mem_attach(struct proc *p, struct mregion *r);
long  mem_detach(struct proc *p, struct mregion *r);
void  mem_release_all(struct proc *p);
struct mregion *mem_find(struct proc *p, ulong addr, short *idx);
short mem_used(ulong addr);
short mem_inuse(ulong addr);
long mem_oldlimit(long prgflags);
long  m_malloc(long n);
long  m_xalloc(long n, short mode);
long  m_free(ulong addr);
long  m_shrink(ulong addr, long newlen);
long  m_addalt(ulong start, long len);
void mem_spareregs(void);
extern long sysconf_maxproc;
long  mem_fork_copy(struct proc *parent, struct proc *child);
void  mem_swap_in(struct proc *p);
long  mem_total_free(void);
long  mem_total(void);

/* lock.c */
void  klock(void);
void  kunlock(void);
short klock_release_all(void);
void  klock_reacquire(short depth);
short klock_held(void);

/* sched.c */
void  sched_init(void);
void  make_ready(struct proc *p);
void  schedule(void);
long  spr_thread(ulong entry, long arg, ulong stack, long size, long flags);
long  spr_thread_exit(long value);
long  spr_thread_join(short tid, long *value, long ms);
long  spr_thread_self(void);
long  spr_wait(long *addr, long expected, long ms);
long  spr_wakeup(long *addr, long n);
void  thread_gone(struct proc *p, long value);
long  sleep(void *chan, short state);
long  sleep_timeout(void *chan, long tmo_ticks);
void  wakeup(void *chan);
void  wakeup_val(void *chan, long val);
void  wakeup_proc(struct proc *p);
void  timer_tick(struct tframe *tf);
long  s_yield(void);
void  preempt_check(struct tframe *tf);
void  add_timeout(struct proc *p, long when);
extern void *select_chan;
void  select_wake(void *key);     /* NULL: every Fselect sleeper */
short pipe_selkeys(struct fdesc *f, void **keys);

/* switch.S */
void  switch_to(struct proc *from, struct proc *to);
void  fork_trampoline(void);
void  fpu_save(struct context *c);
void  fpu_restore(struct context *c);

/* proc.c */
void  proc_init(void);
struct proc *proc_new(void);
struct proc *pid2proc(short pid);
NORETURN void do_exit(struct proc *p, long code);
void  proc_free(struct proc *p);
void  proc_setup_frame(struct proc *p, struct tframe *tf);
void  frame_note(struct proc *p, struct tframe *tf, ushort fn);
void  frame_check(struct proc *skip, struct tframe *now);
void  frame_report(void);
void  msg_cancel(struct proc *p);
long  p_getpid(void); long p_getppid(void); long p_getpgrp(void);
long  p_setpgrp(short pid, short grp);
long  p_getuid(void); long p_getgid(void); long p_geteuid(void); long p_getegid(void);
long  p_setuid(short); long p_setgid(short);
long  p_nice(short); long p_renice(short pid, short d);
long  p_usrval(long); long p_domain(short); long p_umask(short);
long  p_wait3(short flag, long *rusage);
long  p_waitpid(short pid, short flag, long *rusage);
long  p_wait(void);
long  p_rusage(long *r);
long  p_setlimit(short lim, long val);
long  p_fork(void);
long  p_vfork(void);
long  p_term(short code);
long  p_term0(void);
long  p_termres(long keep, short code);
long  p_semaphore(short mode, long id, long timeout);
long  p_msg(short mode, long mbox, long *msg);
void  sem_release_all(struct proc *p);
long  s_ysconf(short n);
long  s_hutdown(long how);
short xfs_any(void);
long  s_alert(const char *msg);
short kalert(const char *msg);

/* exec.c */
short someone_starting(void);
short mem_free_kernel(ulong base, ulong len);
void reap_orphans(struct proc *self);
void pause_tick(void);
long  p_exec(short mode, const char *name, const char *cmd, const char *env);
struct basepage *create_basepage(struct proc *owner, const char *cmd,
                                 const char *env, long prgflags,
                                 struct mregion **tpareg, struct mregion **envreg);

/* signal.c */
void  kernel_exit(struct tframe *tf);
short sig_can_restart(struct proc *p);
long  sig_restart(struct proc *p);
long  p_kill(short pid, short sig);
long  p_signal(short sig, long handler);
long  p_sigblock(ulong mask);
long  p_sigsetmask(ulong mask);
long  p_sigpending(void);
long  p_sigaction(short sig, const struct sigaction_k *act, struct sigaction_k *oact);
long  p_sigreturn(void);
long  p_sigpause(ulong mask);
long  p_pause(void);
long  t_alarm(long secs);
void  post_sig(struct proc *p, short sig);
void  check_sigs(struct tframe *tf);
void  killgroup(short pgrp, short sig);
short sig_deliverable(struct proc *p);
void  exception_signal(short vec, struct tframe *tf);

/* file.c */
void  file_init(struct proc *p0);
long  fd_alloc(struct proc *p, short min);
struct fdesc *getfd(struct proc *p, short h);
long  setfd(struct proc *p, short h, struct fdesc *f);
struct fdesc *fdesc_new(struct devops *ops, short flags);
void  fdesc_put(struct fdesc *f, short pid);
void  fdesc_get(struct fdesc *f);
void  close_all_fds(struct proc *p, short cloexec_only);
void  copy_fds(struct proc *from, struct proc *to);
long  make_abs(const char *in, char *out);
long  f_open(const char *name, short mode);
long  f_create(const char *name, short attr);
long  f_close(short h);
long  f_read(short h, long n, char *buf);
long  f_write(short h, long n, const char *buf);
long  f_seek(long off, short h, short how);
long  f_dup(short h);
long  f_force(short h, short nh);
long  f_cntl(short h, long arg, short cmd);
long  f_instat(short h);
long  f_outstat(short h);
long  f_getchar(short h, short mode);
long  f_putchar(short h, long c, short mode);
long  f_select(ushort tmo, long *rf, long *wf, long *xf);
long  f_delete(const char *name);
long  f_rename(short z, const char *o, const char *n);
long  f_attrib(const char *name, short set, short attr);
long  f_datime(ushort *td, short h, short set);
long  f_sfirst(const char *spec, short attr);
long  f_snext(void);
long  f_setdta(char *dta);
long  f_getdta(void);
long  f_xattr(short flag, const char *name, struct xattr *x);
long  f_chmod(const char *name, short mode);
long  f_chown(const char *name, short uid, short gid);
long  f_lock(short h, short mode, long start, long len);
long  f_midipipe(short pid, short in, short out);
long  f_link(const char *o, const char *n);
long  d_create(const char *n); long d_delete(const char *n);
long  d_setdrv(short d); long d_getdrv(void);
long  d_setpath(const char *p); long d_getpath(char *buf, short d);
long  d_getcwd(char *buf, short d, short len);
long  d_free(long *buf, short d);
long  d_opendir(const char *name, short flag);
long  d_readdir(short len, long dirh, char *buf);
long  d_rewind(long dirh);
long  d_closedir(long dirh);
long  d_pathconf(const char *name, short n);
long  d_cntl(short cmd, const char *name, long arg);
long  d_lock(short mode, short drv);
long  tos_kopen(const char *abs, short mode);   /* kernel-internal open */
extern struct devops tos_ops;

/* pipe.c */
long  f_pipe(short *fds);
long  pipe_open_named(const char *name, short mode, short create, short attr);
extern struct devops pipe_ops;
short pipe_is(struct fdesc *f);
short pipe_is_tty(struct fdesc *f);
short pipe_readers(struct fdesc *f);
long  pipe_write_nb(struct fdesc *f, const char *buf, long n);

/* net.c: sockets */
void  net_tick(void);

/* audio.c: U:\DEV\AUDIO and the XBIOS sound calls */
short au_there(void);
void  au_tick(void);
long  au_dev_open(struct fdesc **out);
short au_xbios(short fn, ushort *args, long *r);
void  au_exit(struct proc *p);
long  net_dev_open(struct fdesc **out);
struct msg;
long  f_socket(long domain, long type, long proto);
long  f_socketpair(long domain, long type, long proto, long *fds);
long  f_accept(short h, void *addr, long *len);
long  f_connect(short h, void *addr, long len);
long  f_bind(short h, void *addr, long len);
long  f_listen(short h, long backlog);
long  f_recvmsg(short h, struct msg *m, long flags);
long  f_sendmsg(short h, struct msg *m, long flags);
long  f_recvfrom(short h, void *buf, long n, long flags, void *from, long *fromlen);
long  f_sendto(short h, const void *buf, long n, long flags, void *to, long tolen);
long  f_setsockopt(short h, long level, long name, long *val, long len);
long  f_getsockopt(short h, long level, long name, long *val, long *len);
long  f_getpeername(short h, void *addr, long *len);
long  f_getsockname(short h, void *addr, long *len);
long  f_shutdown(short h, long how);

/* xfs.c: loadable file systems and device drivers */
struct dev_descr;
void  xfs_load_all(const char *dir);
short xfs_drive(short drv);
short xfs_busy(const char *abs);
void  xfs_second(void);
long  xfs_open(const char *abs, short mode, short create, short attr, struct fdesc **out);
long  xfs_delete(const char *abs);
long  xfs_rename(const char *a, const char *b);
long  xfs_mkdir(const char *abs);
long  xfs_rmdir(const char *abs);
long  xfs_xattr(const char *abs, short follow, struct xattr *x);
long  xfs_isdir(const char *abs);
long  xfs_attrib(const char *abs, short set, short attr);
long  xfs_chmod(const char *abs, short mode);
long  xfs_chown(const char *abs, short uid, short gid);
long  xfs_link(const char *a, const char *b);
long  xfs_symlink(const char *to, const char *abs);
long  xfs_readlink(const char *abs, char *buf, short len);
long  xfs_dfree(short drv, long *buf);
long  xfs_pathconf(const char *abs, short n);
long  xfs_fscntl(const char *abs, short cmd, long arg);
long  xfs_opendir(const char *abs, short flag, long *handle);
short xfs_is_dirh(long handle);
long  xfs_readdir(long handle, short len, char *buf);
long  xfs_rewinddir(long handle);
long  xfs_closedir(long handle);
long  xfs_sfirst(const char *abs, short attr, uchar *dta);
short xfs_is_dta(const uchar *dta);
long  xfs_snext(uchar *dta);
void  xfs_proc_gone(struct proc *p);
long  xfs_dev_install(const char *path, struct dev_descr *d);
short xfs_dev_name_at(short i, char *name);
long  xfs_dev_open(const char *name, short mode, struct fdesc **out);
extern char cnf_dir[];
long  f_symlink(const char *to, const char *name);
long  f_readlink(short len, char *buf, const char *name);

/* shm.c */
struct shm;
long  shm_open(const char *name, short mode, short create, struct fdesc **out);
long  shm_delete(const char *name);
long  shm_stat(const char *name, struct xattr *x);
short shm_name_at(short i, char *name, long *size);
/* U: links and drive aliases (file.c) */
long  make_abs_nf(const char *in, char *out);
long  ulink_make(const char *target, const char *uname);
long  drive_alias(short drv, const char *path);

/* procfs.c */
short procfs_entry(short *cursor, char *name, uchar *attr, long *size);
struct proc *procfs_lookup(const char *name);
void  procfs_xattr(struct proc *p, struct xattr *x);
struct fdesc *procfs_open(struct proc *p, short mode);
void  procfs_tick(void);

/* kernfs.c */
long  kernfs_xattr(const char *rest, struct xattr *x);
short kernfs_isdir(const char *rest);
short kernfs_entry(short pid, short *ip, char *name, uchar *attr, long *size);
long  kernfs_open(const char *rest, short mode, struct fdesc **out);

/* con.c */
void  con_init(void);
struct fdesc *con_fdesc(short dev);
long  con_write(short dev, const char *buf, long n);
long  con_read(short dev, char *buf, long n, short cooked);
long  con_instat(short dev);
long  con_outstat(short dev);
long  con_getc(short dev);
void  con_putc(short dev, short c);
long  con_capture(short h);
void  con_checkkeys(void);
short con_keyevent(short shift);
void  con_nokeys(void (*raw)(void));
long  spr_sleep(short *own, volatile short *shared, short keys, long ms);
long  spr_wake(short *own);
/* sched.c: workspaces.  The AES has the same structures (aes/gemws.c) */
struct vrange {                 /* words that depend on the resolution */
    ushort *addr;
    short words;                /* 1 and up */
};
struct vtable {
    short n;
    ulong *devtab;              /* the largest x and y for the mouse */
    uchar *curflag;             /* not 0: the VBL has to draw the pointer */
    struct vrange r[1];
};
struct vscreen {
    long base;                  /* (first: entry.S) the screen */
    ulong devtab;               /* (second) its value at vtable->devtab */
    ushort *save;               /* the words, while another one is loaded */
    short rez;                  /* for Getrez() */
    short mode;                 /* for VsetMode(-1) */
    void *pal;                  /* the colour registers, while it is not shown */
    short tos;                  /* one old program has it for itself: tos_show() */
    short hwrez;                /* what that program has set, while it is not */
    long phys;                  /* shown: resolution and screen (0: not yet) */
    struct machine *mach;       /* ... and everything else */
};
extern short vs_tosfront;       /* vs_front->tos */
extern ushort vs_hotkey;        /* a key for the AES, from such a workspace */
void  tos_show(struct vscreen *from, struct vscreen *to);
void  tos_forget(struct vscreen *v);
void  tos_exit(struct proc *p);
ulong *vecs_get(void);
void  vecs_repair(struct proc *p);
void  tos_freeze(void);
short tos_own(struct tframe *tf);
short hog(struct tframe *tf);
void  tos_hotkey(void);
void  tos_ikbd(uchar c);
long  spr_joystick(void);

/* clock.c */
void  clock_init(void);
long  clock_setdate(ushort d);
long  clock_settime(ushort t);
short clock_xbios(short fn, ushort *args, long *r);
enum { VS_TABLE, VS_USE, VS_FRONT, VS_FORGET, VS_NOW, VS_ROMMEM, VS_KEY, VS_VEX, VS_TAKE, VS_GIVE,
       VS_DIRTY };
extern ulong **vs_vex;           /* where the VDI has four vectors, see VS_VEX */
extern struct vscreen *vs_now, *vs_front;
long  spr_vscreen(short op, void *arg);
struct vscreen *vs_vbl_in(void);
void  vs_vbl_out(struct vscreen *v);
long  spr_resched(void);
extern short screens;           /* each process has its own _v_bas_ad     */
#define V_BAS_AD (*(volatile long *)0x44e)
void  spr_exited(struct proc *parent);
extern struct devops con_ops;
extern short con_pgrp;

/* dos.c / bios.c */
long  dos_dispatch(struct tframe *tf, ushort *args);
long  bios_dispatch(struct tframe *tf, ushort *args);
long  xbios_dispatch(struct tframe *tf, ushort *args);

/* rom.S - call the original ROM handlers with a fake exception frame */
long  rom_trapcall(long (*h)(void), ushort *args, long nwords);
extern long (*old_trap1)(void), (*old_trap13)(void), (*old_trap14)(void);
extern long (*old_timerc)(void);
extern void (*old_vbl)(void), (*old_ikbd)(void);
void vbl_entry(void);
void ikbd_entry(void);
void own_ikbd_entry(void);
void  tos_keybyte(void);
extern long (*old_exc[12])(void);

/* rom.c - typed wrappers.  fmt is a string of 'w' (word) and 'l'
 * (long), one letter per argument including the function number,
 * e.g. rom_dos("wlw", 0x3d, name, mode) for Fopen. */
long  rom_dos(const char *fmt, ...);
long  rom_bios(const char *fmt, ...);
long  rom_xbios(const char *fmt, ...);
long  rom_pass(short trapno, ushort *args);   /* forward a user call */
void  rom_enter(void);
void  rom_leave(void);
extern volatile short rom_depth;
extern short kernel_ready;
extern short super_req;
extern ulong super_sp;

/* cnf.c */
void  read_config(void);
extern char *init_prog, *gem_prog;

/* cookie.c */
void  cookie_init(void);
long  cookie_get(ulong id, ulong *val);
void  cookie_set(ulong id, ulong val);

/* mmu.c */
void  mmu_init(void);
void  mmu_note_region(struct mregion *r);

/* main.c */
extern long sysconf_maxproc;

/* useful */
#define CHECK_USER_PTR(p) ((p) != NULL)
#define TICKS2MS(t) ((t) * (1000 / HZ))
#define MS2TICKS(m) (((m) + (1000 / HZ) - 1) / (1000 / HZ))

/* operating system header (TOS) */
struct osheader {
    ushort os_entry;
    ushort os_version;
    void  *reseth;
    struct osheader *os_beg;
    void  *os_end;
    long   os_rsv1;
    void  *os_magic;
    long   os_date;
    ushort os_conf;
    ushort os_dosdate;
    struct basepage **p_root;   /* TOS 1.02+ */
    void  *pkbshift;
    struct basepage **p_run;
    void  *p_rsv2;
};
extern struct osheader *sysbase;
extern struct basepage **p_run;

#endif

