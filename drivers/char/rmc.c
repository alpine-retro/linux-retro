// SPDX-License-Identifier: GPL-2.0-only
/*
 * Wireless Commander driver  version 0.1
 *  Written by M.Murakami
 *
 * Create the device with:
 * 
 * mknod /dev/rmc0 c 10 76
 * mknod /dev/rmc1 c 10 77
 *
 */

#include <linux/module.h>
#include <linux/version.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/signal.h>
#include <linux/delay.h>
#include <linux/timer.h>
#include <linux/spinlock.h>
#include <linux/uaccess.h>

#include <linux/rmc.h>
#include <linux/padport.h>

#undef CALL_SCHEDULE

#define SUCCESS      (0)
#define ERR_CONNECT  (-RMC_ERR_CONNECT)
#define ERR_BADCMD   (-RMC_ERR_BADCMD)
#define ERR_PARITY   (-RMC_ERR_PARITY)
#define ERR_UNDERRUN (-RMC_ERR_UNDERRUN)
#define ERR_OVERRUN  (-RMC_ERR_OVERRUN)
#define ERR_OVERFLOW (-RMC_ERR_OVERFLOW)
#define ERR_TIMEOUT  (-RMC_ERR_TIMEOUT)

#define RMC_TRIG1	1
#define RMC_TRIG2	2
#define COM	4

#define N_PORT	2

typedef struct {
    int active;
    int port;
    int rexec;
    int rpos, wpos;
    int rsize;
    unsigned long timeout; /* learning receive timeout */
    char rdata[RMC_MAXLEARNING], wdata[RMC_MAXLEARNING];
} rmcdata_t;

rmcdata_t rmcdata[N_PORT] = {
    {0,0,0,0,0,0,0},
    {0,1,0,0,0,0,0},
};

static char tempbuf[RMC_MAXLEARNING];

static DEFINE_SPINLOCK(rmc_lock);

static int
ierrcode(int code)
{
    return -code;
}

static inline int
rmc_out(int port, int data)
{
    return padport_out(port, data);
}

static inline int
rmc_in(int port)
{
    return padport_in(port);
}


static int
rmc_wait_in(int port, int and, int cmp)
{
    int i, a;

    for (i=60000;;) {
	a = rmc_in(port);
	if ((a & and)==cmp) break;
	udelay(10);
	if (--i == 0){
	  printk("rmc_wait_in: ERR_CONNECT a=0x%x, and=0x%x, cmp=0x%x\n", a, and, cmp);
	  return ERR_CONNECT;
	}
    }
    return a;
}

static int
rmc_wait_in2(int port, int and, int cmp)
{
    int i, a;

    for (i=60000;;) {
	a = rmc_in(port);
	if ((a & and)==cmp) break;
	udelay(200);
	if (--i == 0){
	  printk("rmc_wait_in2: ERR_CONNECT a=0x%x, and=0x%x, cmp=0x%x\n", a, and, cmp);
	  return ERR_CONNECT;
	}
    }
    return a;
}

#ifdef CALL_SCHEDULE
static void
rmc_tmsleep(int tmsec)
{
    current->state = TASK_INTERRUPTIBLE;
    current->timeout = jiffies + tmsec;
    schedule();
}
#endif

static int
calc_parity(int data)
{
    int i=8, a=1;

    while (i--) {
	a ^= data;
	data >>= 1;
    }
    return a & 1;
}


static int
out_byte(int port, int data)
{
    int i=8, a, parity;

    while (i--) {
	a = (data & 1) ? RMC_TRIG2 : 0;
	rmc_out(port, a      ); asm(""); udelay(6);	
	data >>= 1;
	rmc_out(port, a|RMC_TRIG1); asm(""); udelay(6);
    }

    rmc_out(port, RMC_TRIG2|RMC_TRIG1);
    if ((a=rmc_wait_in(port,2,2))==ERR_CONNECT) return ERR_CONNECT;
    parity = (a & 4) ? 0x100 : 0;

    rmc_out(port, RMC_TRIG1);
    if (rmc_wait_in(port,2,0)==ERR_CONNECT) return ERR_CONNECT;
    rmc_out(port, RMC_TRIG2|RMC_TRIG1);

    return parity;
}

