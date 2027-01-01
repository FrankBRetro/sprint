/* SpriNT - Sprint is Not TOS.  Copyright (C) 2027 Francis C Bullen, GNU GPL v2 or later
 * blanker.h - what BLANKER.CPX may change in BLANKER.PRG, in supervisor mode.  Its routine in the VBL queue
 * has "XBRA", "SBlk" and the address of this in front of it. */
typedef struct
{
    short on;
    short minutes;
    unsigned long now;          /* not 0: dark when _hz_200 is there, even if "on" is not set */
    long more;
} BLANKER;
