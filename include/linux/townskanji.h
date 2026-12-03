#ifndef __TOWNSKANJI_H__
#define __TOWNSKANJI_H__

#include <linux/kd.h>

#ifdef CONFIG_CONSOLE_KANJI
/* drivers/tty/vt/vt.c */
void set_kanji_mode(int);
void con_setkanjimode(int ,unsigned char);
unsigned char con_getkanjimode(int);

/* defined in video/console/vgacon.c */
int set_get_kanji_font(struct kanji_font_map __user *arg, int set);
#endif /* CONFIG_CONSOLE_KANJI */

#endif /* __TOWNSKANJI_H__ */