static int
in_byte(int port)
{
    int i=8, data=0, parity, a;

    while (i--) {
	rmc_out(port, RMC_TRIG2); asm(""); udelay(10);
	data >>= 1;
	data |= (rmc_in(port)&0x20) ? 0x80 : 0;
	rmc_out(port, RMC_TRIG2|RMC_TRIG1); asm(""); udelay(10);
    }
    
    if (rmc_wait_in(port,2,2)==ERR_CONNECT) return ERR_CONNECT;
    a = rmc_in(port);
    parity = (a & 4) ? 0x100 : 0;

    rmc_out(port, RMC_TRIG1);
    if (rmc_wait_in(port,2,0)==ERR_CONNECT) return ERR_CONNECT;
    rmc_out(port, RMC_TRIG2|RMC_TRIG1);

    return parity|data;
}

static int
outdata(int port, int data)
{
    int parity, a;

    parity = calc_parity(data);

    rmc_out(port, RMC_TRIG1);
    if (rmc_wait_in(port,8,8)==ERR_CONNECT){
	printk("outdata: ERR_CONNECT(1)\n");
	return ERR_CONNECT;
    }

    a = out_byte(port, data);
    if (a == ERR_CONNECT){
	printk("outdata: ERR_CONNECT(2)\n");
	return ERR_CONNECT;
    }
    if ((a>>8) != parity){
	printk("outdata: ERR_PARITY\n");
	return ERR_PARITY;
    }
    a = rmc_in(port);
    if ((a & 0x08) == 0){
	printk("outdata: ERR_BADCMD 0x%x\n", a);
	return ERR_BADCMD;
    }

    return SUCCESS;
}


static int
rmc_put_cmd(int port, int data)
{
    int st;
    unsigned long flags;

    spin_lock_irqsave(&rmc_lock, flags);
    rmc_out(port, COM|RMC_TRIG2|RMC_TRIG1);
#ifdef CALL_SCHEDULE
    rmc_tmsleep(6);
#else
    asm("");
    mdelay(50);
#endif
    rmc_out(port,     RMC_TRIG2|RMC_TRIG1); asm(""); udelay(1000);
    rmc_out(port, COM|RMC_TRIG2|RMC_TRIG1); asm(""); udelay(1000);
    rmc_out(port,     RMC_TRIG2|RMC_TRIG1); asm(""); udelay(300);
    rmc_out(port, COM|RMC_TRIG2|RMC_TRIG1); asm(""); udelay(300);

    rmc_out(port,     RMC_TRIG2|RMC_TRIG1); asm(""); udelay(100);
    if ((st = rmc_in(port)&0x0f)!=0x00){
	spin_unlock_irqrestore(&rmc_lock, flags);
	printk("rmc_put_cmd: ERR_CONNECT(1) st=0x%x\n", st);
	return ERR_CONNECT;
    }
    udelay(300);

    rmc_out(port, COM|RMC_TRIG2|RMC_TRIG1); asm(""); udelay(100);
    if ((st = rmc_in(port)&0x0f)!=0x0f){
	spin_unlock_irqrestore(&rmc_lock, flags);
	printk("rmc_put_cmd: ERR_CONNECT(2) st=0x%x\n", st);
	return ERR_CONNECT;
    }
    udelay(300);

    rmc_out(port,    RMC_TRIG2|RMC_TRIG1); asm(""); udelay(100);
    if ((st = rmc_in(port)&0x0f)!=0x00){
	spin_unlock_irqrestore(&rmc_lock, flags);
	printk("rmc_put_cmd: ERR_CONNECT(3) st=0x%x\n", st);
	return ERR_CONNECT;
    }
    udelay(300);

    st = outdata(port, data);
    spin_unlock_irqrestore(&rmc_lock, flags);
    if (st != SUCCESS)
	printk("rmc_put_cmd: st=0x%x\n", st);
    return (st);
}

