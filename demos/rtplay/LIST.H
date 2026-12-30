/* RTPlay: the modules of a folder, and the window with them. Copyright (c) 2026 Francis C Bullen. SPDX-License-Identifier: MIT (see LICENSE) */
#ifndef LIST_H
#define LIST_H
extern short list_window, list_count, list_at;      /* list_at: the one that plays */
int  list_read(const char *folder);
int  list_find(const char *file);
int  list_after(int i);
int  list_path(int i, char *to, int most);
void list_mark(int i, int is_bad);
void list_open(int char_w, int char_h);
void list_close(void);
void list_draw(void);
void list_message(const short *msg);
int  list_click(int x, int y);
#endif
