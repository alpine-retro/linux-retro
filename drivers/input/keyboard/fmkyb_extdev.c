// SPDX-License-Identifier: GPL-2.0-only
/*
 * fmkyb_extdev.c
 *
 * FM-TOWNS Keyboard Extended Device Driver
 * written by Shinagawa Takahiro(GFD04031@niftyserve.or.jp)(1996/12)
 * 
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/fmkyb_extdev.h>

EXPORT_SYMBOL(fmkyb_add_driver);
EXPORT_SYMBOL(fmkyb_del_driver);

#define TRUE 1
#define FALSE 0
#define OK 0
#define ERROR (-1)
#define MAX_DEVICE (16+1)
#define CHECK_ID(id) (0 <= id && id <= 16)

static int device_id = -1;
static int index = 0;
static unsigned char buf[1+32];
static void (*int_entry[MAX_DEVICE])(char *, int) = {NULL};

int fmkyb_extdev(unsigned char scancode)
{
        static int counter = 0;
        
        if (counter > 0)
        {
                buf[index++] = scancode;
                if (device_id < 0)
                {
                        device_id = (buf[0] & 0x03) << 2;
                        device_id |= (scancode & 0x60) >> 3;
                        if (buf[0] & 0x04) /* extension data */
                                counter = ((scancode - 1) & 0x1F) + 1;
                }
                
                if (--counter == 0)
                        if (CHECK_ID(device_id) &&
                            (int_entry[device_id] != NULL))
                                int_entry[device_id](buf, index);
                return(TRUE);
        }
        else if ((scancode & 0xF0) == 0xE0)
        {
                if ((scancode & 0x08) == 0)
                {
                        device_id = RMOUSE_ID; /* Device is mouse */
                        counter = (scancode & 0x04) ? 3 : 2;
                }
                else
                {
                        device_id = (-1);
                        counter = 1;
                }
                buf[0] = scancode;
                index = 1;
                return(TRUE);
        }
        
        return(FALSE);
}


int fmkyb_add_driver(int id, void *sub)
{
        if (CHECK_ID(id))
        {
                if (int_entry[id] == NULL)
                        int_entry[id] = sub;
                return(OK);
        }
        return(ERROR);
}

int fmkyb_del_driver(int id)
{
        if (CHECK_ID(id))
                int_entry[id] = NULL;
        return(OK);
}

int fmkyb_extdev_init(void)
{
        printk(KERN_INFO "TOWNS Keyboard Extended Device driver.\n");
        return 0;
}
