/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbkioctl.h - The interface between the neobox kernel driver
 * (nbkrnl.sys) and the applets. The driver and the programs both
 * include this file. Include <windows.h> and <winioctl.h> (programs)
 * or <ntddk.h> (the driver) first.
 *
 * All structures have the same layout in 32-bit and 64-bit code, so
 * that a 32-bit neobox.exe can use the 64-bit driver.
 */
#ifndef NB_KIOCTL_H
#define NB_KIOCTL_H

#define NBK_DEVICE_NAME L"\\Device\\nbkrnl"
#define NBK_LINK_NAME L"\\DosDevices\\nbkrnl"
#define NBK_WIN32_NAME "\\\\.\\nbkrnl"
#define NBK_SERVICE "nbkrnl"
#define NBK_VERSION 1

#define NBK_IOCTL(n) CTL_CODE(0x8E42, 0x800 + (n), METHOD_BUFFERED, FILE_ANY_ACCESS)

/* Out: struct nbk_version. */
#define IOCTL_NBK_VERSION NBK_IOCTL(0)
/* In: struct nbk_msr_in. Out: struct nbk_msr_out. */
#define IOCTL_NBK_READ_MSR NBK_IOCTL(1)
/* In: struct nbk_fault. Out: none. */
#define IOCTL_NBK_FAULT NBK_IOCTL(2)
/* In: struct nbk_leak. Out: struct nbk_leak (the total). */
#define IOCTL_NBK_LEAK NBK_IOCTL(3)
/* In: struct nbk_monitor. Out: none. */
#define IOCTL_NBK_MONITOR NBK_IOCTL(4)
/* Out: struct nbk_event array. Returns the bytes of the events. */
#define IOCTL_NBK_READ_EVENTS NBK_IOCTL(5)

/* The version data of the driver. */
struct nbk_version {
    unsigned long version;   /* NBK_VERSION. */
    unsigned long pointer;   /* 4 or 8: the pointer size of the driver. */
    unsigned long features;  /* NBK_FEATURE_* bits. */
    unsigned long reserved;
};

#define NBK_FEATURE_PROCESS 0x01  /* Process start and exit events. */
#define NBK_FEATURE_IMAGE 0x02    /* Image load events. */
#define NBK_FEATURE_REGISTRY 0x04 /* Registry events (XP and later). */
#define NBK_FEATURE_THREAD 0x08   /* Thread start and exit events. */

/* Read one model-specific register on one processor. */
struct nbk_msr_in {
    unsigned long msr;
    unsigned long cpu; /* Logical processor number, 0 to 63. */
};

/* The value of the register. */
struct nbk_msr_out {
    unsigned long lo, hi;
    unsigned long status; /* 0, or an NTSTATUS. */
    unsigned long reserved;
};

/* The faults of notmyfault. */
#define NBK_FAULT_BUGCHECK 1   /* KeBugCheckEx(0xE2, MANUALLY_INITIATED_CRASH). */
#define NBK_FAULT_IRQL 2       /* An invalid address at DISPATCH_LEVEL (0xD1). */
#define NBK_FAULT_HANG 3       /* Spin for ever at DISPATCH_LEVEL on one processor. */
#define NBK_FAULT_STACK 4      /* Use all of the kernel stack (0x7F). */

/* A fault request. */
struct nbk_fault {
    unsigned long kind;
    unsigned long confirm; /* Must be 0x4E424F58 ("NBOX"). */
};

#define NBK_CONFIRM 0x4E424F58UL

/* A pool leak request: allocate "megabytes" MB, or free all (0). */
struct nbk_leak {
    unsigned long paged;     /* 1: paged pool, 0: nonpaged pool. */
    unsigned long megabytes; /* 0: free all leaked pool. */
    unsigned long total_paged_mb, total_nonpaged_mb; /* Out. */
};

/* Start (events != 0) or stop the event monitor. */
struct nbk_monitor {
    unsigned long events; /* NBK_FEATURE_* bits, or 0 to stop. */
    unsigned long reserved;
};

/* The kinds of events. */
#define NBK_EV_PROCESS_START 1
#define NBK_EV_PROCESS_EXIT 2
#define NBK_EV_THREAD_START 3
#define NBK_EV_THREAD_EXIT 4
#define NBK_EV_IMAGE_LOAD 5
#define NBK_EV_REG_SET_VALUE 6
#define NBK_EV_REG_DELETE_VALUE 7
#define NBK_EV_REG_CREATE_KEY 8
#define NBK_EV_REG_DELETE_KEY 9
#define NBK_EV_LOST 10 /* "pid" has the number of lost events. */

#define NBK_TEXT 260

/* One event. The size is 8 + 4 * 6 + 2 * NBK_TEXT = 552 bytes. */
struct nbk_event {
    unsigned long time_lo, time_hi; /* System time, 100 ns since 1601. */
    unsigned long kind;
    unsigned long pid;      /* The process. */
    unsigned long ppid;     /* The parent (process start). */
    unsigned long tid;      /* The thread (thread events), or the thread that acted. */
    unsigned long extra;    /* The image base (low 32 bits), or 0. */
    unsigned long reserved;
    unsigned short text[NBK_TEXT]; /* UTF-16, with a 0: an image or registry path. */
};

#endif
