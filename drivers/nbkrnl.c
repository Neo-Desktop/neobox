/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbkrnl.c - The neobox kernel driver (nbkrnl.sys).
 *
 * The driver gives the applets the functions that need kernel mode:
 *   - Read the temperature and clock registers (MSRs) of the processors
 *     ("sensors -k").
 *   - Stop the system on purpose, hang a processor or leak pool, to
 *     test crash dumps and monitoring ("notmyfault").
 *   - Record process, thread, image and registry events ("kmon").
 *
 * Only a program that has the load-driver privilege (an administrator)
 * can open the device. The driver operates on Windows 2000 and later.
 * It finds the functions of later versions at run time. Refer to
 * nbkioctl.h for the interface.
 */
#include <ntddk.h>

#include "nbkioctl.h"

#define NBK_TAG 0x206B624EUL /* "Nbk " in pool tag views. */
#define NBK_RING 2048
#define NBK_REG_NAME 1024

/* Structured exception handling needs clang-retro (-fms-extensions). */
#if defined(__clang__)
#define NBK_TRY __try
#define NBK_EXCEPT __except (EXCEPTION_EXECUTE_HANDLER)
#else
#define NBK_TRY if (1)
#define NBK_EXCEPT else
#endif

/* The functions of Windows XP and later that the driver finds at run time. */
typedef NTSTATUS(NTAPI *nbk_cm_register_fn)(PVOID, PVOID, PLARGE_INTEGER);
typedef NTSTATUS(NTAPI *nbk_cm_unregister_fn)(LARGE_INTEGER);
typedef NTSTATUS(NTAPI *nbk_remove_image_fn)(PVOID);
typedef NTSTATUS(NTAPI *nbk_remove_thread_fn)(PVOID);

NTSYSAPI NTSTATUS NTAPI ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION Info,
                                          ULONG Length, PULONG ReturnLength);

/* The first field of the registry callback data of the classes that the driver uses. */
struct nbk_reg_object {
    PVOID object;
    PUNICODE_STRING value_name;
};

/* The registry notification classes (REG_NOTIFY_CLASS) that the driver uses. */
#define NBK_REG_DELETE_KEY 0
#define NBK_REG_SET_VALUE 1
#define NBK_REG_DELETE_VALUE 2
#define NBK_REG_PRE_CREATE_KEY 10
#define NBK_REG_PRE_CREATE_KEY_EX 26

/* One leaked pool block. */
struct nbk_leak_block {
    struct nbk_leak_block *next;
    PVOID block;
    ULONG paged;
};

/* The state of the driver. */
static struct {
    PDEVICE_OBJECT device;
    KSPIN_LOCK lock;
    struct nbk_event *ring; /* NBK_RING events, or NULL when the monitor is off. */
    ULONG head, count, lost;
    ULONG events;           /* The NBK_FEATURE_* bits that are on. */
    PFILE_OBJECT owner;     /* The open device of the program that started the monitor. */
    BOOLEAN process_on, thread_on, image_on, registry_on;
    LARGE_INTEGER cookie;
    nbk_cm_register_fn cm_register;
    nbk_cm_unregister_fn cm_unregister;
    nbk_remove_image_fn remove_image;
    nbk_remove_thread_fn remove_thread;
    FAST_MUTEX leak_mutex;
    struct nbk_leak_block *leaks;
    ULONG leak_mb[2];       /* [0] nonpaged, [1] paged. */
    ULONG_PTR null_page;    /* Always 0: the address of the IRQL fault. */
} nbk;

/*
 * Finds an exported kernel function by name. Returns NULL if this
 * version of Windows does not have it.
 */
static PVOID nbk_routine(PCWSTR name)
{
    UNICODE_STRING u;

    RtlInitUnicodeString(&u, name);
    return MmGetSystemRoutineAddress(&u);
}

/*
 * Copies a counted UTF-16 string into an event text, with a 0 at the
 * end. The function cuts a long string.
 */
static void nbk_copy_text(unsigned short *dst, const WCHAR *src, ULONG bytes)
{
    ULONG n = bytes / sizeof(WCHAR), i;

    if (n >= NBK_TEXT)
        n = NBK_TEXT - 1;
    for (i = 0; i < n; i++)
        dst[i] = src[i];
    dst[n] = 0;
}

/*
 * Adds an event to the ring. The oldest event is lost if the ring is
 * full. text can be NULL.
 */
