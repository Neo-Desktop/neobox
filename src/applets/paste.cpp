/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * paste.cpp - The "paste" applet. Changes the clipboard text into
 * another form, as Advanced Paste of PowerToys does, without AI and
 * without the network.
 *
 * Usage: paste [-i file] [-o] MODE
 *        paste -r [-k hotkey] [MODE]
 *        paste -x
 *
 * The modes:
 *   plain   The text only, without formatting.
 *   md      HTML (the "HTML Format" of the clipboard) as Markdown.
 *   json    CSV with a header line as a JSON array of objects.
 *   csv     A JSON array of objects as CSV.
 *   upper, lower, title
 *           Change the case of the letters.
 *   trim    Remove the spaces at the start and the end of each line,
 *           and the empty lines at the start and the end.
 *
 * -i reads the input from a file in place of the clipboard. -o writes
 * the result to standard output in place of the clipboard. The text
 * is UTF-8.
 *
 * -r stays in the notification area: the hot key (Win+Ctrl+Alt+V)
 * changes the clipboard with the mode (plain) and pastes it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "../applet.h"
#include "../lib/nbhook.h"
#include "../lib/nbhotkey.h"
#include "../lib/nbresident.h"
#include "../lib/nbscreen.h"
#include "../lib/nbtext.h"
#include "../lib/nbutil.h"

#define PA_HOTKEY 1
#define PA_MAX_COLS 256 /* The largest number of CSV or JSON columns. */

/* The modes. */
enum pa_mode { PA_PLAIN, PA_MD, PA_JSON, PA_CSV, PA_UPPER, PA_LOWER, PA_TITLE, PA_TRIM, PA_BAD };

/*
 * Returns the mode of a mode name, or PA_BAD.
 */
static enum pa_mode pa_mode_of(const char *name)
{
    static const char *const names[] = {"plain", "md",    "json",  "csv",
                                        "upper", "lower", "title", "trim"};
    int i;

    for (i = 0; i < PA_BAD; i++)
        if (_stricmp(name, names[i]) == 0)
            return (enum pa_mode)i;
    return PA_BAD;
}

/* ---- HTML to Markdown ---- */

/*
 * Adds the UTF-8 form of the code point cp to out.
 */
