// SPDX-License-Identifier: GPL-2.0-only
void fm_timer_a_ack(void);

int  fm_timer_a_set( int sw, int count );
int  fm_timer_a_start(void);

int fmout( u_char data, u_char regno );
/* For compatibility of out_fm in pcm.c */
#define out_fm(ix,dt) fmout(dt,ix);
