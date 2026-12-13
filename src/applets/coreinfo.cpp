/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * coreinfo.cpp - The "coreinfo" applet. Shows the processor, its
 * features, and the cores and caches.
 *
 * The functions are the same as those of Coreinfo.
 *
 * Usage: coreinfo [-f] [-c] [-l]
 *   -f  Show only the processor features.
 *   -c  Show only the cores.
 *   -l  Show only the caches.
 * Without options, the applet shows all.
 *
 * The processor data comes from the CPUID instruction. A processor
 * without CPUID (a 386 or an early 486) shows only its type. The cores
 * and caches come from GetLogicalProcessorInformation (Windows XP SP3
 * and later); older versions show the number of processors.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#if defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#define CI_HAVE_CPUID 1
#endif

#include "../applet.h"
#include "../lib/nbutil.h"

/* One feature bit of a CPUID register. */
struct ci_feature {
    const char *name;
    const char *text;
    unsigned leaf;   /* CPUID leaf (EAX input). */
    unsigned reg;    /* 1 = EBX, 2 = ECX, 3 = EDX. */
    unsigned bit;
};

/* The features that the applet shows, as Coreinfo shows them. */
static const struct ci_feature ci_features[] = {
    {"FPU", "Implements i387 floating point instructions", 1, 3, 0},
    {"TSC", "Supports RDTSC instruction", 1, 3, 4},
    {"PAE", "Supports > 32-bit physical addresses", 1, 3, 6},
    {"CX8", "Supports CMPXCHG8B instruction", 1, 3, 8},
    {"APIC", "Has an on-chip APIC", 1, 3, 9},
    {"CMOV", "Supports CMOVcc instructions", 1, 3, 15},
    {"MMX", "Supports MMX instruction set", 1, 3, 23},
    {"FXSR", "Supports FXSAVE/FXRSTOR instructions", 1, 3, 24},
    {"SSE", "Supports Streaming SIMD Extensions", 1, 3, 25},
    {"SSE2", "Supports Streaming SIMD Extensions 2", 1, 3, 26},
    {"HTT", "Multicore or hyperthreading", 1, 3, 28},
    {"SSE3", "Supports Streaming SIMD Extensions 3", 1, 2, 0},
    {"PCLMULQDQ", "Supports PCLMULQDQ instruction", 1, 2, 1},
    {"VMX", "Supports Intel hardware-assisted virtualization", 1, 2, 5},
    {"SSSE3", "Supports Supplemental SIMD Extensions 3", 1, 2, 9},
    {"FMA", "Supports FMA extensions using YMM state", 1, 2, 12},
    {"CX16", "Supports CMPXCHG16B instruction", 1, 2, 13},
    {"SSE4.1", "Supports Streaming SIMD Extensions 4.1", 1, 2, 19},
    {"SSE4.2", "Supports Streaming SIMD Extensions 4.2", 1, 2, 20},
    {"POPCNT", "Supports POPCNT instruction", 1, 2, 23},
    {"AES", "Supports AES extensions", 1, 2, 25},
    {"XSAVE", "Supports XSAVE/XRSTOR instructions", 1, 2, 26},
    {"AVX", "Supports AVX instruction extensions", 1, 2, 28},
    {"F16C", "Supports half-precision instruction", 1, 2, 29},
    {"RDRAND", "Supports RDRAND instruction", 1, 2, 30},
    {"HYPERVISOR", "Hypervisor is present", 1, 2, 31},
    {"BMI1", "Supports bit manipulation extensions 1", 7, 1, 3},
    {"AVX2", "Supports AVX2 instruction extensions", 7, 1, 5},
    {"BMI2", "Supports bit manipulation extensions 2", 7, 1, 8},
    {"AVX512F", "Supports AVX-512 Foundation instructions", 7, 1, 16},
    {"RDSEED", "Supports RDSEED instruction", 7, 1, 18},
    {"ADX", "Supports ADCX/ADOX instructions", 7, 1, 19},
    {"SHA", "Supports SHA extensions", 7, 1, 29},
    {"SVM", "Supports AMD hardware-assisted virtualization", 0x80000001u, 2, 2},
    {"LAHF-SAHF", "Supports LAHF/SAHF instructions in 64-bit mode", 0x80000001u, 2, 0},
    {"NX", "Supports no-execute page protection", 0x80000001u, 3, 20},
    {"RDTSCP", "Supports RDTSCP instruction", 0x80000001u, 3, 27},
    {"LM", "Supports 64-bit mode", 0x80000001u, 3, 29},
};