static void pa_utf8(struct nb_sbuf *out, unsigned long cp)
{
    char b[4];

    if (cp < 0x80) {
        nb_sb_addc(out, (char)cp);
    } else if (cp < 0x800) {
        b[0] = (char)(0xC0 | (cp >> 6));
        b[1] = (char)(0x80 | (cp & 0x3F));
        nb_sb_add(out, b, 2);
    } else if (cp < 0x10000) {
        b[0] = (char)(0xE0 | (cp >> 12));
        b[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[2] = (char)(0x80 | (cp & 0x3F));
        nb_sb_add(out, b, 3);
    } else if (cp < 0x110000) {
        b[0] = (char)(0xF0 | (cp >> 18));
        b[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        b[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        b[3] = (char)(0x80 | (cp & 0x3F));
        nb_sb_add(out, b, 4);
    }
}

/*
 * Reads an HTML character reference at p ("&amp;", "&#169;" and so
 * on) into out. Returns the number of bytes that it used, or 0 if p
 * is not a reference.
 */
static size_t pa_entity(const char *p, struct nb_sbuf *out)
{
    static const struct {
        const char *name;
        unsigned long cp;
    } names[] = {{"amp", '&'},    {"lt", '<'},      {"gt", '>'},      {"quot", '"'},
                 {"apos", '\''},  {"nbsp", ' '},    {"copy", 0xA9},   {"reg", 0xAE},
                 {"mdash", 0x2014}, {"ndash", 0x2013}, {"hellip", 0x2026}, {"euro", 0x20AC},
                 {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D}};
    const char *semi = strchr(p, ';');
    size_t i, n;

    if (semi == NULL || semi - p > 10 || semi == p + 1)
        return 0;
    n = (size_t)(semi - p) + 1;
    if (p[1] == '#') {
        char *end;
        unsigned long cp = (p[2] == 'x' || p[2] == 'X') ? strtoul(p + 3, &end, 16)
                                                        : strtoul(p + 2, &end, 10);
        if (end != semi)
            return 0;
        pa_utf8(out, cp == 0xA0 ? ' ' : cp);
        return n;
    }
    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strlen(names[i].name) == n - 2 && strncmp(p + 1, names[i].name, n - 2) == 0) {
            pa_utf8(out, names[i].cp);
            return n;
        }
    return 0;
}

/* The state of the HTML to Markdown change. */
struct pa_md {
    struct nb_sbuf *out;  /* The Markdown. */
    BOOL space;           /* A space is due before the next word. */
    BOOL line_start;      /* The output is at the start of a line. */
    int pre;              /* The depth of <pre>. */
    int skip;             /* The depth of <script>, <style> and <head>. */
    int list_depth;       /* The depth of <ul> and <ol>. */
    BOOL ordered[16];     /* Each list depth is ordered. */
    int number[16];       /* The next number of each ordered list. */
    int quote;            /* The depth of <blockquote>. */
    char href[512];       /* The target of the open link. */
};

/*
 * Ends the line if the output is not at the start of a line, and adds
 * blank more empty lines.
 */
static void pa_md_break(struct pa_md *m, int blank)
{
    struct nb_sbuf *o = m->out;
    int i, have = 0;

    /* Count the line ends that are already at the end. */
    while ((size_t)have < o->len && o->p[o->len - 1 - have] == '\n')
        have++;
    if (o->len == 0)
        return;
    for (i = have; i < 1 + blank; i++)
        nb_sb_addc(o, '\n');
    m->line_start = TRUE;
    m->space = FALSE;
}

/*
 * Adds the prefix of a new line: the ">" of block quotes.
 */
static void pa_md_prefix(struct pa_md *m)
{
    int i;

    if (!m->line_start)
        return;
    for (i = 0; i < m->quote; i++)
        nb_sb_add(m->out, "> ", 2);
    m->line_start = FALSE;
}

/*
 * Adds text to the Markdown: collapses white space outside <pre>.
 */
static void pa_md_text(struct pa_md *m, const char *t, size_t n)
{
    size_t i;

    if (m->skip > 0)
        return;
    for (i = 0; i < n; i++) {
        char c = t[i];
        if (m->pre > 0) {
            if (c == '\n') {
                nb_sb_addc(m->out, '\n');
                m->line_start = TRUE;
            } else {
                pa_md_prefix(m);
                nb_sb_addc(m->out, c);
            }
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            m->space = TRUE;
            continue;
        }
        /* One space between words; none after a line prefix such as "# ". */
        if (m->space && !m->line_start && m->out->len > 0 &&
            m->out->p[m->out->len - 1] != ' ' && m->out->p[m->out->len - 1] != '\n')
            nb_sb_addc(m->out, ' ');
        m->space = FALSE;
        pa_md_prefix(m);
        if (c == '&') {
            struct nb_sbuf tmp = {NULL, 0, 0, FALSE};
            size_t used = pa_entity(t + i, &tmp);
            if (used > 0) {
                nb_sb_add(m->out, nb_sb_text(&tmp), tmp.len);
                nb_sb_free(&tmp);
                i += used - 1;
                continue;
            }
        }
        /* Characters that Markdown reads as formatting get a backslash. */
        if (c == '*' || c == '_' || c == '`' || c == '[' || c == ']' || c == '\\')
            nb_sb_addc(m->out, '\\');
        nb_sb_addc(m->out, c);
    }
}

/*
 * Copies the value of the attribute name in the tag text (n bytes)
 * into out. Returns FALSE if the tag does not have it.
 */
static BOOL pa_attr(const char *tag, size_t n, const char *name, char *out, size_t size)
{
    size_t i, len = strlen(name);

    for (i = 0; i + len < n; i++) {
        if (_strnicmp(tag + i, name, len) == 0 && tag[i + len] == '=' &&
            (i == 0 || tag[i - 1] == ' ' || tag[i - 1] == '\t' || tag[i - 1] == '\n')) {
            const char *v = tag + i + len + 1, *end;
            size_t k;
            char q = (*v == '"' || *v == '\'') ? *v++ : 0;
            for (end = v; end < tag + n && (q ? *end != q : (*end != ' ' && *end != '>')); end++)
                ;
            k = (size_t)(end - v) < size - 1 ? (size_t)(end - v) : size - 1;
            memcpy(out, v, k);
            out[k] = '\0';
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Changes one tag into Markdown. tag is the text between "<" and ">"
 * (n bytes).
 */
static void pa_md_tag(struct pa_md *m, const char *tag, size_t n)
{
    char name[16];
    size_t k = 0;
    BOOL close = tag[0] == '/';
    const char *p = tag + (close ? 1 : 0);

    while (k < sizeof name - 1 && p + k < tag + n && ((p[k] >= 'a' && p[k] <= 'z') ||
                                                      (p[k] >= 'A' && p[k] <= 'Z') ||
                                                      (p[k] >= '0' && p[k] <= '9'))) {
        name[k] = (char)(p[k] | 0x20);
        k++;
    }
    name[k] = '\0';
    if (strcmp(name, "script") == 0 || strcmp(name, "style") == 0 || strcmp(name, "head") == 0) {
        m->skip += close ? (m->skip > 0 ? -1 : 0) : 1;
        return;
    }
    if (m->skip > 0)
        return;
    if (name[0] == 'h' && name[1] >= '1' && name[1] <= '6' && name[2] == '\0') {
        pa_md_break(m, 1);
        if (!close) {
            int i;
            pa_md_prefix(m);
            for (i = 0; i < name[1] - '0'; i++)
                nb_sb_addc(m->out, '#');
            nb_sb_addc(m->out, ' ');
        }
    } else if (strcmp(name, "p") == 0 || strcmp(name, "div") == 0 || strcmp(name, "table") == 0) {
        pa_md_break(m, strcmp(name, "div") == 0 ? 0 : 1);
    } else if (strcmp(name, "br") == 0 || strcmp(name, "tr") == 0) {
        pa_md_break(m, 0);
    } else if (strcmp(name, "td") == 0 || strcmp(name, "th") == 0) {
        if (!close && !m->line_start)
            nb_sb_add(m->out, " | ", 3);
    } else if (strcmp(name, "hr") == 0) {
        pa_md_break(m, 1);
        nb_sb_add(m->out, "---", 3);
        pa_md_break(m, 1);
    } else if (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0) {
        pa_md_prefix(m);
        if (m->space && !close && !m->line_start)
            nb_sb_addc(m->out, ' ');
        m->space = close ? m->space : FALSE;
        nb_sb_add(m->out, "**", 2);
    } else if (strcmp(name, "i") == 0 || strcmp(name, "em") == 0) {
        pa_md_prefix(m);
        if (m->space && !close && !m->line_start)
            nb_sb_addc(m->out, ' ');
        m->space = close ? m->space : FALSE;
        nb_sb_addc(m->out, '*');
    } else if (strcmp(name, "code") == 0 && m->pre == 0) {
        pa_md_prefix(m);
        if (m->space && !close && !m->line_start)
            nb_sb_addc(m->out, ' ');
        m->space = close ? m->space : FALSE;
        nb_sb_addc(m->out, '`');
    } else if (strcmp(name, "pre") == 0) {
        pa_md_break(m, close ? 0 : 1);
        pa_md_prefix(m);
        nb_sb_add(m->out, "```\n", 4);
        m->line_start = TRUE;
        if (close) {
            pa_md_break(m, 1);
            m->pre = m->pre > 0 ? m->pre - 1 : 0;
        } else {
            m->pre++;
        }
    } else if (strcmp(name, "blockquote") == 0) {
        pa_md_break(m, 1);
        m->quote += close ? (m->quote > 0 ? -1 : 0) : 1;
    } else if (strcmp(name, "ul") == 0 || strcmp(name, "ol") == 0) {
        pa_md_break(m, m->list_depth == 0 ? 1 : 0);
        if (close) {
            m->list_depth = m->list_depth > 0 ? m->list_depth - 1 : 0;
        } else if (m->list_depth < 16) {
            m->ordered[m->list_depth] = name[0] == 'o';
            m->number[m->list_depth] = 1;
            m->list_depth++;
        }
    } else if (strcmp(name, "li") == 0 && !close) {
        int i, d = m->list_depth > 0 ? m->list_depth - 1 : 0;
        pa_md_break(m, 0);
        pa_md_prefix(m);
        for (i = 0; i < d; i++)
            nb_sb_add(m->out, "    ", 4);
        if (m->list_depth > 0 && m->ordered[d])
            nb_sb_addf(m->out, "%d. ", m->number[d]++);
        else
            nb_sb_add(m->out, "- ", 2);
    } else if (strcmp(name, "a") == 0) {
        pa_md_prefix(m);
        if (!close) {
            if (m->space && !m->line_start)
                nb_sb_addc(m->out, ' ');
            m->space = FALSE;
            if (!pa_attr(tag, n, "href", m->href, sizeof m->href))
                m->href[0] = '\0';
            if (m->href[0] != '\0')
                nb_sb_addc(m->out, '[');
        } else if (m->href[0] != '\0') {
            nb_sb_addf(m->out, "](%s)", m->href);
            m->href[0] = '\0';
        }
    } else if (strcmp(name, "img") == 0) {
        char alt[256], src[512];
        if (!pa_attr(tag, n, "alt", alt, sizeof alt))
            alt[0] = '\0';
        if (pa_attr(tag, n, "src", src, sizeof src)) {
            pa_md_prefix(m);
            nb_sb_addf(m->out, "![%s](%s)", alt, src);
        }
    }
}

/*
 * Changes HTML into Markdown. A clipboard "HTML Format" text gives
 * only its fragment.
 */
static void pa_html_to_md(const char *html, struct nb_sbuf *out)
{
    struct pa_md m;
    const char *p = html, *end = html + strlen(html), *s, *e;

    memset(&m, 0, sizeof m);
    m.out = out;
    m.line_start = TRUE;
    /* "HTML Format": the header has the offsets of the fragment. */
    if (strncmp(html, "Version:", 8) == 0 && (s = strstr(html, "StartFragment:")) != NULL &&
        (e = strstr(html, "EndFragment:")) != NULL) {
        unsigned long a = strtoul(s + 14, NULL, 10), b = strtoul(e + 12, NULL, 10);
        if (a < b && b <= (unsigned long)(end - html)) {
            p = html + a;
            end = html + b;
        }
    }
    while (p < end) {
        const char *lt = (const char *)memchr(p, '<', (size_t)(end - p));
        if (lt == NULL)
            lt = end;
        pa_md_text(&m, p, (size_t)(lt - p));
        if (lt >= end)
            break;
        if (strncmp(lt, "<!--", 4) == 0) {
            const char *c = strstr(lt + 4, "-->");
            p = c != NULL ? c + 3 : end;
            continue;
        }
        {
            const char *gt = (const char *)memchr(lt, '>', (size_t)(end - lt));
            if (gt == NULL)
                break;
            pa_md_tag(&m, lt + 1, (size_t)(gt - lt - 1));
            p = gt + 1;
        }
    }
    /* Remove the line ends at the end, then end with one. */
    while (out->len > 0 && (out->p[out->len - 1] == '\n' || out->p[out->len - 1] == ' '))
        out->p[--out->len] = '\0';
    nb_sb_addc(out, '\n');
}

/* ---- CSV and JSON ---- */

/*
 * Reads one CSV field at *p into out. Moves *p to the separator or
 * the line end. Returns FALSE at the end of the text.
 */
static BOOL pa_csv_field(const char **p, struct nb_sbuf *out)
{
    const char *s = *p;

    out->len = 0;
    if (out->p != NULL)
        out->p[0] = '\0';
    if (*s == '"') {
        s++;
        while (*s != '\0') {
            if (*s == '"' && s[1] == '"') {
                nb_sb_addc(out, '"');
                s += 2;
            } else if (*s == '"') {
                s++;
                break;
            } else {
                nb_sb_addc(out, *s++);
            }
        }
    }
    while (*s != '\0' && *s != ',' && *s != '\n' && *s != '\r')
        nb_sb_addc(out, *s++);
    *p = s;
    return TRUE;
}

/*
 * Returns TRUE if the text is a JSON number.
 */
static BOOL pa_is_number(const char *t)
{
    char *end;

    if (*t == '\0' || (t[0] == '0' && t[1] >= '0' && t[1] <= '9') || *t == '+' || *t == '.')
        return FALSE;
    strtod(t, &end);
    return *end == '\0';
}

/*
 * Adds the JSON string form of text (n bytes) to out.
 */
static void pa_json_string(struct nb_sbuf *out, const char *t, size_t n)
{
    size_t i;

    nb_sb_addc(out, '"');
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c == '"' || c == '\\') {
            nb_sb_addc(out, '\\');
            nb_sb_addc(out, (char)c);
        } else if (c == '\n') {
            nb_sb_add(out, "\\n", 2);
        } else if (c == '\t') {
            nb_sb_add(out, "\\t", 2);
        } else if (c < 0x20) {
            nb_sb_addf(out, "\\u%04x", c);
        } else {
            nb_sb_addc(out, (char)c);
        }
    }
    nb_sb_addc(out, '"');
}

/*
 * Changes CSV with a header line into a JSON array of objects.
 * Returns FALSE if the text has no header.
 */
static BOOL pa_csv_to_json(const char *csv, struct nb_sbuf *out)
{
    static struct nb_sbuf head[PA_MAX_COLS];
    struct nb_sbuf f = {NULL, 0, 0, FALSE};
    const char *p = csv;
    int ncols = 0, col, rows = 0;

    /* The header line. */
    while (*p != '\0' && *p != '\n' && *p != '\r' && ncols < PA_MAX_COLS) {
        pa_csv_field(&p, &f);
        nb_sb_free(&head[ncols]);
        nb_sb_add(&head[ncols++], nb_sb_text(&f), f.len);
        if (*p == ',')
            p++;
    }
    if (ncols == 0) {
        nb_sb_free(&f);
        return FALSE;
    }
    nb_sb_addc(out, '[');
    while (*p != '\0') {
        while (*p == '\r' || *p == '\n')
            p++;
        if (*p == '\0')
            break;
        nb_sb_add(out, rows++ == 0 ? "\n  {" : ",\n  {", (size_t)-1);
        for (col = 0; *p != '\0' && *p != '\n' && *p != '\r'; col++) {
            pa_csv_field(&p, &f);
            if (col < ncols) {
                nb_sb_add(out, col == 0 ? "" : ", ", (size_t)-1);
                pa_json_string(out, nb_sb_text(&head[col]), head[col].len);
                nb_sb_add(out, ": ", 2);
                if (pa_is_number(nb_sb_text(&f)) || strcmp(nb_sb_text(&f), "true") == 0 ||
                    strcmp(nb_sb_text(&f), "false") == 0 || strcmp(nb_sb_text(&f), "null") == 0)
                    nb_sb_add(out, nb_sb_text(&f), f.len);
                else
                    pa_json_string(out, nb_sb_text(&f), f.len);
            }
            if (*p == ',') {
                p++;
                /* A comma at the line end: the last field is empty. */
                if ((*p == '\n' || *p == '\r' || *p == '\0') && col + 1 < ncols) {
                    nb_sb_add(out, ", ", 2);
                    pa_json_string(out, nb_sb_text(&head[col + 1]), head[col + 1].len);
                    nb_sb_add(out, ": \"\"", 4);
                }
            }
        }
        nb_sb_addc(out, '}');
    }
    nb_sb_add(out, rows > 0 ? "\n]\n" : "]\n", (size_t)-1);
    nb_sb_free(&f);
    for (col = 0; col < ncols; col++)
        nb_sb_free(&head[col]);
    return TRUE;
}

/*
 * Skips the JSON white space at p.
 */
static const char *pa_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

/*
 * Reads a JSON string at p (after the quote) into out. Returns the
 * position after the end quote, or NULL on error.
 */
static const char *pa_json_read_string(const char *p, struct nb_sbuf *out)
{
    while (*p != '"') {
        if (*p == '\0')
            return NULL;
        if (*p == '\\') {
            p++;
            switch (*p) {
            case 'n': nb_sb_addc(out, '\n'); break;
            case 't': nb_sb_addc(out, '\t'); break;
            case 'r': nb_sb_addc(out, '\r'); break;
            case 'b': nb_sb_addc(out, '\b'); break;
            case 'f': nb_sb_addc(out, '\f'); break;
            case 'u': {
                char hex[5];
                unsigned long cp;
                memcpy(hex, p + 1, 4);
                hex[4] = '\0';
                cp = strtoul(hex, NULL, 16);
                /* A surrogate pair gives one code point. */
                if (cp >= 0xD800 && cp < 0xDC00 && p[5] == '\\' && p[6] == 'u') {
                    unsigned long lo;
                    memcpy(hex, p + 7, 4);
                    lo = strtoul(hex, NULL, 16);
                    if (lo >= 0xDC00 && lo < 0xE000) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        p += 6;
                    }
                }
                pa_utf8(out, cp);
                p += 4;
                break;
            }
            case '\0': return NULL;
            default: nb_sb_addc(out, *p); break;
            }
            p++;
        } else {
            nb_sb_addc(out, *p++);
        }
    }
    return p + 1;
}

/*
 * Reads one JSON value at p into out as text: a string without quotes,
 * or a number, true, false or null as it is. An array or an object
 * stays as its JSON text. Returns the position after it, or NULL.
 */
static const char *pa_json_value(const char *p, struct nb_sbuf *out)
{
    p = pa_ws(p);
    if (*p == '"')
        return pa_json_read_string(p + 1, out);
    if (*p == '[' || *p == '{') {
        const char *s = p;
        int depth = 0;
        BOOL in_str = FALSE;
        for (; *p != '\0'; p++) {
            if (in_str) {
                if (*p == '\\' && p[1] != '\0')
                    p++;
                else if (*p == '"')
                    in_str = FALSE;
            } else if (*p == '"') {
                in_str = TRUE;
            } else if (*p == '[' || *p == '{') {
                depth++;
            } else if ((*p == ']' || *p == '}') && --depth == 0) {
                nb_sb_add(out, s, (size_t)(p + 1 - s));
                return p + 1;
            }
        }
        return NULL;
    }
    {
        const char *s = p;
        while (*p != '\0' && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\n' &&
               *p != '\r' && *p != '\t')
            p++;
        if (p == s)
            return NULL;
        nb_sb_add(out, s, (size_t)(p - s));
        return p;
    }
}

/*
 * Adds a CSV field to out, with quotes if it needs them.
 */
static void pa_csv_out(struct nb_sbuf *out, const char *t)
{
    const char *c;

    if (strpbrk(t, ",\"\n\r") == NULL) {
        nb_sb_add(out, t, (size_t)-1);
        return;
    }
    nb_sb_addc(out, '"');
    for (c = t; *c != '\0'; c++) {
        if (*c == '"')
            nb_sb_addc(out, '"');
        nb_sb_addc(out, *c);
    }
    nb_sb_addc(out, '"');
}

/*
 * Changes a JSON array of objects into CSV. The columns are the keys
 * in the order of their first use. Returns FALSE on a JSON error.
 */
static BOOL pa_json_to_csv(const char *json, struct nb_sbuf *out)
{
    static struct nb_sbuf keys[PA_MAX_COLS];
    struct nb_sbuf k = {NULL, 0, 0, FALSE}, v = {NULL, 0, 0, FALSE}, body = {NULL, 0, 0, FALSE};
    static char *row[PA_MAX_COLS];
    const char *p = pa_ws(json);
    int nkeys = 0, i;
    BOOL ok = FALSE;

    if (*p != '[')
        return FALSE;
    p = pa_ws(p + 1);
    while (*p == '{') {
        for (i = 0; i < PA_MAX_COLS; i++) {
            nb_free(row[i]);
            row[i] = NULL;
        }
        p = pa_ws(p + 1);
        while (*p == '"') {
            int col;
            k.len = 0;
            v.len = 0;
            if (k.p != NULL)
                k.p[0] = '\0';
            if (v.p != NULL)
                v.p[0] = '\0';
            p = pa_json_read_string(p + 1, &k);
            if (p == NULL || *(p = pa_ws(p)) != ':')
                goto done;
            p = pa_json_value(p + 1, &v);
            if (p == NULL)
                goto done;
            for (col = 0; col < nkeys && strcmp(nb_sb_text(&keys[col]), nb_sb_text(&k)) != 0; col++)
                ;
            if (col == nkeys && nkeys < PA_MAX_COLS) {
                nb_sb_free(&keys[nkeys]);
                nb_sb_add(&keys[nkeys++], nb_sb_text(&k), k.len);
            }
            if (col < PA_MAX_COLS) {
                nb_free(row[col]);
                row[col] = (char *)nb_alloc(v.len + 1);
                if (row[col] != NULL)
                    memcpy(row[col], nb_sb_text(&v), v.len + 1);
            }
            p = pa_ws(p);
            if (*p == ',')
                p = pa_ws(p + 1);
        }
        if (*p != '}')
            goto done;
        for (i = 0; i < nkeys; i++) {
            if (i > 0)
                nb_sb_addc(&body, ',');
            pa_csv_out(&body, row[i] != NULL ? row[i] : "");
        }
        nb_sb_addc(&body, '\n');
        p = pa_ws(p + 1);
        if (*p == ',')
            p = pa_ws(p + 1);
    }
    if (*p != ']')
        goto done;
    for (i = 0; i < nkeys; i++) {
        if (i > 0)
            nb_sb_addc(out, ',');
        pa_csv_out(out, nb_sb_text(&keys[i]));
    }
    nb_sb_addc(out, '\n');
    nb_sb_add(out, nb_sb_text(&body), body.len);
    ok = TRUE;
done:
    for (i = 0; i < PA_MAX_COLS; i++) {
        nb_free(row[i]);
        row[i] = NULL;
    }
    for (i = 0; i < nkeys; i++)
        nb_sb_free(&keys[i]);
    nb_sb_free(&k);
    nb_sb_free(&v);
    nb_sb_free(&body);
    return ok;
}

/* ---- Case and trim ---- */

/*
 * Changes the case of UTF-8 text into out: mode PA_UPPER, PA_LOWER or
 * PA_TITLE (the first letter of each word in capitals). On the NT
 * family, all letters change; on Windows 9x, the ASCII letters.
 */
static void pa_case(const char *text, enum pa_mode mode, struct nb_sbuf *out)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0), i;
    typedef BOOL(WINAPI * is_fn)(WCHAR);
    typedef DWORD(WINAPI * buf_fn)(LPWSTR, DWORD);
    /* The W functions are stubs on Windows 9x: they load at run time. */
    is_fn is_alpha = (is_fn)(void *)nb_proc("user32.dll", "IsCharAlphaW");
    is_fn is_alnum = (is_fn)(void *)nb_proc("user32.dll", "IsCharAlphaNumericW");
    buf_fn upper = (buf_fn)(void *)nb_proc("user32.dll", "CharUpperBuffW");
    buf_fn lower = (buf_fn)(void *)nb_proc("user32.dll", "CharLowerBuffW");
    WCHAR *w;
    BOOL word = FALSE, nt = nb_os_version()->platform == VER_PLATFORM_WIN32_NT && is_alpha != NULL &&
                            is_alnum != NULL && upper != NULL && lower != NULL;

    w = n > 0 ? (WCHAR *)nb_alloc((size_t)n * sizeof(WCHAR)) : NULL;
    if (w == NULL || !nt) {
        /* ASCII only. */
        const char *c;
        nb_free(w);
        for (c = text; *c != '\0'; c++) {
            char ch = *c;
            BOOL letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            if (letter && (mode == PA_UPPER || (mode == PA_TITLE && !word)))
                ch = (char)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
            else if (letter)
                ch = (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
            word = letter || (ch >= '0' && ch <= '9') || ch == '\'' || (unsigned char)ch >= 0x80;
            nb_sb_addc(out, ch);
        }
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, text, -1, w, n);
    for (i = 0; i < n - 1; i++) {
        BOOL letter = is_alpha(w[i]);
        if (letter && (mode == PA_UPPER || (mode == PA_TITLE && !word)))
            upper(&w[i], 1);
        else if (letter)
            lower(&w[i], 1);
        word = letter || is_alnum(w[i]) || w[i] == '\'';
    }
    n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (n > 0) {
        char *u = (char *)nb_alloc((size_t)n);
        if (u != NULL) {
            WideCharToMultiByte(CP_UTF8, 0, w, -1, u, n, NULL, NULL);
            nb_sb_add(out, u, (size_t)-1);
            nb_free(u);
        }
    }
    nb_free(w);
}

/*
 * Removes the spaces at the start and the end of each line, and the
 * empty lines at the start and the end.
 */
static void pa_trim(const char *text, struct nb_sbuf *out)
{
    const char *p = text;
    size_t keep;

    while (*p != '\0') {
        const char *e = p, *s = p;
        while (*e != '\0' && *e != '\n')
            e++;
        while (s < e && (*s == ' ' || *s == '\t'))
            s++;
        {
            const char *t = e;
            while (t > s && (t[-1] == ' ' || t[-1] == '\t' || t[-1] == '\r'))
                t--;
            if (out->len > 0 || t > s) {
                nb_sb_add(out, s, (size_t)(t - s));
                nb_sb_addc(out, '\n');
            }
        }
        p = *e == '\n' ? e + 1 : e;
    }
    keep = out->len;
    while (keep > 0 && out->p[keep - 1] == '\n')
        keep--;
    if (out->p != NULL) {
        out->len = keep;
        out->p[keep] = '\0';
        if (keep > 0)
            nb_sb_addc(out, '\n');
    }
}

/*
 * Changes text with the mode into out. Returns FALSE if the text does
 * not have the form of the mode.
 */
static BOOL pa_convert(enum pa_mode mode, const char *text, struct nb_sbuf *out)
{
    switch (mode) {
    case PA_PLAIN: return nb_sb_add(out, text, (size_t)-1);
    case PA_MD: pa_html_to_md(text, out); return TRUE;
    case PA_JSON: return pa_csv_to_json(text, out);
    case PA_CSV: return pa_json_to_csv(text, out);
    case PA_UPPER:
    case PA_LOWER:
    case PA_TITLE: pa_case(text, mode, out); return TRUE;
    case PA_TRIM: pa_trim(text, out); return TRUE;
    default: return FALSE;
    }
}

/*
 * Reads a whole file. Returns an nb_alloc text, or NULL.
 */
static char *pa_read_file(const char *path)
{
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD size, got = 0;
    char *buf;

    if (h == INVALID_HANDLE_VALUE)
        return NULL;
    size = GetFileSize(h, NULL);
    buf = size != INVALID_FILE_SIZE ? (char *)nb_alloc((size_t)size + 1) : NULL;
    if (buf != NULL && (!ReadFile(h, buf, size, &got, NULL) || got != size)) {
        nb_free(buf);
        buf = NULL;
    }
    CloseHandle(h);
    if (buf != NULL)
        buf[size] = '\0';
    return buf;
}

/*
 * Gets the input of the mode from the clipboard: "HTML Format" for md
 * (or the text if there is no HTML), else the text. Returns an nb_alloc
 * text, or NULL.
 */
static char *pa_clip_input(enum pa_mode mode)
{
    if (mode == PA_MD) {
        size_t size;
        char *html = nb_clip_get(RegisterClipboardFormatA("HTML Format"), &size);
        if (html != NULL)
            return html;
    }
    return nb_clip_get_utf8();
}

/*
 * Changes the clipboard with the mode. Returns NO_ERROR, or an error
 * code.
 */
static DWORD pa_clip_convert(enum pa_mode mode)
{
    struct nb_sbuf out = {NULL, 0, 0, FALSE};
    char *in = pa_clip_input(mode);
    DWORD err;

    if (in == NULL)
        return ERROR_INVALID_DATA;
    if (!pa_convert(mode, in, &out)) {
        nb_free(in);
        nb_sb_free(&out);
        return ERROR_INVALID_DATA;
    }
    nb_free(in);
    err = nb_clip_set_utf8(nb_sb_text(&out));
    nb_sb_free(&out);
    return err;
}

/* The resident paste applet. */
class pa_app final : public nb_resident {
public:
    /*
     * Makes the applet for the mode and the hot key text key.
     */
    pa_app(enum pa_mode m, const char *key) : nb_resident("paste"), mode(m), hotkey(key) {}

protected:
    /*
     * Registers the hot key.
     */
    BOOL on_start(void) override { return nb_hotkey_register(wnd_, PA_HOTKEY, hotkey, "paste"); }

    /*
     * Changes the clipboard and pastes it into the active window.
     */
    void on_hotkey(int id) override;

private:
    enum pa_mode mode;  /* The mode. */
    const char *hotkey; /* The hot key text. */
};

/*
 * Changes the clipboard and pastes it into the active window.
 */
void pa_app::on_hotkey(int id)
{
    static const UINT mods[] = {VK_LWIN, VK_RWIN, VK_MENU, VK_SHIFT};
    size_t i;

    if (id != PA_HOTKEY || pa_clip_convert(mode) != NO_ERROR) {
        MessageBeep(MB_ICONEXCLAMATION);
        return;
    }
    /* Release the keys of the hot key that are still down, then CTRL+V. */
    for (i = 0; i < sizeof mods / sizeof mods[0]; i++)
        if (GetAsyncKeyState((int)mods[i]) & 0x8000)
            nb_send_key(mods[i], TRUE);
    nb_send_key(VK_CONTROL, FALSE);
    nb_send_key('V', FALSE);
    nb_send_key('V', TRUE);
    nb_send_key(VK_CONTROL, TRUE);
}

/*
 * Writes the usage text and returns 2.
 */
static int pa_usage(void)
{
    fprintf(stderr, "Usage: paste [-i file] [-o] plain|md|json|csv|upper|lower|title|trim\n"
                    "       paste -r [-k hotkey] [mode]\n"
                    "       paste -x\n");
    return 2;
}

/*
 * Entry function of the "paste" applet.
 */
int nb_applet_paste(int argc, char **argv)
{
    struct nb_getopt go;
    const char *file = NULL, *key = "Win+Ctrl+Alt+V";
    BOOL to_stdout = FALSE, resident = FALSE;
    enum pa_mode mode = PA_PLAIN;
    int c;

    if (argc == 2 && strcmp(argv[1], "-x") == 0)
        return nb_resident::stop("paste");
    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "i:ork:", &go)) != -1) {
        switch (c) {
        case 'i': file = go.arg; break;
        case 'o': to_stdout = TRUE; break;
        case 'r': resident = TRUE; break;
        case 'k': key = go.arg; break;
        default: return pa_usage();
        }
    }
    if (go.index < argc)
        mode = pa_mode_of(argv[go.index++]);
    if (mode == PA_BAD || go.index != argc || (resident && (file != NULL || to_stdout)) ||
        (!resident && argc < 2))
        return pa_usage();
    if (resident) {
        pa_app app(mode, key);
        return app.run("neobox paste");
    }
    if (file == NULL && !to_stdout) {
        DWORD err = pa_clip_convert(mode);
        if (err == ERROR_INVALID_DATA) {
            fprintf(stderr, "paste: the clipboard has no text of that form\n");
            return 1;
        }
        if (err != NO_ERROR) {
            nb_win_error("paste", "cannot change the clipboard", err);
            return 1;
        }
        return 0;
    }
    {
        struct nb_sbuf out = {NULL, 0, 0, FALSE};
        char *in = file != NULL ? pa_read_file(file) : pa_clip_input(mode);
        DWORD err;
        if (in == NULL) {
            if (file != NULL)
                nb_win_error("paste", file, GetLastError());
            else
                fprintf(stderr, "paste: the clipboard has no text\n");
            return 1;
        }
        if (!pa_convert(mode, in, &out)) {
            fprintf(stderr, "paste: the text does not have the form of the mode\n");
            nb_free(in);
            nb_sb_free(&out);
            return 1;
        }
        nb_free(in);
        if (to_stdout) {
            fwrite(nb_sb_text(&out), 1, out.len, stdout);
            err = NO_ERROR;
        } else {
            err = nb_clip_set_utf8(nb_sb_text(&out));
        }
        nb_sb_free(&out);
        if (err != NO_ERROR) {
            nb_win_error("paste", "cannot change the clipboard", err);
            return 1;
        }
    }
    return 0;
}
