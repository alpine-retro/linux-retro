/*
 * This file handles syscalls.
 */

#include <linux/sys.h>
#include <linux/compiler.h>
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
#include <linux/syscalls.h>

#include <asm/uaccess.h>
#include <asm/ptrace.h>
#include <asm/unistd.h>
#include <asm/ipc.h>
#include <asm/thread_info.h>

#include "interrupt.h"  /* Local, private definitions */


extern unsigned long *sys_call_table[__NR_last_syscall + 1];

static int syscall_num_args[__NR_last_syscall + 1] = {
	[0]				= -1,	/* setup		*/
	[__NR_exit]			= 1,	/*	1		*/
	[__NR_fork]			= 0,	/*	2		*/
	[__NR_read]			= 3,	/*	3		*/
	[__NR_write]			= 3,	/*	4		*/
	[__NR_open]			= 3,	/*	5		*/
	[__NR_close]			= 1,	/*	6		*/
	[__NR_waitpid]			= 3,	/*	7		*/
	[__NR_creat]			= 2,	/*	8		*/
	[__NR_link]			= 2,	/*	9		*/
	[__NR_unlink]			= 1,	/*	10		*/
	[__NR_execve]			= 3,	/*	11		*/
	[__NR_chdir]			= 1,	/*	12		*/
	[__NR_time]			= 1,	/*	13		*/
	[__NR_mknod]			= 3,	/*	14		*/
	[__NR_chmod]			= 2,	/*	15		*/
	[__NR_lchown]			= 3,	/*	16		*/
	[17]				= -1,	/* break		*/
	[18]				= -1,	/* oldstat		*/
	[__NR_lseek]			= 3,	/*	19		*/
	[__NR_getpid]			= 0,	/*	20		*/
	[__NR_mount]			= 5,	/*	21		*/
	[__NR_umount]			= 2,	/*	22		*/
	[__NR_setuid]			= 1,	/*	23		*/
	[__NR_getuid]			= 0,	/*	24		*/
	[__NR_stime]			= 1,	/*	25		*/
	[__NR_ptrace]			= 4,	/*	26		*/
	[__NR_alarm]			= 1,	/*	27		*/
	[28]				=-1,	/* oldfstat		*/
	[__NR_pause]			= 0,	/*	29		*/
	[__NR_utime]			= 2,	/*	30		*/
	[31]				= -1,	/* stty			*/
	[32]				= -1,	/* gtty			*/
	[__NR_access]			= 2,	/*	33		*/
	[__NR_nice]			= 1,	/*	34		*/
	[__NR_ftime]			= 1,	/*	35		*/
	[__NR_sync]			= 0,	/*	36		*/
	[__NR_kill]			= 2,	/*	37		*/
	[__NR_rename]			= 2,	/*	38		*/
	[__NR_mkdir]			= 2,	/*	39		*/
	[__NR_rmdir]			= 1,	/*	40		*/
	[__NR_dup]			= 1,	/*	41		*/
	[__NR_pipe]			= 1,	/*	42		*/
	[__NR_times]			= 1,	/*	43		*/
	[44]				= -1,	/* prof(ile)		*/
	[__NR_brk]			= 1,	/*	45		*/
	[__NR_setgid]			= 1,	/*	46		*/
	[__NR_getgid]			= 0,	/*	47		*/
	[__NR_signal]			= 2,	/*	48		*/
	[__NR_geteuid]			= 0,	/*	49		*/
	[__NR_getegid]			= 0,	/*	50		*/
	[__NR_acct]			= 1,	/*	51		*/
	[__NR_umount2]			= 2,	/*	52		*/
	[53]				= -1,	/* lock			*/
	[__NR_ioctl]			= 3,	/*	54		*/
	[__NR_fcntl]			= 3,	/*	55		*/
	[56]				= -1,	/* mpx			*/
	[__NR_setpgid]			= 2,	/*	57		*/
	[__NR_ulimit]			= 2,	/*	58		*/
	[59]				= -1,	/* oldolduname		*/
	[__NR_umask]			= 1,	/*	60		*/
	[__NR_chroot]			= 1,	/*	61		*/
	[__NR_ustat]			= 2,	/*	62		*/
	[__NR_dup2]			= 2,	/*	63		*/
	[__NR_getppid]			= 0,	/*	64		*/
	[__NR_getpgrp]			= 0,	/*	65		*/
	[__NR_setsid]			= 0,	/*	66		*/
	[__NR_sigaction]		= 3,	/*	67		*/
	[__NR_sgetmask]			= 0,	/*	68		*/
	[__NR_ssetmask]			= 1,	/*	69		*/
	[__NR_setreuid]			= 2,	/*	70		*/
	[__NR_setregid]			= 2,	/*	71		*/
	[__NR_sigsuspend]		= 1,	/*	72		*/
	[__NR_sigpending]		= 1,	/*	73		*/
	[__NR_sethostname]		= 2,	/*	74		*/
	[__NR_setrlimit]		= 2,	/*	75		*/
	[76]				= -1,	/* old_getrlimit	*/
	[__NR_getrusage]		= 2,	/*	77		*/
	[__NR_gettimeofday]		= 2,	/*	78		*/
	[__NR_settimeofday]		= 2,	/*	79		*/
	[__NR_getgroups]		= 2,	/*	80		*/
	[__NR_setgroups]		= 2,	/*	81		*/
	[82]				= -1,	/* select		*/
	[__NR_symlink]			= 2,	/*	83		*/
	[84]				= -1,	/* old_lstat		*/
	[__NR_readlink]			= 3,	/*	85		*/
	[__NR_uselib]			= 1,	/*	86		*/
	[__NR_swapon]			= 2,	/*	87		*/
	[__NR_reboot]			= 4,	/*	88		*/
	[__NR_readdir]			= 3,	/*	89		*/
	[__NR_mmap]			= 6,	/*	90		*/
	[__NR_munmap]			= 2,	/*	91		*/
	[__NR_truncate]			= 2,	/*	92		*/
	[__NR_ftruncate]		= 2,	/*	93		*/
	[__NR_fchmod]			= 2,	/*	94		*/
	[__NR_fchown]			= 3,	/*	95		*/
	[__NR_getpriority]		= 2,	/*	96		*/
	[__NR_setpriority]		= 3,	/*	97		*/
	[98]				= -1,	/* profil		*/
	[__NR_statfs]			= 2,	/*	99		*/
	[__NR_fstatfs]			= 2,	/*	100		*/
	[101]				= -1,	/* ioperm		*/
	[__NR_socketcall]		= 2,	/*	102		*/
	[__NR_syslog]			= 3,	/*	103		*/
	[__NR_setitimer]		= 3,	/*	104		*/
	[__NR_getitimer]		= 2,	/*	105		*/
	[__NR_stat]			= 2,	/*	106		*/
	[__NR_lstat]			= 2,	/*	107		*/
	[__NR_fstat]			= 2,	/*	108		*/
	[109]				= -1,	/* olduname		*/
	[110]				= -1,	/* iopl			*/
	[__NR_vhangup]			= 0,	/*	111		*/
	[112]				= -1,	/* idle			*/
	[113]				= -1,	/* vm86old		*/
	[__NR_wait4]			= 4,	/*	114		*/
	[__NR_swapoff]			= 2,	/*	115		*/
	[__NR_sysinfo]			= 1,	/*	116		*/
	[__NR_ipc]			= 6,	/*	117		*/
	[__NR_fsync]			= 1,	/*	118		*/
	[__NR_sigreturn]		= 0,	/*	119		*/
	[__NR_clone]			= 2,	/*	120		*/
	[__NR_setdomainname]		= 2,	/*	121		*/
	[__NR_uname]			= 1,	/*	122		*/
	[123]				= -1,	/* modify_ldt		*/
	[__NR_adjtimex]			= 1,	/*	124		*/
	[__NR_mprotect]			= 3,	/*	125		*/
	[__NR_sigprocmask]		= 3,	/*	126		*/
	[127]				= -1,	/* create_module	*/
	[__NR_init_module]		= 5,	/*	128		*/
	[__NR_delete_module]		= 3,	/*	129		*/
	[130]				= -1,	/* get_kernel_syms	*/
	[__NR_quotactl]			= 4,	/*	131		*/
	[__NR_getpgid]			= 1,	/*	132		*/
	[__NR_fchdir]			= 1,	/*	133		*/
	[__NR_bdflush]			= 2,	/*	134		*/
	[__NR_sysfs]			= 3,	/*	135		*/
	[__NR_personality]		= 1,	/*	136		*/
	[137]				= -1,	/* afs_syscall		*/
	[__NR_setfsuid]			= 1,	/*	138		*/
	[__NR_setfsgid]			= 1,	/*	139		*/
	[__NR__llseek]			= 5,	/*	140		*/
	[__NR_getdents]			= 3,	/*	141		*/
	[__NR__newselect]		= 5,	/*	142		*/
	[__NR_flock]			= 2,	/*	143		*/
	[__NR_msync]			= 3,	/*	144		*/
	[__NR_readv]			= 3,	/*	145		*/
	[__NR_writev]			= 3,	/*	146		*/
	[__NR_getsid]			= 1,	/*	147		*/
	[__NR_fdatasync]		= 1,	/*	148		*/
	[__NR__sysctl]			= 1,	/*	149		*/
	[__NR_mlock]			= 2,	/*	150		*/
	[__NR_munlock]			= 2,	/*	151		*/
	[__NR_mlockall]			= 1,	/*	152		*/
	[__NR_munlockall]		= 0,	/*	153		*/
	[__NR_sched_setparam]		= 2,	/*	154		*/
	[__NR_sched_getparam]		= 2,	/*	155		*/
	[__NR_sched_setscheduler]	= 3,	/*	156		*/
	[__NR_sched_getscheduler]	= 1,	/*	157		*/
	[__NR_sched_yield]		= 0,	/*	158		*/
	[__NR_sched_get_priority_max]	= 1,	/*	159		*/
	[__NR_sched_get_priority_min]	= 1,	/*	160		*/
	[__NR_sched_rr_get_interval]	= 2,	/*	161		*/
	[__NR_nanosleep]		= 2,	/*	162		*/
	[__NR_mremap]			= 4,	/*	163		*/
	[__NR_setresuid]		= 3,	/*	164		*/
	[__NR_getresuid]		= 3,	/*	165		*/
	[166]				= -1,	/* vm86			*/
	[167]				= -1,	/* query_module		*/
	[__NR_poll]			= 3,	/*	168		*/
	[__NR_nfsservctl]		= 3,	/*	169		*/
	[__NR_setresgid]		= 3,	/*	170		*/
	[__NR_getresgid]		= 3,	/*	171		*/
	[__NR_prctl]			= 5,	/*	172		*/
	[__NR_rt_sigreturn]		= 0,	/*	173		*/
	[__NR_rt_sigaction]		= 4,	/*	174		*/
	[__NR_rt_sigprocmask]		= 4,	/*	175		*/
	[__NR_rt_sigpending]		= 2,	/*	176		*/
	[__NR_rt_sigtimedwait]		= 4,	/*	177		*/
	[__NR_rt_sigqueueinfo]		= 3,	/*	178		*/
	[__NR_rt_sigsuspend]		= 2,	/*	179		*/
	[__NR_pread64]			= 4,	/*	180		*/
	[__NR_pwrite64]			= 4,	/*	181		*/
	[__NR_chown]			= 3,	/*	182		*/
	[__NR_getcwd]			= 2,	/*	183		*/
	[__NR_capget]			= 2,	/*	184		*/
	[__NR_capset]			= 2,	/*	185		*/
	[__NR_sigaltstack]		= 2,	/*	186		*/
	[__NR_sendfile]			= 4,	/*	187		*/
	[188]				= -1,	/* streams1 / getpmesg	*/
	[189]				= -1,	/* streams2 / putpmesg	*/
	[__NR_vfork]			= 0,	/*	190		*/
	[__NR_getrlimit]		= 2,	/*	191		*/
	[__NR_mmap2]			= 6,	/*	192		*/
	[__NR_truncate64]		= 2,	/*	193		*/
	[__NR_ftruncate64]		= 2,	/*	194		*/
	[__NR_stat64]			= 3,	/*	195		*/
	[__NR_lstat64]			= 2,	/*	196		*/
	[__NR_fstat64]			= 2,	/*	197		*/
	[__NR_lchown32]			= 3,	/*	198		*/
	[__NR_getuid32]			= 0,	/*	199		*/
	[__NR_getgid32]			= 0,	/*	200		*/
	[__NR_geteuid32]		= 0,	/*	201		*/
	[__NR_getegid32]		= 0,	/*	202		*/
	[__NR_setreuid32]		= 2,	/*	203		*/
	[__NR_setregid32]		= 2,	/*	204		*/
	[__NR_getgroups32]		= 2,	/*	205		*/
	[__NR_setgroups32]		= 2,	/*	206		*/
	[__NR_fchown32]			= 3,	/*	207		*/
	[__NR_setresuid32]		= 3,	/*	208		*/
	[__NR_getresuid32]		= 3,	/*	209		*/
	[__NR_setresgid32]		= 3,	/*	210		*/
	[__NR_getresgid32]		= 3,	/*	211		*/
	[__NR_chown32]			= 3,	/*	212		*/
	[__NR_setuid32]			= 1,	/*	213		*/
	[__NR_setgid32]			= 1,	/*	214		*/
	[__NR_setfsuid32]		= 1,	/*	215		*/
	[__NR_setfsgid32]		= 1,	/*	216		*/
	[__NR_pivot_root]		= 2,	/*	217		*/
	[__NR_mincore]			= 3,	/*	218		*/
	[__NR_madvise]			= 3,	/*	219		*/
	[__NR_getdents64]		= 3,	/*	220		*/
	[__NR_fcntl64]			= 3,	/*	221		*/
	[__NR_tkill]			= 3,	/*	222		*/
	[__NR_statfs64]			= 2,	/*	223		*/
	[__NR_fstatfs64]		= 2,	/*	224		*/
	[__NR_vserver]			= 3,	/*	225		*/
};



