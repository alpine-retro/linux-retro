#ifndef _VAX_IPC_H
#define _VAX_IPC_H

/*
 *  $Id$
 *
 *  VAX version
 *
 *  Derived from "include/asm-s390/ipc.h"
 */

#define SEMOP	1
#define SEMGET	2
#define SEMCTL	3
#define MSGSND	11
#define MSGRCV	12
#define MSGGET	13
#define MSGCTL	14
#define SHMAT	21
#define SHMDT	22
#define SHMGET	23
#define SHMCTL	24

/* Used by the DIPC package, try and avoid reusing it */
#define DIPC	25

#endif /* _VAX_IPC_H */