/* GetLogicalProcessorInformation structures (Windows XP SP3 and later). */
struct ci_cache {
    BYTE level, associativity;
    WORD line_size;
    DWORD size;
    DWORD type; /* 0 unified, 1 instruction, 2 data, 3 trace */
};
struct ci_lpi {
    ULONG_PTR mask;
    DWORD relationship; /* 0 core, 1 NUMA node, 2 cache, 3 package */
    union {
        BYTE flags;
        DWORD node;
        struct ci_cache cache;
        ULONGLONG reserved[2];
    } u;
};

/*
 * Writes the usage text to standard error.
 */
static void ci_usage(void)
{
    fprintf(stderr, "Usage: coreinfo [-f] [-c] [-l]\n"
                    "  -f  Show only the processor features.\n"
                    "  -c  Show only the cores.\n"
                    "  -l  Show only the caches.\n");
}

#ifdef CI_HAVE_CPUID
/*
 * Runs CPUID for a leaf and subleaf 0. Writes EAX, EBX, ECX and EDX to
 * r. Returns FALSE if the processor does not have the leaf.
 */
static BOOL ci_cpuid(unsigned leaf, unsigned r[4])
{
    unsigned max = __get_cpuid_max(leaf & 0x80000000u, NULL);
    r[0] = r[1] = r[2] = r[3] = 0;
    if (max == 0 || leaf > max)
        return FALSE;
    __cpuid_count(leaf, 0, r[0], r[1], r[2], r[3]);
    return TRUE;
}
#endif

/*
 * Writes the vendor, name, family, model and stepping of the processor.
 * Returns FALSE if the processor has no CPUID instruction.
 */
static BOOL ci_show_processor(void)
{
#ifdef CI_HAVE_CPUID
    unsigned r[4], family, model;
    char vendor[13], brand[49];
    unsigned i;

    if (!ci_cpuid(0, r)) {
        printf("The processor has no CPUID instruction (386 or early 486).\n");
        return FALSE;
    }
    memcpy(vendor, &r[1], 4);
    memcpy(vendor + 4, &r[3], 4);
    memcpy(vendor + 8, &r[2], 4);
    vendor[12] = '\0';
    brand[0] = '\0';
    if (ci_cpuid(0x80000004u, r)) {
        for (i = 0; i < 3; i++) {
            ci_cpuid(0x80000002u + i, r);
            memcpy(brand + i * 16, r, 16);
        }
        brand[48] = '\0';
    }
    ci_cpuid(1, r);
    family = (r[0] >> 8) & 0xF;
    model = (r[0] >> 4) & 0xF;
    if (family == 0xF)
        family += (r[0] >> 20) & 0xFF;
    if (family == 0x6 || family >= 0xF)
        model += ((r[0] >> 16) & 0xF) << 4;
    {
        const char *b = brand;
        while (*b == ' ')
            b++;
        printf("%s\n", *b ? b : "(no processor name)");
    }
    printf("%s Family %u Model %u Stepping %u, %s\n", nb_is_64bit_os() ? "x64" : "x86",
           family, model, r[0] & 0xF, vendor);
    return TRUE;
#else
    printf("The applet cannot read the processor on this architecture.\n");
    return FALSE;
#endif
}

/*
 * Writes each feature of the processor with "*" (present) or "-".
 */
static void ci_show_features(void)
{
#ifdef CI_HAVE_CPUID
    size_t i;
    printf("\n");
    for (i = 0; i < sizeof ci_features / sizeof ci_features[0]; i++) {
        const struct ci_feature *f = &ci_features[i];
        unsigned r[4];
        BOOL on = ci_cpuid(f->leaf, r) && ((r[f->reg] >> f->bit) & 1);
        printf("%-12s %c  %s\n", f->name, on ? '*' : '-', f->text);
    }
#endif
}

