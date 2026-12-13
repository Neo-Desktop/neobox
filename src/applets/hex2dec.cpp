/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * hex2dec.cpp - The "hex2dec" applet. Converts numbers between
 * hexadecimal and decimal.
 *
 * The functions are the same as those of Hex2dec.
 *
 * Usage: hex2dec [-nobanner] number ...
 *
 * A number that starts with "0x" or "x" is hexadecimal. The applet
 * writes it in decimal. Other numbers are decimal. The applet writes
 * them in hexadecimal. A number can have a "-" sign.
 */
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbutil.h"

/*
 * Converts the digits in text to a value. base is 10 or 16. Returns
 * FALSE if the text is empty, has a character that is not a digit, or
 * is too large for 64 bits.
 */
static BOOL hd_parse(const char *text, unsigned base, ULONGLONG *out)
{
    ULONGLONG v = 0;

    if (*text == '\0')
        return FALSE;
    for (; *text != '\0'; text++) {
        unsigned d;
        char c = *text;
        if (c >= '0' && c <= '9')
            d = (unsigned)(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f')
            d = (unsigned)(c - 'a' + 10);
        else if (base == 16 && c >= 'A' && c <= 'F')
            d = (unsigned)(c - 'A' + 10);
        else
            return FALSE;
        if (v > (~0ULL - d) / base)
            return FALSE;
        v = v * base + d;
    }
    *out = v;
    return TRUE;
}

/*
 * Converts one argument and writes the line "IN = OUT". Returns TRUE
 * if the argument is a correct number.
 */
static BOOL hd_convert(const char *arg)
{
    const char *p = arg;
    BOOL neg = FALSE, hex = FALSE;
    ULONGLONG v;
    char dec[32];

    if (*p == '-') {
        neg = TRUE;
        p++;
    }
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        hex = TRUE;
        p += 2;
    } else if (p[0] == 'x' || p[0] == 'X') {
        hex = TRUE;
        p++;
    }
    if (!hd_parse(p, hex ? 16 : 10, &v)) {
        fprintf(stderr, "hex2dec: \"%s\" is not a correct number\n", arg);
        return FALSE;
    }
    if (hex) {
        printf("%s = %s%s\n", arg, neg && v != 0 ? "-" : "", nb_format_u64(v, dec, FALSE));
    } else {
        /* A negative decimal number is shown in two's complement. */
        ULONGLONG h = neg ? (ULONGLONG)0 - v : v;
        unsigned long hi = (unsigned long)(h >> 32), lo = (unsigned long)h;
        if (hi != 0)
            printf("%s = 0x%lX%08lX\n", arg, hi, lo);
        else
            printf("%s = 0x%lX\n", arg, lo);
    }
    return TRUE;
}

/*
 * Entry function of the "hex2dec" applet.
 */
int nb_applet_hex2dec(int argc, char **argv)
{
    int i, rc = 0, n = 0;

    for (i = 1; i < argc; i++) {
        if (lstrcmpiA(argv[i], "-nobanner") == 0 || lstrcmpiA(argv[i], "/nobanner") == 0)
            continue;
        n++;
        if (!hd_convert(argv[i]))
            rc = 1;
    }
    if (n == 0) {
        fprintf(stderr, "Usage: hex2dec [-nobanner] number ...\n"
                        "  A number that starts with 0x or x is hexadecimal.\n");
        return 2;
    }
    return rc;
}