static int
rmc_put_data(int port, int data)
{
    int st;
    unsigned long flags;

    spin_lock_irqsave(&rmc_lock, flags);
    if (rmc_wait_in(port,0x2b,0x28)==ERR_CONNECT){
	spin_unlock_irqrestore(&rmc_lock, flags);
	printk("rmc_put_data: ERR_CONNECT\n");
	return ERR_CONNECT;
    }

    st = outdata(port, data);
    spin_unlock_irqrestore(&rmc_lock, flags);
    if (st != SUCCESS)
	printk("rmc_put_data: st=0x%x\n", st);
    return st;
}

static int
rmc_get_data(int port)
{
    int data, parity, a;
    unsigned long flags;

    spin_lock_irqsave(&rmc_lock, flags);
    if (rmc_wait_in(port,1,1)==ERR_CONNECT){
	spin_unlock_irqrestore(&rmc_lock, flags);
	printk("rmc_get_data: ERR_CONNECT(1)\n");
	return ERR_CONNECT;
    }

    a = in_byte(port);
    spin_unlock_irqrestore(&rmc_lock, flags);
    if (a == ERR_CONNECT){
	printk("rmc_get_data: ERR_CONNECT(2)\n");
	return ERR_CONNECT;
    }
    data = a & 0xff;
    parity = a >> 8;
    if (parity != calc_parity(data)){
      printk("rmc_get_data: ERR_PARITY\n");
      return ERR_PARITY;
    }

    return data;
}

static int
rmc_stop(int port)
{
    unsigned long flags;

    spin_lock_irqsave(&rmc_lock, flags);
    rmc_out(port, COM|RMC_TRIG2|RMC_TRIG1);
    if (rmc_wait_in2(port,8,0)==ERR_CONNECT){
	spin_unlock_irqrestore(&rmc_lock, flags);
	printk("rmc_stop: ERR_CONNECT\n");
	return ERR_CONNECT;
    }

    spin_unlock_irqrestore(&rmc_lock, flags);
    return SUCCESS;
}

static int
rmc_put_learning(int port, unsigned char *p, int size)
{
    int a, data, parity;

    while (size--) {
	if ((a=rmc_wait_in(port,0x2b,0x28))==ERR_CONNECT){
	    printk("rmc_put_learning: ERR_CONNECT(1)\n");
	    return ERR_CONNECT;
	}
	if (a & 4){
	    printk("rmc_put_learning: ERR_UNDERRUN\n");
	    return ERR_UNDERRUN;
	}

	rmc_out(port, RMC_TRIG1);
	data = *p++;
	parity = calc_parity(data);
	a = out_byte(port, data);
	if (a == ERR_CONNECT){
	    printk("rmc_put_learning: ERR_CONNECT(2)\n");
	    return ERR_CONNECT;
	}
	if ((a>>8) != parity){
	    printk("rmc_put_learning: ERR_PARITY\n");
	    return ERR_PARITY;
	}
    }

    return SUCCESS;
}