void syscall_handler(struct pt_regs *regs, void *excep_info)
{
	unsigned int sc_number;
	unsigned int *user_ap;
	unsigned int nr_args;

	sc_number = *(unsigned int *)(excep_info);

	/*
	 * Check if the called syscall is known at all and that it isn't
	 * a no-longer supported legacy syscall.
	 */
	if (unlikely (sc_number > __NR_last_syscall ||
				syscall_num_args[sc_number] == -1)) {
		printk (KERN_DEBUG "Syscall %d out of range or not "
				"implemented.\n", sc_number);
		printk (KERN_DEBUG "Please report to "
				"linux-vax@solar.physics.montana.edu\n");
		regs->r0 = -ENOSYS;
		return;
	}

	/* Syscall arguments */
	user_ap = (unsigned int *)(regs->ap);

	if (likely (regs->psl.prevmode == PSL_MODE_USER)) {
		/*
		 * User Mode Syscall Handling - check access to arguments.
		 */

		if (user_ap >= (unsigned int *)0x80000000) {
			regs->r0 = -EFAULT;
			return;
		}

		/*
		 * We don't need to deal with the case where AP + nr_args*4
		 * reaches up into S0 space because we've got a guard page
		 * at 0x80000000 that will cause an exception in the movc3
		 * below that copies the argument list.
		 */
		if (get_user(nr_args, user_ap)) {
			regs->r0 = -EFAULT;
			return;
		}

		/*
		 * The SP value in the pt_regs structure should really
		 * be the user stack pointer, not the kernel stack pointer
		 */
		regs->sp = __mfpr(PR_USP);
	} else {
		/*
		 * Kernel Mode Syscall Handling - no need to check access to arguments.
		 */
		nr_args = *user_ap;
	}

#ifdef CONFIG_DEBUG_VAX_CHECK_CHMx_ARGS
	/*
	 * Check number of syscall arguments
	 */
	if (unlikely (syscall_num_args[sc_number] != nr_args)) {
		printk (KERN_DEBUG "Stack mismatch (should=%d, caller=%d) on syscall %d\n",
				syscall_num_args[sc_number], nr_args, sc_number);
#ifdef CONFIG_DEBUG_VAX_CHECK_CHMx_ARGS_ABORT
		regs->r0 = -EFAULT;
		return;
#endif /* CONFIG_DEBUG_VAX_CHECK_CHMx_ARGS_ABORT */
	}
#endif /* CONFIG_DEBUG_VAX_CHECK_CHMx_ARGS */

	/*
	 * We pass all the user-supplied args plus the pointer to the
	 * regs to the syscall function.  If the syscall is implemented
	 * in the core kernel, then it will ignore the additional
	 * argument.
	 */
	__asm__(
	"	pushl %1		\n"
	"	subl2 %2,%%sp		\n"
	"1:	movc3 %2,4(%4),(%%sp)	\n"
	"	calls %3, %5		\n"
	"	brb 3f			\n"
	"2:	movl %6, %%r0		\n"
	"3:	movl %%r0, %0		\n"
	".section ex_table,\"a\"	\n"
	".align 2			\n"
	".long 1b, 2b			\n"
	".text				\n"
	: "=g"(regs->r0)			/* 0 - syscall return value */
	: "g"(regs),				/* 1 - regs ptr */
	  "g"(nr_args * 4),			/* 2 - number of syscall argument bytes to copy */
	  "g"(nr_args + 1),			/* 3 - number of syscall arguments + explicit "regs" ptr*/
	  "r"(user_ap),				/* 4 - source for syscall arguments */
	  "g"(*sys_call_table[sc_number]),	/* 5 - syscall function ptr */
	  "g"(-EFAULT)				/* 6 - Return -EFAULT if calling the syscall failed */
	: "r0", "r1", "r2", "r3", "r4", "r5");

//	printk("syscall %d returned %ld (0x%08lx)\n", sc_number, regs->r0, regs->r0);

	return;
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
                ret = do_shmat (first, (char *) ptr, second, &raddr);
                if (ret)
                        return ret;
                return put_user (raddr, (ulong *) third);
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
