/* 
   $Id$

   This file handles syscalls.

*/

#include <linux/sys.h>

#include <linux/errno.h>
#include <linux/sched.h>
#include <linux/mm.h>
#include <linux/smp.h>
#include <linux/smp_lock.h>
#include <linux/mman.h>
#include <linux/file.h>
#include <linux/sem.h>
#include <linux/msg.h>
#include <linux/shm.h>
#include <linux/utsname.h>

#include <asm/uaccess.h>
#include <asm/ptrace.h>
#ifdef CONFIG_SYSVIPC
#include <asm/ipc.h>
#endif /* CONFIG_SYSVIPC */

#include "interrupt.h"  /* Local, private definitions */

/* This is the handler for the CHMK (change mode to kernel) trap.
   Later we'll probably re-write this in asm.  */

extern unsigned long *sys_call_table[256];

void syscall_handler(struct pt_regs *regs, void *excep_info)
{
	unsigned int chmk_arg;
	unsigned int *user_ap;
	unsigned int nr_args;

	chmk_arg = *(unsigned int *)(excep_info);

	if (chmk_arg >= NR_syscalls) {
		regs->r0 = -ENOSYS;
		return;
	}

	user_ap = (unsigned int *)(regs->ap);

	if (regs->psl.prevmode == PSL_MODE_USER) {

		/* syscall came from user mode */

		if (user_ap >= (unsigned int *)0x80000000) {
			regs->r0 = -EFAULT;
			return;
		}

		/* We don't need to deal with the case where AP + nr_args*4
		   reaches up into S0 space because we've got a guard page
		   at 0x80000000 that will cause an exception in the movc3
		   below that copies the argument list */
	
		if (get_user(nr_args, user_ap)) {
			regs->r0 = -EFAULT;
			return;
		}

		/* The SP value in the pt_regs structure should really
		   be the user stack pointer, not the kernel stack pointer */
		regs->sp = __mfpr(PR_USP);

	} else {

		/* syscall came from kernel mode - don't need to do
		   any access checks */

		nr_args = *user_ap;
	}

//	if (chmk_arg==106) {
//	   printk("Dispatching syscall %d with %d args, regs=%8lx ap=%8lx\n", chmk_arg, nr_args,regs,user_ap);
//	   printk(" -- arg0 %d, arg1 %8lx, arg2 %8lx\n",*user_ap,*(user_ap+1),*(user_ap+2));
//	}
	/* We pass all the user-supplied args plus the pointer to the
	   regs to the syscall function.  If the syscall is implemented
	   in the core kernel, then it will ignore the additional
	   argument.

	   SECURITY FLAW:
	   This is severly broken, though.  If the user passes too many
	   arguments, then the syscall handler will pick up the wrong
	   regs pointer.

	   We may need to have a table that contains the number of args
	   each syscall expects and check this against the number supplied
	   by the user.

	   We'll sort this out later... - KPH 2000-10-16 */
        /* atp aug 2001, FIXME: ptrace/strace syscall stuff */

	__asm__("  pushl %1             \n
		   subl2 %2,sp          \n
		1: movc3 %2,4(%4),(sp)  \n
		   calls %3, %5         \n
		   brb 3f               \n
		2: movl %6, r0          \n
                3: movl r0, %0          \n
		.section ex_table,\"a\" \n
			.align 2        \n
			.long 1b, 2b    \n
		.text"
		: "=g"(regs->r0)
		: "g"(regs),
			"g"(nr_args*4), "g"(nr_args+1), 
			"r"(user_ap),
			"g"(*sys_call_table[chmk_arg]),
			"g"(-EFAULT)
		: "r0","r1","r2","r3","r4","r5" /* clobbers*/ );

//	printk("syscall %d returned %ld (0x%08lx)\n", chmk_arg, regs->r0, regs->r0);

	return;
}


/*
 * The syscall handlers from here on down are pretty much copied
 * directly from other arches. Don't know whether they'll work or not...
 */
int sys_pause(void)
{
        current->state = TASK_INTERRUPTIBLE;
        schedule();
        return -ERESTARTNOHAND;
}