static int
rmc_get_learning(int port, unsigned char *p, int maxsize)
{
    int a, data, parity, size=0, i;

    for (i=rmcdata[port].timeout;;) {
	a = rmc_in(port);
	if (a & 4){
	    printk("rmc_get_learning: ERR_OVERRUN(1)\n");
	    return ERR_OVERRUN;
	}
	if (a & 1) break;
#ifdef CALL_SCHEDULE
	current->state = TASK_INTERRUPTIBLE;
	current->timeout = jiffies + 1;
	schedule();
#else
	udelay(200);
#endif
	if (i!=0 && --i==0){
	    printk("rmc_get_learning: ERR_TIMEOUT\n");
	    return ERR_TIMEOUT;
	}
    }
    for (;;) {
	a = in_byte(port);
	if (a == ERR_CONNECT){
	    printk("rmc_get_learning: ERR_CONNECT\n");
	    return ERR_CONNECT;
	}
	data = a & 0xff;
	parity = a >> 8;
	if (parity != calc_parity(data)){
	    printk("rmc_get_learning: ERR_PARITY\n");
	    return ERR_PARITY;
	}

	*p++ = data;
	if (++size >= maxsize) break;
#ifdef CALL_SCHEDULE
	for(i=jiffies+65;;) {
	    a = rmc_in(port);
	    if (a & 4){
		printk("rmc_get_learning: ERR_OVERRUN(2)\n");
		return ERR_OVERRUN;
	    }
	    if (a & 1) break;
	    if (i < jiffies) goto FINISHED;
	    schedule();
	}
#else
	for (i=65000;;) {
	    a = rmc_in(port);
	    if (a & 4){
		printk("rmc_get_learning: ERR_OVERRUN(2)\n");
		return ERR_OVERRUN;
	    }
	    if (a & 1) break;
	    udelay(10);
	    if (--i == 0) goto FINISHED;
	}
#endif
    }
 FINISHED:
    if (size < 128) {
	*p++ = 0;
	*p++ = 0x40;
	*p++ = 0;
	size += 3;
    }
    return size;
}


static int
cut_noise(char *top, int size)
{
    char *p = top + size;

    while (size >= 3) {
	if (!(*(p-1)==0 && *(p-2)==0x40 && *(p-3)==0)) break;
	p -= 3;
	size -= 3;
    }
    if (size < 12) return 0;
    if (size < 128) {
	*(p+0) = 0;
	*(p+1) = 0x42;
	*(p+2) = 0;
	size += 3;
    }
    return size;
}


static ssize_t
rmc_read(struct file *file, char __user *buf, size_t count, loff_t *ppos)
{
    struct inode *inode = file_inode(file);
    int port = iminor(inode)-TOWNS_RMC0_MINOR;
    rmcdata_t *p;
    int a, b;

    if (port > N_PORT) return -ENXIO;
    if (count < 0) return -EINVAL;
    p = rmcdata + port;

    if (p->rexec==0) {
	if ((a=rmc_put_cmd(port,0x19))            < 0) return -EIO;
	if ((b=rmc_get_learning(port,p->rdata,
				RMC_MAXLEARNING)) < 0) return -EIO;
	if ((a=rmc_stop(port)) 	                  < 0) return -EIO;
	b = cut_noise(p->rdata, b);
	p->rsize = b;
	p->rexec = 1;
    }
    if (p->rpos >= p->rsize) return 0;
    if (count > p->rsize - p->rpos) count = p->rsize - p->rpos;
    if (copy_to_user(buf, p->rdata + p->rpos, count))
	return -EFAULT;
    p->rpos += count;

    return count;
}

static int
rmc_rflush(rmcdata_t *p)
{
    p->rexec = 0;

    return 0;
}

static ssize_t
rmc_write(struct file *file, const char __user *buf, size_t count, loff_t *ppos)
{
    struct inode *inode = file_inode(file);
    int port = iminor(inode)-TOWNS_RMC0_MINOR;
    rmcdata_t *p;

    if (port > N_PORT) return -ENXIO;
    if (count < 0) return -EINVAL;
    p = rmcdata + port;

    if (p->wpos >= RMC_MAXLEARNING) return 0;
    if (count > RMC_MAXLEARNING - p->wpos) count = RMC_MAXLEARNING - p->wpos;
    if (copy_from_user(p->wdata + p->wpos, buf, count))
	return -EFAULT;
    p->wpos += count;

    return count;
}