static void nbk_add(ULONG kind, ULONG pid, ULONG ppid, ULONG tid, ULONG extra,
                    const WCHAR *text, ULONG text_bytes)
{
    struct nbk_event *e;
    LARGE_INTEGER now;
    KIRQL old;

    KeQuerySystemTime(&now);
    KeAcquireSpinLock(&nbk.lock, &old);
    if (nbk.ring == NULL) {
        KeReleaseSpinLock(&nbk.lock, old);
        return;
    }
    if (nbk.count == NBK_RING) {
        nbk.head = (nbk.head + 1) % NBK_RING;
        nbk.count--;
        nbk.lost++;
    }
    e = &nbk.ring[(nbk.head + nbk.count) % NBK_RING];
    nbk.count++;
    e->time_lo = now.LowPart;
    e->time_hi = (ULONG)now.HighPart;
    e->kind = kind;
    e->pid = pid;
    e->ppid = ppid;
    e->tid = tid;
    e->extra = extra;
    e->reserved = 0;
    e->text[0] = 0;
    if (text != NULL)
        nbk_copy_text(e->text, text, text_bytes);
    KeReleaseSpinLock(&nbk.lock, old);
}

/*
 * Process notify routine: a process starts or exits.
 */
static VOID NTAPI nbk_process_cb(HANDLE parent, HANDLE pid, BOOLEAN create)
{
    nbk_add(create ? NBK_EV_PROCESS_START : NBK_EV_PROCESS_EXIT, (ULONG)(ULONG_PTR)pid,
            (ULONG)(ULONG_PTR)parent, (ULONG)(ULONG_PTR)PsGetCurrentThreadId(), 0, NULL, 0);
}

/*
 * Thread notify routine: a thread starts or exits.
 */
static VOID NTAPI nbk_thread_cb(HANDLE pid, HANDLE tid, BOOLEAN create)
{
    nbk_add(create ? NBK_EV_THREAD_START : NBK_EV_THREAD_EXIT, (ULONG)(ULONG_PTR)pid, 0,
            (ULONG)(ULONG_PTR)tid, 0, NULL, 0);
}

/*
 * Image notify routine: a program, a DLL or a driver loads.
 */
static VOID NTAPI nbk_image_cb(PUNICODE_STRING name, HANDLE pid, PIMAGE_INFO info)
{
    nbk_add(NBK_EV_IMAGE_LOAD, (ULONG)(ULONG_PTR)pid, 0, (ULONG)(ULONG_PTR)PsGetCurrentThreadId(),
            info != NULL ? (ULONG)(ULONG_PTR)info->ImageBase : 0,
            name != NULL ? name->Buffer : NULL, name != NULL ? name->Length : 0);
}

/*
 * Writes the name of a registry key object, a backslash and the value
 * name into buf (WCHARs, NBK_REG_NAME). Returns the length in bytes.
 */
static ULONG nbk_key_name(PVOID object, PUNICODE_STRING value, WCHAR *buf)
{
    UCHAR info[sizeof(OBJECT_NAME_INFORMATION) + NBK_REG_NAME * sizeof(WCHAR)];
    POBJECT_NAME_INFORMATION oni = (POBJECT_NAME_INFORMATION)info;
    ULONG ret = 0, len = 0, i;

    if (object != NULL &&
        NT_SUCCESS(ObQueryNameString(object, oni, sizeof info, &ret)) && oni->Name.Buffer != NULL) {
        len = oni->Name.Length / sizeof(WCHAR);
        if (len > NBK_TEXT - 1)
            len = NBK_TEXT - 1;
        RtlCopyMemory(buf, oni->Name.Buffer, len * sizeof(WCHAR));
    }
    if (value != NULL && value->Buffer != NULL && len + 1 < NBK_TEXT - 1) {
        buf[len++] = L'\\';
        for (i = 0; i < value->Length / sizeof(WCHAR) && len < NBK_TEXT - 1; i++)
            buf[len++] = value->Buffer[i];
    }
    return len * sizeof(WCHAR);
}

/*
 * Registry callback: records value changes, value and key deletes and
 * key creates. Always lets the operation continue.
 */
