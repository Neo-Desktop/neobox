/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbregex.h - A small regular expression engine for the applets. It
 * has the common syntax of ECMAScript and Perl: . [] [^] \d \w \s \D
 * \W \S \b \B ^ $ ( ) (?: ) | * + ? {m,n} and lazy quantifiers.
 *
 * The engine compiles the pattern to a program, and runs the program
 * with backtracking on an explicit stack. A step limit stops patterns
 * that take too long.
 */
#ifndef NB_REGEX_H
#define NB_REGEX_H

#include <windows.h>

#define NB_RE_ICASE 0x01    /* Ignore the case of ASCII letters. */
#define NB_RE_LITERAL 0x02  /* The pattern is plain text, not a regular expression. */
#define NB_RE_GROUPS 10     /* Groups 0 (the full match) to 9. */

/* A compiled pattern. */
struct nb_regex;

/* The result of a match: the start and end of each group, or -1. */
struct nb_rematch {
    int start[NB_RE_GROUPS]; /* Start offsets. */
    int end[NB_RE_GROUPS];   /* End offsets (after the last character). */
};

/*
 * Compiles pattern with NB_RE_* flags. Returns NULL if the pattern is
 * not valid; then *error points to a description.
 */
struct nb_regex *nb_regex_compile(const char *pattern, unsigned flags, const char **error);

/*
 * Releases a compiled pattern. re can be NULL.
 */
void nb_regex_free(struct nb_regex *re);

/*
 * Finds the first match in text at or after offset from. Returns 1 for
 * a match, 0 for no match, or -1 if the step limit stopped the search.
 */
int nb_regex_search(const struct nb_regex *re, const char *text, int len, int from,
                    struct nb_rematch *m);

/*
 * Replaces the first match, or all matches if all is TRUE, with
 * replacement. In replacement, $0 to $9 give the groups and $$ gives a
 * dollar sign. Writes the result in out. Returns the number of
 * replacements, or -1 if out is too small or the step limit stopped
 * the search.
 */
int nb_regex_replace(const struct nb_regex *re, const char *text, const char *replacement,
                     BOOL all, char *out, int size);

#endif