static int
rmc_wflush(rmcdata_t *p)
{
    int a;

    if (p->active == 0) return 0;
    if (p->wpos == 0) return 0;

    if ((a=rmc_put_cmd(p->port,0x29))         < 0) return ierrcode(a);
    if ((a=rmc_put_learning(p->port,
			   p->wdata,p->wpos)) < 0) return ierrcode(a);
    if ((a=rmc_stop(p->port))                 < 0) return ierrcode(a);
    p->wpos = 0;

    return 0;
}

static int
rmc_open(struct inode* inode, struct file *file)
{
    int port = iminor(inode)-TOWNS_RMC0_MINOR;
    rmcdata_t *p;

    if (port > 2) return -ENXIO;
    p = rmcdata + port;

    if (++p->active==1) {
	p->rexec =
        p->rpos  =
        p->wpos  =
	p->rsize = 0;
    } else {
	--p->active;
	return -EBUSY;
    }

    return 0;   
}


static int
rmc_close(struct inode* inode, struct file *file)
{
    rmcdata_t *p = rmcdata + iminor(inode)-TOWNS_RMC0_MINOR;

    if (p->active==0) return 0;
    if (p->wpos) rmc_wflush(p);
    --p->active;

    return 0;
}


/*====================================
 * Get battery state and ROM version
 *====================================
 */
static int
ioctl_battery(int port, unsigned long arg)
{
    int a, b;

    if ((a=rmc_put_cmd(port,0x33)) < 0) return ierrcode(a);
    if ((b=rmc_get_data(port))     < 0) return ierrcode(b);
    if ((a=rmc_stop(port))         < 0) return ierrcode(a);

    put_user((long)b, (long __user *)arg);

    return 0;
}

/*====================================
 * Execute preset command
 *====================================
 */
static int
ioctl_preset(int port, unsigned long arg)
{
    int a, b;

    b = arg;

    if ((a=rmc_put_cmd(port,0x62))    < 0) return ierrcode(a);
    if ((a=rmc_put_data(port,0x01))   < 0) return ierrcode(a);
    if ((a=rmc_put_data(port,b>>8))   < 0) return ierrcode(a);
    if ((a=rmc_put_data(port,b&0xff)) < 0) return ierrcode(a);
    if ((a=rmc_stop(port))            < 0) return ierrcode(a);
    
    return 0;
}

/*====================================
 * Get learning data
 *====================================
 */
static int
ioctl_get_learning(int port, unsigned long arg)
{
    int a, b, size;
    struct rmc_struct __user *p;

    if ((a=rmc_put_cmd(port,0x19))                     < 0) return ierrcode(a);
    if ((b=rmc_get_learning(port,tempbuf,RMC_MAXLEARNING)) < 0) return ierrcode(b);
    if ((a=rmc_stop(port))                             < 0) return ierrcode(a);

    p = (struct rmc_struct __user *)arg;
    get_user(size, (int __user *) &p->size);
    if (size>b) size=b;

    put_user(size, (int __user *)&p->size);
    if (copy_to_user((unsigned char __user *)&p->data, tempbuf, size))
	return -EFAULT;

    return 0;
}

/*====================================
 * Set learning data
 *====================================
 */
static int
ioctl_set_learning(int port, unsigned long arg)
{
    int a;
    unsigned int size;
    struct rmc_struct __user *p;

    p = (struct rmc_struct __user *)arg;
    get_user(size, (int __user *)&p->size);
    if (size > RMC_MAXLEARNING) return -EINVAL;
    size = min((int)size, (int)sizeof(tempbuf)-1);
    if (copy_from_user(tempbuf, (unsigned char __user *) &p->data, size))
	return -EFAULT;

    if ((a=rmc_put_cmd(port,0x29))          < 0) return ierrcode(a);
    if ((a=rmc_put_learning(port,tempbuf,size)) < 0) return ierrcode(a);
    if ((a=rmc_stop(port))                  < 0) return ierrcode(a);

    return 0;
}

static int
ioctl_get_zauls(int port, unsigned long arg)
{
    return 0;
}

static int
ioctl_set_zauls(int port, unsigned long arg)
{
    return 0;
}

