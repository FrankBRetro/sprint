/*
 * sfx.c - a package that unpacks itself.  That of the system goes into a folder, starts the installer there
 * and can be deleted then; the others go straight into the folder of a SpriNT that is there already, and their
 * programs into the desktop's EMUDESK.INF.  tools/mkdist.py puts a zip behind this program; each entry has a
 * checksum of ours that a 68000 works out quickly (a CRC would take minutes).
 *
 * SpriNT. Copyright (C) 2026 Francis C Bullen - GNU GPL v2 or later, see COPYING
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>
#include <osbind.h>
#include <gem.h>

enum { IN = 32768, OUT = 98304L, WINDOW = 32768, FAST = 9 };

typedef struct
{
	uint16_t fast[1 << FAST];       /* symbol << 4 | length; 0: the code is longer */
	uint16_t count[16];
	uint16_t symbol[288];
} HUFF;

typedef struct
{
	uint8_t *e;                     /* in the directory of the zip */
	long packed, size, at;
	uint32_t a, b;
	short method;
} ENTRY;

/* mkdist.py writes over this: file|folder (none: an extra)|title| */
static char conf[160] = "@SFX@SPRINT.PRG|SPRINT|SpriNT|";
static char *self, *folder, *title;

static short zip, out;
static uint8_t *ibuf, *ip, *ilimit, *iend;
static long ileft;
static uint8_t *obuf, *op, *owrite, *olimit;
static uint32_t suma, sumb;
static long written, all, shown;
static short broken;                    /* 1: the disk is full; 2: the package is damaged */
static char target[128], what[35];

/* ---- the display ---- */

enum { D_BOX, D_TITLE, D_NAME, D_FRAME, D_BAR, D_HINT };
static OBJECT dia[] =
{
	{ -1, 1, 5, G_BOX, OF_NONE, OS_OUTLINED, { 0x00021100L }, 0, 0, 38, 8 },
	{ 2, -1, -1, G_STRING, OF_NONE, OS_NORMAL, { 0 }, 2, 1, 34, 1 },
	{ 3, -1, -1, G_STRING, OF_NONE, OS_NORMAL, { 0 }, 2, 3, 34, 1 },
	{ 5, 4, 4, G_BOX, OF_NONE, OS_NORMAL, { 0x00ff1100L }, 2, 4, 34, 1 },
	{ 3, -1, -1, G_BOX, OF_NONE, OS_NORMAL, { 0x00001171L }, 0, 0, 0, 1 },
	{ 0, -1, -1, G_STRING, OF_LASTOB, OS_NORMAL, { 0 }, 2, 6, 34, 1 }
};
static short win = -1, stop;            /* stop: Esc, the close box, or the system ends */

