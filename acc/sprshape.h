/*
 * sprshape.h - shapes with all pixels of the Mac's display: boxes, circles, paths, gradients,
 * shadows and SVG, with one call of the VDI
 *
 * Copyright (c) 2026 Francis C Bullen. MIT licence.
 *
 * Everywhere else shp_there() says 0, and the program draws as it always did.  See
 * doc/SHAPES-FOR-SPIDE.txt.  Numbers are 16ths of a pixel, from the origin of shp_begin().
 */
#ifndef SPRSHAPE_H
#define SPRSHAPE_H

#define SHP_MOST 500                    /* words */
#define SHP(n)   ((short)((n) * 16))    /* pixels, also 0.5 and the like */

typedef struct
{
	short x, y, n, full;
	short w[SHP_MOST];
} SHAPES;

enum { SHP_POINTED, SHP_ROUND, SHP_CUT };       /* corners of outlines */

int  shp_there(short vdi);              /* 1: this screen has them.  Ask once for each workstation */
void shp_begin(SHAPES *s, short x, short y);
int  shp_draw(short vdi, SHAPES *s);    /* 1: done.  0: nothing has been drawn, use the VDI */

/* the colour of what comes next */
void shp_pen(SHAPES *s, short pen);
void shp_rgb(SHAPES *s, long rgb);                      /* 0xRRGGBB */
void shp_alpha(SHAPES *s, short part);                  /* 0 to 256 */
void shp_linear(SHAPES *s, short x1, short y1, short x2, short y2);     /* then at least two of these: */
void shp_radial(SHAPES *s, short cx, short cy, short r);
void shp_stop(SHAPES *s, short at, short alpha, long rgb);              /* at 0 to 256; rgb: SHP_PEN(pen), too */
#define SHP_PEN(pen) (0x80000000L | (pen))

/* filled, or an outline */
void shp_fill(SHAPES *s);
void shp_stroke(SHAPES *s, short width, short corners);
void shp_rule(SHAPES *s, short evenodd);

void shp_box(SHAPES *s, short x, short y, short w, short h);
void shp_round(SHAPES *s, short x, short y, short w, short h, short r);
void shp_corners(SHAPES *s, short x, short y, short w, short h, short r1, short r2, short r3, short r4);
void shp_ellipse(SHAPES *s, short x, short y, short w, short h);
void shp_shadow(SHAPES *s, short x, short y, short w, short h, short r, short blur);
void shp_svg(SHAPES *s, short x, short y, short w, short h, const char *text, long len);

void shp_path(SHAPES *s);               /* then: */
void shp_to(SHAPES *s, short x, short y);
void shp_line(SHAPES *s, short x, short y);
void shp_curve(SHAPES *s, short x1, short y1, short x2, short y2, short x, short y);
void shp_close(SHAPES *s);
void shp_done(SHAPES *s);

#endif