static NTSTATUS NTAPI nbk_registry_cb(PVOID context, PVOID arg1, PVOID arg2)
{
    ULONG cls = (ULONG)(ULONG_PTR)arg1, kind = 0, len = 0;
    struct nbk_reg_object *info = (struct nbk_reg_object *)arg2;
    WCHAR *name;

    UNREFERENCED_PARAMETER(context);
    if (info == NULL || KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_SUCCESS;
    switch (cls) {
    case NBK_REG_SET_VALUE: kind = NBK_EV_REG_SET_VALUE; break;
    case NBK_REG_DELETE_VALUE: kind = NBK_EV_REG_DELETE_VALUE; break;
    case NBK_REG_DELETE_KEY: kind = NBK_EV_REG_DELETE_KEY; break;
    case NBK_REG_PRE_CREATE_KEY:
    case NBK_REG_PRE_CREATE_KEY_EX: kind = NBK_EV_REG_CREATE_KEY; break;
    default: return STATUS_SUCCESS;
    }
    name = (WCHAR *)ExAllocatePoolWithTag(PagedPool, NBK_TEXT * sizeof(WCHAR), NBK_TAG);
    if (name == NULL)
        return STATUS_SUCCESS;
    if (kind == NBK_EV_REG_CREATE_KEY) {
        /* The first field is the name of the new key (CompleteName). */
        PUNICODE_STRING complete = *(PUNICODE_STRING *)arg2;
        if (complete != NULL && complete->Buffer != NULL) {
            len = complete->Length;
            if (len > (NBK_TEXT - 1) * sizeof(WCHAR))
                len = (NBK_TEXT - 1) * sizeof(WCHAR);
            RtlCopyMemory(name, complete->Buffer, len);
        }
    } else {
        len = nbk_key_name(info->object, kind == NBK_EV_REG_DELETE_KEY ? NULL : info->value_name,
                           name);
    }
    nbk_add(kind, (ULONG)(ULONG_PTR)PsGetCurrentProcessId(), 0,
            (ULONG)(ULONG_PTR)PsGetCurrentThreadId(), 0, name, len);
    ExFreePoolWithTag(name, NBK_TAG);
    return STATUS_SUCCESS;
}

/*
 * Stops the event monitor: removes the callbacks and frees the ring.
 */
static void nbk_monitor_stop(void)
{
    struct nbk_event *ring;
    KIRQL old;

    if (nbk.process_on) {
        PsSetCreateProcessNotifyRoutine(nbk_process_cb, TRUE);
        nbk.process_on = FALSE;
    }
    if (nbk.thread_on) {
        nbk.remove_thread((PVOID)nbk_thread_cb);
        nbk.thread_on = FALSE;
    }
    if (nbk.image_on) {
        nbk.remove_image((PVOID)nbk_image_cb);
        nbk.image_on = FALSE;
    }
    if (nbk.registry_on) {
        nbk.cm_unregister(nbk.cookie);
        nbk.registry_on = FALSE;
    }
    KeAcquireSpinLock(&nbk.lock, &old);
    ring = nbk.ring;
    nbk.ring = NULL;
    nbk.head = nbk.count = nbk.lost = 0;
    nbk.events = 0;
    KeReleaseSpinLock(&nbk.lock, old);
    if (ring != NULL)
        ExFreePoolWithTag(ring, NBK_TAG);
}

/*
 * Starts the event monitor with the events in the NBK_FEATURE_* bits.
 * The driver uses only the events that this Windows can also stop.
 */
static NTSTATUS nbk_monitor_start(ULONG events)
{
    struct nbk_event *ring;
    KIRQL old;

    nbk_monitor_stop();
    ring = (struct nbk_event *)ExAllocatePoolWithTag(NonPagedPool, NBK_RING * sizeof *ring,
                                                     NBK_TAG);
    if (ring == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    KeAcquireSpinLock(&nbk.lock, &old);
    nbk.ring = ring;
    nbk.head = nbk.count = nbk.lost = 0;
    KeReleaseSpinLock(&nbk.lock, old);
    if ((events & NBK_FEATURE_PROCESS) &&
        NT_SUCCESS(PsSetCreateProcessNotifyRoutine(nbk_process_cb, FALSE)))
        nbk.process_on = TRUE;
    if ((events & NBK_FEATURE_THREAD) && nbk.remove_thread != NULL &&
        NT_SUCCESS(PsSetCreateThreadNotifyRoutine(nbk_thread_cb)))
        nbk.thread_on = TRUE;
    if ((events & NBK_FEATURE_IMAGE) && nbk.remove_image != NULL &&
        NT_SUCCESS(PsSetLoadImageNotifyRoutine(nbk_image_cb)))
        nbk.image_on = TRUE;
    if ((events & NBK_FEATURE_REGISTRY) && nbk.cm_register != NULL &&
        NT_SUCCESS(nbk.cm_register((PVOID)nbk_registry_cb, NULL, &nbk.cookie)))
        nbk.registry_on = TRUE;
    nbk.events = (nbk.process_on ? NBK_FEATURE_PROCESS : 0) |
                 (nbk.thread_on ? NBK_FEATURE_THREAD : 0) |
                 (nbk.image_on ? NBK_FEATURE_IMAGE : 0) |
                 (nbk.registry_on ? NBK_FEATURE_REGISTRY : 0);
    return STATUS_SUCCESS;
}

/*
 * Copies the waiting events into out (size bytes) and removes them
 * from the ring. A "lost" event comes first if the ring was full.
 * Returns the number of bytes.
 */
static ULONG nbk_read_events(struct nbk_event *out, ULONG size)
{
    ULONG max = size / sizeof *out, n = 0;
    KIRQL old;

    KeAcquireSpinLock(&nbk.lock, &old);
    if (nbk.ring != NULL && nbk.lost != 0 && n < max) {
        RtlZeroMemory(&out[n], sizeof out[n]);
        out[n].kind = NBK_EV_LOST;
        out[n].pid = nbk.lost;
        nbk.lost = 0;
        n++;
    }
    while (nbk.ring != NULL && nbk.count > 0 && n < max) {
        out[n++] = nbk.ring[nbk.head];
        nbk.head = (nbk.head + 1) % NBK_RING;
        nbk.count--;
    }
    KeReleaseSpinLock(&nbk.lock, old);
    return n * sizeof *out;
}

/*
 * Reads an MSR with the RDMSR instruction.
 */
static ULONGLONG nbk_rdmsr(ULONG msr)
{
    ULONG lo, hi;
    __asm__ __volatile__("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((ULONGLONG)hi << 32) | lo;
}

/*
 * Runs CPUID with leaf in EAX and returns EAX, EBX, ECX and EDX in r.
 */
static void nbk_cpuid(ULONG leaf, ULONG r[4])
{
    __asm__ __volatile__("cpuid" : "=a"(r[0]), "=b"(r[1]), "=c"(r[2]), "=d"(r[3]) : "a"(leaf), "c"(0));
}

/*
 * Returns TRUE if the processor has the MSR. The driver reads only the
 * temperature and clock registers of Intel processors.
 */
static BOOLEAN nbk_msr_allowed(ULONG msr)
{
    ULONG r[4], max;

    nbk_cpuid(0, r);
    max = r[0];
    /* "GenuineIntel": EBX, EDX, ECX. */
    if (r[1] != 0x756E6547 || r[3] != 0x49656E69 || r[2] != 0x6C65746E || max < 6)
        return FALSE;
    nbk_cpuid(6, r);
    switch (msr) {
    case 0x19C: return (r[0] & 0x01) != 0;      /* IA32_THERM_STATUS: digital sensor. */
    case 0x1B1: return (r[0] & 0x40) != 0;      /* IA32_PACKAGE_THERM_STATUS. */
    case 0x1A2: return (r[0] & 0x01) != 0;      /* MSR_TEMPERATURE_TARGET (TjMax). */
    case 0x198: return TRUE;                    /* IA32_PERF_STATUS. */
    default: return FALSE;
    }
}

/*
 * Reads one allowed MSR on one processor.
 */
static NTSTATUS nbk_read_msr(const struct nbk_msr_in *in, struct nbk_msr_out *out)
{
    KAFFINITY mask;
    ULONGLONG v = 0;
    NTSTATUS st = STATUS_SUCCESS;

    if (in->cpu >= sizeof(KAFFINITY) * 8)
        return STATUS_INVALID_PARAMETER;
    mask = (KAFFINITY)1 << in->cpu;
    if ((KeQueryActiveProcessors() & mask) == 0)
        return STATUS_INVALID_PARAMETER;
    KeSetSystemAffinityThread(mask);
    if (!nbk_msr_allowed(in->msr)) {
        st = STATUS_NOT_SUPPORTED;
    } else {
        NBK_TRY { v = nbk_rdmsr(in->msr); }
        NBK_EXCEPT { st = STATUS_NOT_SUPPORTED; }
    }
    KeRevertToUserAffinityThread();
    out->lo = (ULONG)v;
    out->hi = (ULONG)(v >> 32);
    out->status = (ULONG)st;
    out->reserved = 0;
    return STATUS_SUCCESS;
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winfinite-recursion"
/*
 * Uses the kernel stack until the system stops (bug check 0x7F). The
 * array and the return value keep the compiler from removing the
 * recursion.
 */
static ULONG nbk_recurse(ULONG depth)
{
    volatile UCHAR pad[1024];
    pad[depth % sizeof pad] = (UCHAR)depth;
    return nbk_recurse(depth + 1) + pad[(depth + 1) % sizeof pad];
}
#pragma GCC diagnostic pop

/*
 * Makes the fault that the caller asked for. Returns only for an
 * unknown kind.
 */
static NTSTATUS nbk_fault(const struct nbk_fault *f)
{
    KIRQL old;

    if (f->confirm != NBK_CONFIRM)
        return STATUS_ACCESS_DENIED;
    switch (f->kind) {
    case NBK_FAULT_BUGCHECK:
        KeBugCheckEx(0xE2 /* MANUALLY_INITIATED_CRASH */, 0x4E424F58, 0, 0, 0);
        break;
    case NBK_FAULT_IRQL:
        KeRaiseIrql(DISPATCH_LEVEL, &old);
        *(volatile ULONG *)(nbk.null_page + 0x10) = 0;
        KeLowerIrql(old);
        break;
    case NBK_FAULT_HANG:
        KeRaiseIrql(DISPATCH_LEVEL, &old);
        for (;;)
            ;
    case NBK_FAULT_STACK:
        return (NTSTATUS)nbk_recurse(0);
    }
    return STATUS_INVALID_PARAMETER;
}

/*
 * Allocates (megabytes != 0) or frees all leaked pool.
 */
static NTSTATUS nbk_leak(struct nbk_leak *l)
{
    ULONG i;
    NTSTATUS st = STATUS_SUCCESS;

    ExAcquireFastMutex(&nbk.leak_mutex);
    if (l->megabytes == 0) {
        while (nbk.leaks != NULL) {
            struct nbk_leak_block *b = nbk.leaks;
            nbk.leaks = b->next;
            ExFreePoolWithTag(b->block, NBK_TAG);
            ExFreePoolWithTag(b, NBK_TAG);
        }
        nbk.leak_mb[0] = nbk.leak_mb[1] = 0;
    }
    for (i = 0; i < l->megabytes; i++) {
        struct nbk_leak_block *b = (struct nbk_leak_block *)ExAllocatePoolWithTag(
            NonPagedPool, sizeof *b, NBK_TAG);
        if (b == NULL) {
            st = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        b->paged = l->paged ? 1 : 0;
        b->block = ExAllocatePoolWithTag(l->paged ? PagedPool : NonPagedPool, 1024 * 1024, NBK_TAG);
        if (b->block == NULL) {
            ExFreePoolWithTag(b, NBK_TAG);
            st = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }
        b->next = nbk.leaks;
        nbk.leaks = b;
        nbk.leak_mb[b->paged]++;
    }
    l->total_nonpaged_mb = nbk.leak_mb[0];
    l->total_paged_mb = nbk.leak_mb[1];
    ExReleaseFastMutex(&nbk.leak_mutex);
    return st;
}

/*
 * IRP_MJ_CREATE and IRP_MJ_CLOSE. A create needs the load-driver
 * privilege, so that only administrators can use the driver.
 */
static NTSTATUS NTAPI nbk_create_close(PDEVICE_OBJECT dev, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS st = STATUS_SUCCESS;

    UNREFERENCED_PARAMETER(dev);
    if (sp->MajorFunction == IRP_MJ_CREATE) {
        LUID load_driver = {10 /* SE_LOAD_DRIVER_PRIVILEGE */, 0};
        if (!SeSinglePrivilegeCheck(load_driver, irp->RequestorMode))
            st = STATUS_PRIVILEGE_NOT_HELD;
    } else if (sp->MajorFunction == IRP_MJ_CLEANUP && sp->FileObject == nbk.owner) {
        /* The monitor stops when its program closes the device. */
        nbk_monitor_stop();
        nbk.owner = NULL;
    }
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

/*
 * IRP_MJ_DEVICE_CONTROL: the IOCTL_NBK_* requests.
 */
static NTSTATUS NTAPI nbk_control(PDEVICE_OBJECT dev, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG in = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID buf = irp->AssociatedIrp.SystemBuffer;
    ULONG_PTR info = 0;
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;

    UNREFERENCED_PARAMETER(dev);
    switch (code) {
    case IOCTL_NBK_VERSION:
        if (out >= sizeof(struct nbk_version)) {
            struct nbk_version *v = (struct nbk_version *)buf;
            v->version = NBK_VERSION;
            v->pointer = sizeof(PVOID);
            v->features = NBK_FEATURE_PROCESS | (nbk.remove_image ? NBK_FEATURE_IMAGE : 0) |
                          (nbk.remove_thread ? NBK_FEATURE_THREAD : 0) |
                          (nbk.cm_register ? NBK_FEATURE_REGISTRY : 0);
            v->reserved = nbk.events;
            info = sizeof *v;
            st = STATUS_SUCCESS;
        } else
            st = STATUS_BUFFER_TOO_SMALL;
        break;
    case IOCTL_NBK_READ_MSR:
        if (in >= sizeof(struct nbk_msr_in) && out >= sizeof(struct nbk_msr_out)) {
            struct nbk_msr_in req = *(struct nbk_msr_in *)buf;
            st = nbk_read_msr(&req, (struct nbk_msr_out *)buf);
            info = NT_SUCCESS(st) ? sizeof(struct nbk_msr_out) : 0;
        } else
            st = STATUS_BUFFER_TOO_SMALL;
        break;
    case IOCTL_NBK_FAULT:
        st = in >= sizeof(struct nbk_fault) ? nbk_fault((struct nbk_fault *)buf)
                                            : STATUS_BUFFER_TOO_SMALL;
        break;
    case IOCTL_NBK_LEAK:
        if (in >= sizeof(struct nbk_leak) && out >= sizeof(struct nbk_leak)) {
            st = nbk_leak((struct nbk_leak *)buf);
            info = sizeof(struct nbk_leak);
        } else
            st = STATUS_BUFFER_TOO_SMALL;
        break;
    case IOCTL_NBK_MONITOR:
        if (in >= sizeof(struct nbk_monitor)) {
            ULONG ev = ((struct nbk_monitor *)buf)->events;
            if (ev == 0) {
                nbk_monitor_stop();
                st = STATUS_SUCCESS;
            } else {
                st = nbk_monitor_start(ev);
                nbk.owner = sp->FileObject;
            }
        } else
            st = STATUS_BUFFER_TOO_SMALL;
        break;
    case IOCTL_NBK_READ_EVENTS:
        info = nbk_read_events((struct nbk_event *)buf, out);
        st = STATUS_SUCCESS;
        break;
    }
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

/*
 * Unload routine: stops the monitor, frees the leaked pool and removes
 * the device.
 */
static VOID NTAPI nbk_unload(PDRIVER_OBJECT drv)
{
    UNICODE_STRING link;
    struct nbk_leak free_all;

    UNREFERENCED_PARAMETER(drv);
    nbk_monitor_stop();
    RtlZeroMemory(&free_all, sizeof free_all);
    nbk_leak(&free_all);
    RtlInitUnicodeString(&link, NBK_LINK_NAME);
    IoDeleteSymbolicLink(&link);
    IoDeleteDevice(nbk.device);
}

/*
 * Entry point of the driver: makes the device and its Win32 name.
 */
NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING path)
{
    UNICODE_STRING name, link;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(path);
    RtlZeroMemory(&nbk, sizeof nbk);
    KeInitializeSpinLock(&nbk.lock);
    ExInitializeFastMutex(&nbk.leak_mutex);
    nbk.cm_register = (nbk_cm_register_fn)nbk_routine(L"CmRegisterCallback");
    nbk.cm_unregister = (nbk_cm_unregister_fn)nbk_routine(L"CmUnRegisterCallback");
    if (nbk.cm_unregister == NULL)
        nbk.cm_register = NULL;
    nbk.remove_image = (nbk_remove_image_fn)nbk_routine(L"PsRemoveLoadImageNotifyRoutine");
    nbk.remove_thread = (nbk_remove_thread_fn)nbk_routine(L"PsRemoveCreateThreadNotifyRoutine");

    RtlInitUnicodeString(&name, NBK_DEVICE_NAME);
    st = IoCreateDevice(drv, 0, &name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE,
                        &nbk.device);
    if (!NT_SUCCESS(st))
        return st;
    RtlInitUnicodeString(&link, NBK_LINK_NAME);
    st = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(st)) {
        IoDeleteDevice(nbk.device);
        return st;
    }
    drv->MajorFunction[IRP_MJ_CREATE] = nbk_create_close;
    drv->MajorFunction[IRP_MJ_CLOSE] = nbk_create_close;
    drv->MajorFunction[IRP_MJ_CLEANUP] = nbk_create_close;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = nbk_control;
    drv->DriverUnload = nbk_unload;
    return STATUS_SUCCESS;
}