/* an ordinary window: other programs, and the menus, can be used meanwhile */
static void redraw(short from, short gx, short gy, short gw, short gh)
{
	GRECT r, all = { gx, gy, gw, gh };

	if (win < 0)
		return;
	wind_update(BEG_UPDATE);
	graf_mouse(M_OFF, NULL);
	wind_get(win, WF_FIRSTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
	while (r.g_w && r.g_h)
	{
		if (rc_intersect(&all, &r))
			objc_draw(dia, from, 8, r.g_x, r.g_y, r.g_w, r.g_h);
		wind_get(win, WF_NEXTXYWH, &r.g_x, &r.g_y, &r.g_w, &r.g_h);
	}
	graf_mouse(M_ON, NULL);
	wind_update(END_UPDATE);
}

static void redraw_object(short i)
{
	short x, y;

	objc_offset(dia, i, &x, &y);
	redraw(D_BOX, x, y, dia[i].ob_width, dia[i].ob_height);
}

static void show(void)
{
	static const short kind = NAME | MOVER | CLOSER;
	short i, x, y, w, h, d;

	dia[D_TITLE].ob_spec.free_string = title;
	dia[D_NAME].ob_spec.free_string = what;
	dia[D_HINT].ob_spec.free_string = "Esc: stop";
	for (i = 0; i < 6; i++)
		rsrc_obfix(dia, i);
	dia[D_BOX].ob_state = OS_NORMAL;
	form_center(dia, &d, &d, &d, &d);
	wind_calc(WC_BORDER, kind, dia[D_BOX].ob_x, dia[D_BOX].ob_y, dia[D_BOX].ob_width, dia[D_BOX].ob_height, &x, &y, &w, &h);
	win = wind_create(kind, x, y, w, h);
	if (win < 0)                            /* then without one */
		return;
	wind_set_str(win, WF_NAME, title);
	wind_open(win, x, y, w, h);
}

static void hide(void)
{
	if (win < 0)
		return;
	wind_close(win);
	wind_delete(win);
	win = -1;
}

/* what has happened meanwhile, without waiting */
static void events(void)
{
	short msg[8], d, key, ev, x, y, w, h;

	do
	{
		ev = evnt_multi(MU_KEYBD | MU_MESAG | MU_TIMER, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, msg, 0, &d, &d, &d, &d, &key, &d);
		if ((ev & MU_KEYBD) && (key & 0xff) == 27)
			stop = 1;
		if (!(ev & MU_MESAG))
			continue;
		if (msg[0] == AP_TERM)
			stop = 1;
		else if (msg[3] != win)
			continue;
		else if (msg[0] == WM_REDRAW)
			redraw(D_BOX, msg[4], msg[5], msg[6], msg[7]);
		else if (msg[0] == WM_TOPPED)
			wind_set(win, WF_TOP, 0, 0, 0, 0);
		else if (msg[0] == WM_CLOSED)
			stop = 1;
		else if (msg[0] == WM_MOVED)
		{
			wind_set(win, WF_CURRXYWH, msg[4], msg[5], msg[6], msg[7]);
			wind_get(win, WF_WORKXYWH, &x, &y, &w, &h);
			dia[D_BOX].ob_x = x;
			dia[D_BOX].ob_y = y;
		}
	}
	while (ev & (MU_KEYBD | MU_MESAG));
}

static void progress(void)
{
	short w = (short)((written >> 8) * dia[D_FRAME].ob_width / ((all >> 8) + 1));

	events();
	if (w - dia[D_BAR].ob_width < 2)
		return;
	dia[D_BAR].ob_width = w;
	redraw_object(D_BAR);
}

/* the name of the file that comes next.  FALSE: stop */
static short next_name(const char *name)
{
	short n = (short)strlen(name);

	memset(what, ' ', sizeof(what) - 1);
	memcpy(what, n > 34 ? name + n - 34 : name, n > 34 ? 34 : n);
	redraw_object(D_NAME);
	events();
	return !stop;
}

/* ---- in and out ---- */

static uint16_t le16(const uint8_t *p)
{
	return p[0] | (uint16_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
	return le16(p) | (uint32_t)le16(p + 2) << 16;
}

static void more(void)
{
	long keep = iend - ip, n = ileft < IN ? ileft : IN;

	if (keep < 0)
		keep = 0;
	memmove(ibuf, ip, keep);
	ip = ibuf;
	if (n && Fread(zip, n, ibuf + keep) != n)
	{
		broken = 2;
		n = 0;
	}
	ileft -= n;
	iend = ibuf + keep + n;
	ilimit = iend - 16;
	if (!ileft)                             /* what is behind the end counts as zeros */
	{
		memset(iend, 0, 64);
		ilimit = iend + 32;
	}
}

static void sum(const uint8_t *p, long n)
{
	const uint32_t *l = (const uint32_t *)p;
	uint32_t a = suma, b = sumb;

	for (n >>= 2; n > 0; n--)
	{
		a += *l++;
		b += a;
	}
	suma = a;
	sumb = b;
}

static void give(uint8_t *p, long n)
{
	if (n > 0 && !broken && Fwrite(out, n, p) != n)
		broken = 1;
	written += n;
	if (written - shown > 40000)
	{
		shown = written;
		progress();
	}
}

/* whole longs are written; last: all of it */
static void flush(short last)
{
	long n = op - owrite;
	uint8_t *from;

	if (last)
	{
		memset(op, 0, 4);
		sum(owrite, n + 3);
		give(owrite, n);
		return;
	}
	n &= ~3L;
	sum(owrite, n);
	give(owrite, n);
	owrite += n;
	from = obuf + ((op - obuf - WINDOW) & ~3L);
	n = op - from;
	memcpy(obuf, from, n);
	op = obuf + n;
	owrite -= from - obuf;
}

/* ---- inflate ---- */

static short build(HUFF *h, const uint8_t *length, short n)
{
	uint16_t offs[16], code[16], i, l, c, r;

	memset(h->fast, 0, sizeof(h->fast));
	memset(h->count, 0, sizeof(h->count));
	for (i = 0; i < n; i++)
		h->count[length[i]]++;
	h->count[0] = 0;
	offs[1] = code[1] = 0;
	for (l = 1; l < 15; l++)
	{
		offs[l + 1] = offs[l] + h->count[l];
		code[l + 1] = (code[l] + h->count[l]) << 1;
	}
	if ((uint32_t)code[15] + h->count[15] > 32768UL)
		return 0;
	for (i = 0; i < n; i++)
	{
		l = length[i];
		if (!l)
			continue;
		h->symbol[offs[l]++] = i;
		c = code[l]++;
		if (l > FAST)
			continue;
		for (r = 0, offs[0] = 0; offs[0] < l; offs[0]++, c >>= 1)
			r = r << 1 | (c & 1);
		for (c = i << 4 | l; r < (1 << FAST); r += 1 << l)
			h->fast[r] = c;
	}
	return 1;
}

#define FILL    if (bits < 16) { hold |= (uint32_t)(uint16_t)(in[0] | (uint16_t)in[1] << 8) << bits; in += 2; bits += 16; }
#define DROP(n) hold >>= (n), bits -= (n)

/* a code that is longer than FAST: bit by bit.  Returns symbol << 4 | length, or 0 */
static uint16_t slow(const HUFF *h, uint32_t hold)
{
	long code = 0, first = 0, index = 0;
	short l;

	for (l = 1; l < 16; l++, hold >>= 1)
	{
		code |= hold & 1;
		if (code - h->count[l] < first)
			return h->symbol[index + (code - first)] << 4 | l;
		index += h->count[l];
		first = (first + h->count[l]) << 1;
		code <<= 1;
	}
	return 0;
}

static const uint16_t lbase[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t lmore[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t dbase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t dmore[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
static HUFF lit, dist;

static short inflate(void)
{
	static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	static uint8_t length[320];
	uint32_t hold = 0;
	uint8_t *in = ip, *o = op;
	short bits = 0, last, type, i, n, nlen, ndist, ncode;
	uint16_t e, d, c;

	do
	{
		if (in >= ilimit)
		{
			ip = in; more(); in = ip;
		}
		FILL
		last = hold & 1;
		type = hold >> 1 & 3;
		DROP(3);
		if (type == 0)
		{
			long len;

			DROP(bits & 7);
			in -= bits >> 3;                /* those that are not used go back */
			hold = 0;
			bits = 0;
			len = le16(in);
			in += 4;
			while (len--)
			{
				if (in >= ilimit)
				{
					ip = in; more(); in = ip;
				}
				*o++ = *in++;
				if (o >= olimit)
				{
					op = o; flush(0); o = op;
				}
			}
			continue;
		}
		if (type == 3 || broken)
			return 0;
		if (type == 1)
		{
			for (i = 0; i < 288; i++)
				length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			memset(length + 288, 5, 30);
			nlen = 288;
			ndist = 30;
		}
		else
		{
			FILL
			nlen = (hold & 31) + 257;
			ndist = (hold >> 5 & 31) + 1;
			ncode = (hold >> 10 & 15) + 4;
			DROP(14);
			memset(length, 0, 19);
			for (i = 0; i < ncode; i++)
			{
				FILL
				length[order[i]] = hold & 7;
				DROP(3);
			}
			if (nlen > 286 || ndist > 30 || !build(&lit, length, 19))
				return 0;
			for (i = 0; i < nlen + ndist; )
			{
				uint8_t v = 0;

				if (in >= ilimit)
				{
					ip = in; more(); in = ip;
				}
				FILL
				e = lit.fast[hold & ((1 << FAST) - 1)];
				if (!e)
					return 0;
				DROP(e & 15);
				e >>= 4;
				if (e < 16)
				{
					length[i++] = (uint8_t)e;
					continue;
				}
				FILL
				if (e == 16)
				{
					if (!i)
						return 0;
					v = length[i - 1];
					n = 3 + (hold & 3);
					DROP(2);
				}
				else if (e == 17)
				{
					n = 3 + (hold & 7);
					DROP(3);
				}
				else
				{
					n = 11 + (hold & 127);
					DROP(7);
				}
				if (i + n > nlen + ndist)
					return 0;
				while (n--)
					length[i++] = v;
			}
		}
		if (!build(&lit, length, nlen) || !build(&dist, length + nlen, ndist))
			return 0;
		for (;;)
		{
			if (in >= ilimit)
			{
				ip = in; more(); in = ip;
			}
			if (o >= olimit)
			{
				op = o; flush(0); o = op;
				if (broken)
					return 0;
			}
			FILL
			e = lit.fast[(uint16_t)hold & ((1 << FAST) - 1)];
			if (!e && !(e = slow(&lit, hold)))
				return 0;
			DROP(e & 15);
			e >>= 4;
			if (e < 256)
			{
				*o++ = (uint8_t)e;
				continue;
			}
			if (e == 256)
				break;
			e -= 257;
			if (e > 28)
				return 0;
			FILL
			c = lbase[e] + ((uint16_t)hold & ((1 << lmore[e]) - 1));
			DROP(lmore[e]);
			FILL
			d = dist.fast[(uint16_t)hold & ((1 << FAST) - 1)];
			if (!d && !(d = slow(&dist, hold)))
				return 0;
			DROP(d & 15);
			d >>= 4;
			if (d > 29)
				return 0;
			FILL
			{
				long back = dbase[d] + (long)((uint16_t)hold & ((1 << dmore[d]) - 1));
				const uint8_t *s = o - back;

				DROP(dmore[d]);
				if (s < obuf)
					return 0;
				for (c--; ; )
				{
					*o++ = *s++;
					if (!c--)
						break;
				}
			}
		}
	} while (!last);
	op = o;
	flush(1);
	return 1;
}

static short copy(long n)
{
	while (n > 0 && !broken)
	{
		long k = n < 65536L ? n : 65536L;

		if (Fread(zip, k, obuf) != k)
			return 0;
		memset(obuf + k, 0, 4);
		sum(obuf, k + 3);
		give(obuf, k);
		n -= k;
	}
	return 1;
}

/* ---- the package ---- */

/* "PK", n, n + 1.  (Written out here, whoever adds the zip would take this program for one) */
static short mark(const uint8_t *p, short n)
{
	return p[0] == 'P' && p[1] == 'K' && p[2] == n && p[3] == n + 1;
}

static uint8_t *directory;
static ENTRY *list;
static short entries;

static short open_zip(const char *name)
{
	uint8_t end[22], *p;
	long size, at, len;
	short i;

	zip = (short)Fopen(name, 0);
	if (zip < 0)
		return 0;
	size = Fseek(0, zip, 2);
	(void)Fseek(size - 22, zip, 0);
	if (Fread(zip, 22, end) != 22 || !mark(end, 5))
		return 0;
	entries = le16(end + 10);
	len = le32(end + 12);
	at = le32(end + 16);
	directory = malloc(len);
	list = malloc(entries * sizeof(ENTRY));
	if (!directory || !list || Fseek(at, zip, 0) != at || Fread(zip, len, directory) != len)
		return 0;
	for (i = 0, p = directory; i < entries; i++)
	{
		ENTRY *e = &list[i];
		short n = le16(p + 28), x = le16(p + 30);
		uint8_t *q = p + 46 + n;

		if (!mark(p, 1))
			return 0;
		e->e = p + 46;
		e->method = le16(p + 10);
		e->packed = le32(p + 20);
		e->size = le32(p + 24);
		e->at = le32(p + 42);
		if (x == 12)                    /* "SP", 8, a, b */
		{
			e->a = le32(q + 4);
			e->b = le32(q + 8);
		}
		all += e->size;
		p = q + x + le16(p + 32);
	}
	for (i = 0; i < entries; i++)
	{
		p = list[i].e - 46;
		list[i].e[le16(p + 28)] = 0;    /* (over the "S" of the checksum, which is read already) */
	}
	return 1;
}

static short exists(const char *path)
{
	return Fattrib(path, 0, 0) >= 0;
}

/* the folders on the way to it */
static void folders(char *path)
{
	char *s;

	for (s = path + 3; *s; s++)
		if (*s == '\\')
		{
			*s = 0;
			if (!exists(path))
				Dcreate(path);
			*s = '\\';
		}
}

/* ---- an extra: its scripts and settings, and the list of programs ---- */

static char *load(const char *path, long *size)
{
	long h = Fopen(path, 0), n;
	char *t = NULL;

	if (h < 0)
		return NULL;
	n = Fseek(0, (short)h, 2);
	(void)Fseek(0, (short)h, 0);
	if (n >= 0 && (t = malloc(n + 1)) != NULL)
	{
		*size = Fread((short)h, n, t);
		t[*size < 0 ? 0 : *size] = 0;
	}
	Fclose((short)h);
	return t;
}

static short save(const char *path, const char *t, long n)
{
	long h = Fcreate(path, 0), k;

	if (h < 0)
		return 0;
	k = Fwrite((short)h, n, t);
	Fclose((short)h);
	return k == n;
}

static short like(const char *a, const char *b, short n)
{
	while (n-- > 0)
		if (toupper((unsigned char)*a++) != toupper((unsigned char)*b++))
			return 0;
	return 1;
}

static short ends(const char *s, const char *with)
{
	short n = (short)strlen(s), k = (short)strlen(with);

	return n >= k && like(s + n - k, with, k);
}

/* They are written for a SpriNT in the root of C:, so "C:" in front of one of our folders becomes the one that it is in */
static short relocate(const char *path)
{
	static const char *const ours[] = { "APPS", "SPRINT", "GEM", "HOME", "STREX", "DEMOS", "PRINTS", "GEMSYS", "DRIVERS", "IMAGES", "LAUNCH.ACC", NULL };
	long n, i, k, root = strlen(target) - 1;
	char *t, *u, *q;
	short j, l, ok = 1;

	if (!strcmp(target, "C:\\") || !(t = load(path, &n)))
		return 1;
	for (i = k = 0; i < n; i++)
		k += t[i] == ':';
	u = malloc(n + k * root + 1);
	if (!u)
	{
		free(t);
		return 0;
	}
	for (i = 0, q = u; i < n; )
	{
		if (toupper((unsigned char)t[i]) == 'C' && t[i + 1] == ':' && t[i + 2] == '\\' && (!i || !isalnum((unsigned char)t[i - 1])))
		{
			for (j = 0; ours[j]; j++)
			{
				l = (short)strlen(ours[j]);
				if (like(t + i + 3, ours[j], l) && !isalnum((unsigned char)t[i + 3 + l]))
					break;
			}
			if (ours[j])
			{
				memcpy(q, target, root);
				q += root;
				i += 2;
				continue;
			}
		}
		*q++ = t[i++];
	}
	if (q - u != n || memcmp(u, t, n))
		ok = save(path, u, q - u);
	free(u);
	free(t);
	return ok;
}

/* is there a line with this in it (from '\\' or '*' on to the '@')? */
static short has(const char *t, const char *what, short n)
{
	for ( ; *t; t++)
		if (like(t, what, n))
			return 1;
	return 0;
}

/* EMUDESK.ADD: lines for the desktop's list of programs.  What is there already stays */
static short programs(void)
{
	char inf[160], add[160], *t, *a, *u, *at, *line, *end, *q, *p;
	long n, m = 0;
	short ok = 1;

	sprintf(add, "%sEMUDESK.ADD", target);
	sprintf(inf, "%sEMUDESK.INF", target);
	a = load(add, &m);
	if (!a)
		return 1;
	t = load(inf, &n);
	u = t ? malloc(n + m + 4) : NULL;
	if (u)
	{
		/* behind the last program of the list */
		for (at = line = t; *line; line = end)
		{
			for (end = line; *end && *end != '\n'; end++)
				;
			if (*end)
				end++;
			if (line[0] == '#' && strchr("GPF", line[1]) && line[2] == ' ' && line[3] == '0' && line[4] == '4')
				at = end;
		}
		if (at == t)
			at = t + n;
		memcpy(u, t, at - t);
		q = u + (at - t);
		for (line = a; *line; line = end)
		{
			for (end = line; *end && *end != '\n'; end++)
				;
			if (*end)
				end++;
			/* "#G 04 06 C:\\APPS\\X\\X.PRG@ *.EXT@ ...": a kind of document that has a program, or a program that is there */
			p = strchr(line, '@');
			if (!p || p >= end)
				continue;
			if (p[2] == '*' ? has(t, p + 2, (short)(strchr(p + 1, '@') - p - 1)) : has(t, line + 9, (short)(p + 1 - line - 9)))
				continue;
			memcpy(q, line, end - line);
			q += end - line;
		}
		memcpy(q, at, t + n - at);
		q += t + n - at;
		ok = save(inf, u, q - u);
	}
	else
		ok = 0;
	free(u);
	free(t);
	free(a);
	Fdelete(add);
	return ok;
}

static short unpack(void)
{
	char path[256];
	uint8_t local[30];
	short i, ok = 1;

	for (i = 0; i < entries && ok; i++)
	{
		ENTRY *e = &list[i];
		uint8_t *c = e->e - 46;
		uint16_t when[2];
		char *s;
		long h;

		strcpy(path, target);
		strcat(path, (char *)e->e);
		for (s = path; *s; s++)
			if (*s == '/')
				*s = '\\';
		folders(path);
		if (s[-1] == '\\')
			continue;
		if (!next_name((char *)e->e))
			return -1;
		if (!*folder && (ends(path, ".INF") || ends(path, ".CNF")) && exists(path))
		{
			written += e->size;             /* somebody's settings */
			continue;
		}
		(void)Fseek(e->at, zip, 0);
		if (Fread(zip, 30, local) != 30 || !mark(local, 3))
			return 0;
		(void)Fseek((long)le16(local + 26) + le16(local + 28), zip, 1);
		h = Fcreate(path, 0);
		if (h < 0)
		{
			broken = 1;
			return 0;
		}
		out = (short)h;
		suma = sumb = 0;
		op = owrite = obuf;
		ip = iend = ilimit = ibuf;
		ileft = e->packed;
		ok = e->method == 8 ? inflate() : copy(e->size);
		when[0] = le16(c + 12);
		when[1] = le16(c + 14);
		Fdatime(when, out, 1);
		if (Fclose(out) < 0)
			broken = 1;
		if (broken || suma != e->a || sumb != e->b)
			ok = 0;
		if (!ok)
			Fdelete(path);
		else if (!*folder && (ends(path, ".REX") || ends(path, ".INF") || ends(path, ".CNF") || ends(path, ".ADD")))
			ok = relocate(path);
	}
	return ok;
}

/* so much is needed there, in kilobytes, and is there */
static short room(void)
{
	_DISKINFO f;
	long need = 0, cluster;
	short i;

	if (Dfree(&f, (target[0] & 0xdf) - 'A' + 1) < 0)
		return 0;
	cluster = f.b_clsiz * f.b_secsiz;
	if (cluster <= 0)
		return 1;
	for (i = 0; i < entries; i++)
		need += (list[i].size + cluster - 1) / cluster + 1;
	return f.b_free >= need;
}

/* where SpriNT is: AUTO\\SPRBOOT.INF says it, or it is the only system */
static short installed(char *path)
{
	long map = Drvmap(), n;
	char name[24], *t;
	short i;

	for (i = 2; i < 26; i++)
	{
		if (!(map & (1L << i)) || i == 20)
			continue;
		sprintf(name, "%c:\\AUTO\\SPRBOOT.INF", 'A' + i);
		t = load(name, &n);
		if (t && n > 2 && t[1] == ':')
		{
			for (n = 0; t[n] > ' ' && n < 100; n++)
				path[n] = t[n];
			path[n] = 0;
			free(t);
			strcat(path, "\\");
			return 1;
		}
		free(t);
	}
	strcpy(path, "C:\\");
	return 0;
}

/* a folder that somebody chooses; an extra: any file in it will do */
static void choose(void)
{
	char path[128], file[16], *s;
	short b;

	strcpy(path, target);
	s = strrchr(path, '\\');
	if (*folder && s > path + 2)            /* it is not there yet */
	{
		*s = 0;
		s = strrchr(path, '\\');
	}
	strcpy(s + 1, "*.*");
	strcpy(file, *folder ? folder : "EMUDESK.PRG");
	if (!fsel_input(path, file, &b) || !b)
		return;
	s = strrchr(path, '\\');
	if (!s || path[1] != ':')
		return;
	s[1] = 0;
	strcpy(target, path);
	if (*folder && file[0])
	{
		strcat(target, file);
		strcat(target, "\\");
	}
}

static short where(void)
{
	char text[240];
	short b;

	if (*folder)
	{
		target[0] = (char)('A' + Dgetdrv());
		if (target[0] < 'C')
			target[0] = 'C';
		sprintf(target + 1, ":\\%s\\", folder);
	}
	else
		installed(target);
	for (;;)
	{
		if (*folder)
			sprintf(text, "[1][%.30s|is unpacked into this folder,|then the installer starts:|%.28s][ OK |Other|Cancel]", title, target);
		else
			sprintf(text, "[1][%.30s|goes into the folder|of SpriNT:|%.28s][ OK |Other|Cancel]", title, target);
		b = form_alert(1, text);
		if (b == 3)
			return 0;
		if (b == 2)
		{
			choose();
			continue;
		}
		if (!*folder)
		{
			sprintf(text, "%sEMUDESK.PRG", target);
			if (!exists(text))
			{
				form_alert(1, "[1][SpriNT is not in that folder.|Please install it first, or|choose its folder.][ OK ]");
				continue;
			}
		}
		if (room())
			return 1;
		sprintf(text, "[1][There is not enough room|on that drive: %ld KB|are needed.][ OK ]", all / 1024 + entries * 2L);
		form_alert(1, text);
	}
}

/* what was unpacked is not needed any more, if SpriNT is somewhere else now */
static void clean(void)
{
	char path[256], *s;
	short i;

	installed(path);
	i = (short)strlen(path);
	if (i == (short)strlen(target) && like(path, target, i))
		return;
	if (form_alert(1, "[2][The unpacked package is not|needed any more. Delete it?][Delete|Keep]") != 1)
		return;
	graf_mouse(BUSYBEE, NULL);
	for (i = entries - 1; i >= 0; i--)
	{
		strcpy(path, target);
		strcat(path, (char *)list[i].e);
		for (s = path; *s; s++)
			if (*s == '/')
				*s = '\\';
		if (s[-1] != '\\')
			Fdelete(path);
		/* and its folder, and the one above, as soon as they are empty */
		while ((s = strrchr(path, '\\')) != NULL && s > path + 2)
		{
			*s = 0;
			if (strlen(path) < strlen(target) - 1 || Ddelete(path) < 0)
				break;
		}
	}
	graf_mouse(ARROW, NULL);
}

int main(void)
{
	static char path[128];
	char *s;
	short ok = 0, done = 0;

	self = conf + 5;                        /* behind "@SFX@" */
	for (s = self; *s != '|'; s++)
		;
	*s++ = 0;
	folder = s;
	while (*s != '|')
		s++;
	*s++ = 0;
	title = s;
	while (*s != '|')
		s++;
	*s = 0;
	if (appl_init() < 0)
		return 1;
	graf_mouse(ARROW, NULL);
	ibuf = malloc(2L * IN + 128);
	obuf = malloc(OUT);
	olimit = obuf + OUT - 300;
	if (!ibuf || !obuf)
		form_alert(1, "[1][There is not enough memory.][Cancel]");
	else
	{
		strcpy(path, self);
		if (!open_zip(self) && (!shel_find(path) || !open_zip(path)))
		{
			char text[160];

			sprintf(text, "[1][This package is damaged, or it|has another name now. It has to|be %s.][Cancel]", self);
			form_alert(1, text);
		}
		else if (where())
		{
			show();
			events();
			if (_AESnumapps == 1)              /* with others, the pointer is theirs as well */
				graf_mouse(BUSYBEE, NULL);
			ok = unpack();
			if (ok == 1 && !*folder && !programs())
				ok = 0;
			graf_mouse(ARROW, NULL);
			hide();
			if (ok == 0)
				form_alert(1, broken == 1 ? "[3][The disk is full, or it cannot|be written to.][Cancel]"
				                          : "[3][This package is damaged:|please copy it again.][Cancel]");
			done = ok == 1;
			if (done && !*folder)
				form_alert(1, "[1][Ready. Start the machine again|if SpriNT is running: then its|programs are in the launcher.][ OK ]");
		}
		if (zip > 0)
			Fclose(zip);
	}
	free(obuf);
	free(ibuf);
	appl_exit();
	if (done && *folder)
	{
		Dsetdrv((target[0] & 0xdf) - 'A');
		strcpy(path, target);
		path[strlen(path) - 1] = 0;
		Dsetpath(path + 2);
		strcat(path, "\\INSTALL.PRG");
		Pexec(0, path, "", NULL);
		Dsetpath("\\");
		if (appl_init() >= 0)
		{
			clean();
			appl_exit();
		}
	}
	return !done;
}
