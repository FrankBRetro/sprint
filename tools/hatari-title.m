/*
 * hatari-title.m - a name of our choice for Hatari's window, on a Mac
 *
 * installer-tests.py builds this library and has it loaded into Hatari (DYLD_INSERT_LIBRARIES).
 * Each time SDL gives its window a title, it becomes the one in HATARI_TITLE.  Other windows, such
 * as the file selector, keep theirs.
 *
 * SpriNT - Sprint is Not TOS
 * Copyright (C) 2027 Francis C Bullen - GNU GPL v2 or later, see COPYING
 */
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
#include <stdlib.h>

static void (*usual)(id, SEL, NSString *);

static void set_title(id self, SEL cmd, NSString *title)
{
	const char *ours = getenv("HATARI_TITLE");

	if (ours && [NSStringFromClass([self class]) containsString:@"SDL"])
	{
		title = [NSString stringWithUTF8String:ours];
	}
	usual(self, cmd, title);
}

__attribute__((constructor)) static void begin(void)
{
	Method m = class_getInstanceMethod([NSWindow class], @selector(setTitle:));

	if (m)
	{
		usual = (void (*)(id, SEL, NSString *))method_getImplementation(m);
		method_setImplementation(m, (IMP)set_title);
	}
}