/*
 * Writes a processor mask as a row of "*" and "-", one for each logical
 * processor, as Coreinfo does.
 */
static void ci_mask(ULONG_PTR mask, DWORD count)
{
    DWORD i;
    for (i = 0; i < count && i < sizeof(ULONG_PTR) * 8; i++)
        putchar((mask >> i) & 1 ? '*' : '-');
}

/*
 * Writes the cores, the NUMA nodes and the sockets (cores TRUE), or the
 * caches (cores FALSE). Returns FALSE if Windows cannot give the data.
 */
static BOOL ci_show_topology(BOOL cores)
{
    typedef BOOL(WINAPI * lpi_fn)(struct ci_lpi *, PDWORD);
    lpi_fn lpi = (lpi_fn)(void *)nb_proc("kernel32.dll", "GetLogicalProcessorInformation");
    struct ci_lpi *buf;
    DWORD len = 0, n, i, count;
    SYSTEM_INFO si;
    int core = 0, cache = 0;

    GetSystemInfo(&si);
    count = si.dwNumberOfProcessors;
    if (lpi == NULL) {
        printf("\nLogical processors: %lu\n", (unsigned long)count);
        return FALSE;
    }
    lpi(NULL, &len);
    if (len == 0)
        return FALSE;
    buf = (struct ci_lpi *)nb_alloc(len);
    if (buf == NULL)
        return FALSE;
    if (!lpi(buf, &len)) {
        nb_free(buf);
        return FALSE;
    }
    n = len / sizeof *buf;
    printf("\n%s:\n", cores ? "Logical to physical processor map" : "Caches");
    for (i = 0; i < n; i++) {
        const struct ci_lpi *e = &buf[i];
        if (cores && e->relationship == 0) {
            ci_mask(e->mask, count);
            printf("  Physical processor %d%s\n", core++,
                   e->u.flags ? " (hyperthreaded)" : "");
        } else if (cores && e->relationship == 3) {
            ci_mask(e->mask, count);
            printf("  Socket\n");
        } else if (cores && e->relationship == 1) {
            ci_mask(e->mask, count);
            printf("  NUMA node %lu\n", (unsigned long)e->u.node);
        } else if (!cores && e->relationship == 2) {
            static const char *const types[] = {"Unified", "Instruction", "Data", "Trace"};
            const struct ci_cache *c = &e->u.cache;
            ci_mask(e->mask, count);
            printf("  Cache %d, Level %u, %4lu KB, Assoc %3u, LineSize %3u, %s\n", cache++,
                   (unsigned)c->level, (unsigned long)(c->size / 1024), (unsigned)c->associativity,
                   (unsigned)c->line_size, c->type < 4 ? types[c->type] : "Unknown");
        }
    }
    printf("\nLogical processors: %lu, physical processors: %d\n", (unsigned long)count, core);
    nb_free(buf);
    return TRUE;
}

/*
 * Entry function of the "coreinfo" applet.
 */
int nb_applet_coreinfo(int argc, char **argv)
{
    struct nb_getopt st;
    BOOL features = FALSE, cores = FALSE, caches = FALSE;
    int c;

    memset(&st, 0, sizeof st);
    while ((c = nb_getopt(argc, argv, "fcl", &st)) != -1) {
        switch (c) {
        case 'f': features = TRUE; break;
        case 'c': cores = TRUE; break;
        case 'l': caches = TRUE; break;
        default:
            ci_usage();
            return 2;
        }
    }
    if (st.index < argc) {
        ci_usage();
        return 2;
    }
    if (!features && !cores && !caches)
        features = cores = caches = TRUE;
    ci_show_processor();
    if (features)
        ci_show_features();
    if (cores)
        ci_show_topology(TRUE);
    if (caches)
        ci_show_topology(FALSE);
    return 0;
}
