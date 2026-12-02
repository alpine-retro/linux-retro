// SPDX-License-Identifier: GPL-2.0-only
/*      :*****************************************************************
        :       ポーリング処理ライブラリ
        :*****************************************************************
*/
#include <linux/kernel.h>
#include    "gs.h"
#include    "midi.h"
#include    "smf.h"


static  int     LastClock;
static  int     PtDt;
static  int     PtCount;

int     GS_pt_tempo_set(int division, int tempo)
{   
    PtDt = (60000000/tempo)/division;
    return (0);
}
int     GS_pt_init(clock_t clk)
{
    PtCount = 0;
    LastClock = clk;
    return (0);
}

/*  :*****************************************************************
    :   経過クロックの取得
    :*****************************************************************
*/
int     GS_pt_getClock(clock_t clk)
{
    int     dt, pclk;

    dt = abs((int)clk - LastClock);
    LastClock = (int)clk;
    PtCount += (dt * 1000000/FM_CLOCK_TCK);      /* 経過時間     */
    pclk = PtCount / PtDt;          /* 経過クロック */
    PtCount -= (pclk * PtDt);           /* 誤差分修正   */

    return (pclk);
}

#if 0
void    GSPT_DEBUG(void)
{
    int                 i = 0;
    IDL_WORK            *idl;
    extern  IDL_WORK    *RootIdl;

    DSP_str (
        320, 32, C_GREEN , C_MBLACK, 16,
        "RootIdl $%08X", RootIdl
    );
    idl = RootIdl->next;
    while ( idl )
    {
        DSP_str (
            320, 50+10*i, C_GREEN , C_MBLACK, 8,
            "    idl $%08X", idl
        );
        idl = idl->next;
        ++i;
    }
    
}
#endif