int sys_pipe(unsigned long *fildes)
{
        int fd[2];
        int error;

        lock_kernel();
        error = do_pipe(fd);
        unlock_kernel();
        if (!error) {
                if (copy_to_user(fildes, fd, 2*sizeof(int)))
                        error = -EFAULT;
        }
        return error;
}

/*
 * sys_ipc() is the de-multiplexer for the SysV IPC calls..
 *
 * This is really horribly ugly.
 */
int sys_ipc (uint call, int first, int second, 
                        int third, void *ptr, long fifth)
{
#ifdef CONFIG_SYSVIPC
        int ret;

        switch (call) {
        case SEMOP:
                return sys_semop (first, (struct sembuf *)ptr, second);
        case SEMGET:
                return sys_semget (first, second, third);
        case SEMCTL: {
                union semun fourth;
                if (!ptr)
                        return -EINVAL;
                if (get_user(fourth.__pad, (void **) ptr))
                        return -EFAULT;
                return sys_semctl (first, second, third, fourth);
        } 
        case MSGSND:
                return sys_msgsnd (first, (struct msgbuf *) ptr, 
                                   second, third);
                break;
        case MSGRCV:
                return sys_msgrcv (first, 
                                   (struct msgbuf *) ptr,
                                   second, fifth, third);
        case MSGGET:
                return sys_msgget ((key_t) first, second);
        case MSGCTL:
                return sys_msgctl (first, second, (struct msqid_ds *) ptr);
                
        case SHMAT: {
                ulong raddr;
                ret = sys_shmat (first, (char *) ptr, second, &raddr);
                if (ret)
                        return ret;
                return put_user (raddr, (ulong *) third);
                break;
        }
        case SHMDT: 
                return sys_shmdt ((char *)ptr);
        case SHMGET:
                return sys_shmget (first, second, third);
        case SHMCTL:
                return sys_shmctl (first, second,
                                   (struct shmid_ds *) ptr);
        default:
                return -EINVAL;

        }
        
        return -EINVAL;
#else /* CONFIG_SYSVIPC */
	return -ENOSYS;
#endif /* CONFIG_SYSVIPC */
}

int sys_uname(struct old_utsname * name)
{
        int err;
        if (!name)
                return -EFAULT;
        down_read(&uts_sem);
        err=copy_to_user(name, &system_utsname, sizeof (*name));
        up_read(&uts_sem);
        return err?-EFAULT:0;
}

unsigned long sys_mmap(unsigned long addr, size_t len, int prot,
                                  int flags, int fd, off_t offset)
{
        struct file * file = NULL;
        unsigned long error = -EFAULT;

        lock_kernel();
        if (!(flags & MAP_ANONYMOUS)) {
                error = -EBADF;
                file = fget(fd);
                if (!file)
                        goto out;
        }
        flags &= ~(MAP_EXECUTABLE | MAP_DENYWRITE);
        error = do_mmap(file, addr, len, prot, flags, offset);
        if (file)
                fput(file);
out:
        unlock_kernel();
        return error;
}

/* common code for old and new mmaps */
static inline long do_mmap2(
        unsigned long addr, unsigned long len,
        unsigned long prot, unsigned long flags,
        unsigned long fd, unsigned long pgoff)
{
        int error = -EBADF;
        struct file * file = NULL;

        flags &= ~(MAP_EXECUTABLE | MAP_DENYWRITE);
        if (!(flags & MAP_ANONYMOUS)) {
                file = fget(fd);
                if (!file)
                        goto out;
        }

        down_write(&current->mm->mmap_sem);
        error = do_mmap_pgoff(file, addr, len, prot, flags, pgoff);
        up_write(&current->mm->mmap_sem);

        if (file)
                fput(file);
out:
        return error;
}

asmlinkage long sys_mmap2(unsigned long addr, unsigned long len,
	unsigned long prot, unsigned long flags,
	unsigned long fd, unsigned long pgoff)
{
	return do_mmap2(addr, len, prot, flags, fd, pgoff);
}
