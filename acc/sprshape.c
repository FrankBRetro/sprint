/*
 * sprshape.c - see sprshape.h
 *
 * Copyright (c) 2026 Francis C Bullen. MIT licence.
 */
#include "sprshape.h"

enum
{
	END, PEN, RGB, ALPHA, LINEAR, RADIAL, FILL, STROKE, RULE, MOVE,
	BOX, ROUND, CORNERS, ELLIPSE, PATH, SVG, SHADOW
};

static short contrl[12], out[12];
static void *pb[5];
static short part;                      /* where the length of a path or the number of colours is */

#ifdef __LP64__                         /* a native program of SpriNTtoMac: see its native/acc and native/gemlib */
#include <stdint.h>
void vdi_trap(void *pb);
uint32_t _gem_copy(const void *p, long n);      /* the text, where the machine can read it */
#endif

static int call(short vdi, short n, short *list, short *origin)
{
#ifndef __LP64__
	register long d0 __asm__("d0") = 115;
	register void *d1 __asm__("d1") = pb;
#endif

	contrl[0] = 5;                  /* an escape: "SH" */
	contrl[1] = 1;
	contrl[2] = 0;
	contrl[3] = n;
	contrl[4] = 0;
	contrl[5] = 0x5348;
	contrl[6] = vdi;
	out[0] = 0;
	pb[0] = contrl;
	pb[1] = list;
	pb[2] = origin;
	pb[3] = out;
	pb[4] = out + 2;
#ifdef __LP64__
	vdi_trap(pb);
#else
	__asm__ volatile ("trap #2" : "+r"(d0), "+r"(d1) : : "d2", "a0", "a1", "a2", "cc", "memory");
#endif
	return contrl[4] == 1 && out[0] == 1;
}

int shp_there(short vdi)
{
	short none[2] = { 0, 0 };

	return call(vdi, 0, none, none);
}

static void words(SHAPES *s, const short *w, short n)
{
	short i;

	if (s->n + n >= SHP_MOST)
	{
		s->full = 1;
		return;
	}
	for (i = 0; i < n; i++)
		s->w[s->n++] = w[i];
}

#define PUT(...) { const short w_[] = { __VA_ARGS__ }; words(s, w_, sizeof(w_) / sizeof(*w_)); }

void shp_begin(SHAPES *s, short x, short y)
{
	s->x = x;
	s->y = y;
	s->n = s->full = 0;
}

int shp_draw(short vdi, SHAPES *s)
{
	return !s->full && s->n && call(vdi, s->n, s->w, &s->x);
}

void shp_pen(SHAPES *s, short pen) PUT(PEN, pen)
void shp_rgb(SHAPES *s, long rgb) PUT(RGB, (short)(rgb >> 16), (short)rgb)
void shp_alpha(SHAPES *s, short a) PUT(ALPHA, a)
void shp_fill(SHAPES *s) PUT(FILL)
void shp_stroke(SHAPES *s, short width, short corners) PUT(STROKE, width, corners)
void shp_rule(SHAPES *s, short evenodd) PUT(RULE, evenodd)
void shp_box(SHAPES *s, short x, short y, short w, short h) PUT(BOX, x, y, w, h)
void shp_round(SHAPES *s, short x, short y, short w, short h, short r) PUT(ROUND, x, y, w, h, r)
void shp_corners(SHAPES *s, short x, short y, short w, short h, short r1, short r2, short r3, short r4)
	PUT(CORNERS, x, y, w, h, r1, r2, r3, r4)
void shp_ellipse(SHAPES *s, short x, short y, short w, short h) PUT(ELLIPSE, x, y, w, h)
void shp_shadow(SHAPES *s, short x, short y, short w, short h, short r, short blur) PUT(SHADOW, x, y, w, h, r, blur)
#ifdef __LP64__
void shp_svg(SHAPES *s, short x, short y, short w, short h, const char *text, long len)
{
	uint32_t at = _gem_copy(text, len);

	PUT(SVG, x, y, w, h, (short)(at >> 16), (short)at, (short)(len >> 16), (short)len)
}
#else
void shp_svg(SHAPES *s, short x, short y, short w, short h, const char *text, long len)
	PUT(SVG, x, y, w, h, (short)((long)text >> 16), (short)(long)text, (short)(len >> 16), (short)len)
#endif

void shp_linear(SHAPES *s, short x1, short y1, short x2, short y2)
{
	PUT(LINEAR, x1, y1, x2, y2, 0)
	part = s->n - 1;
}

void shp_radial(SHAPES *s, short cx, short cy, short r)
{
	PUT(RADIAL, cx, cy, r, 0)
	part = s->n - 1;
}

void shp_stop(SHAPES *s, short at, short alpha, long rgb)
{
	PUT(at, alpha, (short)(rgb >> 16), (short)rgb)
	s->w[part]++;
}

void shp_path(SHAPES *s)
{
	PUT(PATH, 0)
	part = s->n - 1;
}

void shp_to(SHAPES *s, short x, short y) PUT(1, x, y)
void shp_line(SHAPES *s, short x, short y) PUT(2, x, y)
void shp_curve(SHAPES *s, short x1, short y1, short x2, short y2, short x, short y) PUT(4, x1, y1, x2, y2, x, y)
void shp_close(SHAPES *s) PUT(0)
void shp_done(SHAPES *s) { s->w[part] = s->n - part - 1; }