static int
ioctl_get_timeout(int port, unsigned long arg)
{
    return rmcdata[port].timeout;
}

static int
ioctl_set_timeout(int port, unsigned long arg)
{
#ifdef CALL_SCHEDULE
    rmcdata[port].timeout = arg * HZ;
#else 
    rmcdata[port].timeout = arg * 5000;
#endif
    return 0;
}

static int
ioctl_cut_noise(unsigned long arg)
{
    unsigned int size;
    struct rmc_struct __user *p;

    p = (struct rmc_struct __user *)arg;
    get_user(size, (int __user *)&p->size);
    if (size > RMC_MAXLEARNING) return -EINVAL;

    size = min(size, sizeof(tempbuf)-1);
    if (copy_from_user(tempbuf, (unsigned char __user *) &p->data, size))
	return -EFAULT;
    size = cut_noise(tempbuf, size);
    if (copy_to_user((unsigned char __user *) &p->data, tempbuf, size))
	return -EFAULT;

    return 0;
}

static int
ioctl_rflush(int port)
{
    return rmc_rflush(rmcdata+port);
}

static int
ioctl_wflush(int port)
{
    return rmc_wflush(rmcdata+port);
}

static long
rmc_ioctl(struct file *file,
	 unsigned int cmd, unsigned long arg)
{
    int port = iminor(file_inode(file)) - TOWNS_RMC0_MINOR;

    if (port > 2) return -EINVAL;

    switch (cmd) {
    case RMCIOCBATTERY  : return ioctl_battery(port, arg);
    case RMCIOCPRESET   : return ioctl_preset(port, arg);
    case RMCIOCGLEARNING: return ioctl_get_learning(port, arg);
    case RMCIOCSLEARNING: return ioctl_set_learning(port, arg);
    case RMCIOCGZAULS   : return ioctl_get_zauls(port, arg);
    case RMCIOCSZAULS   : return ioctl_set_zauls(port, arg);
    case RMCIOCGTIMEOUT : return ioctl_get_timeout(port, arg);
    case RMCIOCSTIMEOUT : return ioctl_set_timeout(port, arg);
    case RMCIOCCUTNOISE : return ioctl_cut_noise(arg);
    case RMCIOCRFLUSH   : return ioctl_rflush(port);
    case RMCIOCWFLUSH   : return ioctl_wflush(port);
    }
    return -EINVAL;
}


static struct file_operations rmc_fops = {
    .read		= rmc_read,
    .write		= rmc_write,
    .unlocked_ioctl	= rmc_ioctl,
    .open		= rmc_open,
    .release		= rmc_close,
};

static struct miscdevice towns_rmc0 = {
    TOWNS_RMC0_MINOR, "rmc0", &rmc_fops /* FM-TOWNS rmc Left */
};
static struct miscdevice towns_rmc1 = {
    TOWNS_RMC1_MINOR, "rmc1", &rmc_fops /* FM-TOWNS rmc Right */
};

static int __init towns_rmc_init(void)
{
  if (padport_regist("rmc")) {
    return (-EIO);
  }
 
  if(misc_register(&towns_rmc0)) {
    printk("towns rmc:Can't register device\n");
    padport_unregist("rmc");
    return (-EIO);
  }

  if(misc_register(&towns_rmc1)) {
    printk("towns rmc:Can't register device\n");
    misc_deregister(&towns_rmc0);
    padport_unregist("rmc");
    return (-EIO);
  }
  printk(KERN_INFO "rmc: installed\n");

  return 0;
}

static void __exit towns_rmc_exit(void)
{
    misc_deregister(&towns_rmc1);
    misc_deregister(&towns_rmc0);
    padport_unregist("rmc");
    printk(KERN_INFO "rmc: removed\n");
}

MODULE_AUTHOR("M.Murakami");
MODULE_DESCRIPTION("Wireless Commander driver");
MODULE_LICENSE("GPL");

module_init(towns_rmc_init);
module_exit(towns_rmc_exit);
