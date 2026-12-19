/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbregex.cpp - A small regular expression engine. The parser makes a
 * syntax tree, the compiler makes a program from the tree, and the
 * matcher runs the program with backtracking on an explicit stack.
 */
#include "nbregex.h"

#include <string.h>

#include "nbutil.h"

#define RE_MAX_NODES 1024     /* The largest syntax tree. */
#define RE_MAX_CODE 8192      /* The largest program. */
#define RE_MAX_REPEAT 255     /* The largest m or n in {m,n}. */
#define RE_STEP_LIMIT 4000000 /* Steps of one search before it stops. */
#define RE_INFINITE -1
#define RE_MAX_LOOPS 64       /* The most unbounded quantifiers in one pattern. */
#define RE_SLOTS (2 * NB_RE_GROUPS + RE_MAX_LOOPS)

/* The instructions of a program. */
enum re_op {
    RE_CHAR,   /* Match the byte arg. */
    RE_ANY,    /* Match any byte except a line feed. */
    RE_CLASS,  /* Match a byte of class arg. */
    RE_BOL,    /* Match at the start of the text. */
    RE_EOL,    /* Match at the end of the text. */
    RE_WORDB,  /* Match at a word boundary. */
    RE_NWORDB, /* Match where there is no word boundary. */
    RE_SPLIT,  /* Try arg first, then arg2. */
    RE_JMP,    /* Continue at arg. */
    RE_SAVE,   /* Record the position in slot arg (a group or a loop start). */
    RE_CHECK,  /* Fail if the position did not move since loop slot arg. */
    RE_MATCH   /* The pattern matched. */
};

/* One instruction. */
struct re_inst {
    unsigned char op; /* enum re_op. */
    int arg;          /* Byte, class index, target or slot. */
    int arg2;         /* The second target of RE_SPLIT. */
};

/* The kinds of syntax tree nodes. */
enum re_kind { RN_EMPTY, RN_CHAR, RN_ANY, RN_CLASS, RN_BOL, RN_EOL, RN_WORDB, RN_NWORDB,
               RN_CAT, RN_ALT, RN_REPEAT, RN_GROUP };

/* One node of the syntax tree. */
struct re_node {
    unsigned char kind; /* enum re_kind. */
    BOOL greedy;        /* RN_REPEAT: greedy (TRUE) or lazy. */
    int value;          /* RN_CHAR byte, RN_CLASS index, RN_GROUP number (-1: no capture). */
    int min, max;       /* RN_REPEAT counts; max can be RE_INFINITE. */
    int left, right;    /* Child nodes (RN_CAT, RN_ALT; RN_REPEAT and RN_GROUP use left). */
};

/* A set of 256 bytes. */
struct re_class {
    unsigned char bits[32]; /* One bit for each byte. */
};

/* A compiled pattern. */
struct nb_regex {
    struct re_inst *code; /* The program. */
    int ncode;            /* Number of instructions. */
    struct re_class *classes; /* The byte classes. */
    int nclasses;         /* Number of classes. */
    int groups;           /* Number of groups, with group 0. */
    BOOL icase;           /* Compare letters without case. */
    int loops;            /* Number of unbounded loops. */
};

/* The state of the parser and the compiler. */
struct re_parser {
    const char *p;        /* The next pattern character. */
    unsigned flags;       /* NB_RE_* flags. */
    const char *error;    /* The first error, or NULL. */
    struct re_node *nodes; /* The syntax tree nodes. */
    int nnodes;           /* Number of nodes. */
    struct nb_regex *re;  /* The result. */
    int cap_classes;      /* Capacity of re->classes. */
};

/* One entry of the backtrack stack. */
struct re_frame {
    int pc;     /* The instruction, or -1 to restore a group slot. */
    int sp;     /* The text position, or the slot number. */
    int saved;  /* The old slot value for a restore entry. */
};

static int re_parse_alt(struct re_parser *ps);

/*
 * Converts an ASCII upper-case letter to lower case.
 */
static int re_lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/*
 * Returns TRUE if c is a word character: a letter, a digit or '_'.
 */
static BOOL re_is_word(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_';
}

/*
 * Adds a node and returns its index, or -1 with an error if the tree
 * is too large.
 */
static int re_node_new(struct re_parser *ps, int kind)
{
    struct re_node *n;

    if (ps->nnodes >= RE_MAX_NODES) {
        ps->error = "the pattern is too long";
        return -1;
    }
    n = &ps->nodes[ps->nnodes];
    memset(n, 0, sizeof *n);
    n->kind = (unsigned char)kind;
    n->left = n->right = -1;
    n->greedy = TRUE;
    return ps->nnodes++;
}

/*
 * Adds an empty class and returns its index, or -1 with an error.
 */
static int re_class_new(struct re_parser *ps)
{
    struct nb_regex *re = ps->re;

    if (re->nclasses == ps->cap_classes) {
        int cap = ps->cap_classes ? ps->cap_classes * 2 : 8;
        void *p = nb_realloc(re->classes, cap * sizeof *re->classes);
        if (p == NULL) {
            ps->error = "not sufficient memory";
            return -1;
        }
        re->classes = (struct re_class *)p;
        ps->cap_classes = cap;
    }
    memset(&re->classes[re->nclasses], 0, sizeof re->classes[0]);
    return re->nclasses++;
}

/*
 * Adds byte c to a class. With NB_RE_ICASE, adds both cases.
 */
static void re_class_add(struct re_parser *ps, struct re_class *c, int ch)
{
    c->bits[ch >> 3] |= (unsigned char)(1 << (ch & 7));
    if (ps->flags & NB_RE_ICASE) {
        int other = (ch >= 'a' && ch <= 'z') ? ch - 32 : re_lower(ch);
        c->bits[other >> 3] |= (unsigned char)(1 << (other & 7));
    }
}

/*
 * Adds the bytes of a class escape (d, w, s and the upper-case
 * opposites) to a class.
 */
static void re_class_escape(struct re_parser *ps, struct re_class *c, char e)
{
    struct re_class tmp;
    int ch, i;

    memset(&tmp, 0, sizeof tmp);
    for (ch = 0; ch < 256; ch++) {
        BOOL in;
        switch (re_lower(e)) {
        case 'd': in = ch >= '0' && ch <= '9'; break;
        case 'w': in = re_is_word(ch); break;
        default: in = ch == ' ' || (ch >= '\t' && ch <= '\r'); break;
        }
        if (in != (e >= 'A' && e <= 'Z'))
            tmp.bits[ch >> 3] |= (unsigned char)(1 << (ch & 7));
    }
    (void)ps;
    for (i = 0; i < 32; i++)
        c->bits[i] |= tmp.bits[i];
}

/*
 * Reads the byte of a simple escape after the backslash (\n, \t, \r,
 * \xHH or a literal character) and moves the parser after it.
 */
static int re_escape_byte(struct re_parser *ps)
{
    char c = *ps->p++;

    switch (c) {
    case 'n': return '\n';
    case 't': return '\t';
    case 'r': return '\r';
    case 'f': return '\f';
    case 'v': return '\v';
    case '0': return 0;
    case 'x': {
        int v = 0, i;
        for (i = 0; i < 2; i++) {
            char h = *ps->p;
            int d = (h >= '0' && h <= '9') ? h - '0'
                    : (re_lower(h) >= 'a' && re_lower(h) <= 'f') ? re_lower(h) - 'a' + 10
                                                                  : -1;
            if (d < 0) {
                ps->error = "\\x needs two hexadecimal digits";
                return 0;
            }
            v = v * 16 + d;
            ps->p++;
        }
        return v;
    }
    case '\0':
        ps->p--;
        ps->error = "the pattern ends with a backslash";
        return 0;
    default:
        return (unsigned char)c;
    }
}

/*
 * Parses a bracket class after '[' up to and with ']'. Returns the node
 * index, or -1.
 */
static int re_parse_class(struct re_parser *ps)
{
    struct re_class *c;
    BOOL negate = FALSE;
    int idx, node, i;

    if (*ps->p == '^') {
        negate = TRUE;
        ps->p++;
    }
    if ((idx = re_class_new(ps)) < 0)
        return -1;
    c = &ps->re->classes[idx];
    /* A ']' as the first character is a literal. */
    if (*ps->p == ']') {
        re_class_add(ps, c, ']');
        ps->p++;
    }
    while (*ps->p != ']') {
        int lo, hi;
        if (*ps->p == '\0') {
            ps->error = "a [ has no ]";
            return -1;
        }
        if (*ps->p == '\\' && strchr("dwsDWS", ps->p[1]) != NULL && ps->p[1] != '\0') {
            re_class_escape(ps, c, ps->p[1]);
            ps->p += 2;
            continue;
        }
        if (*ps->p == '\\') {
            ps->p++;
            lo = re_escape_byte(ps);
        } else {
            lo = (unsigned char)*ps->p++;
        }
        hi = lo;
        if (ps->p[0] == '-' && ps->p[1] != ']' && ps->p[1] != '\0') {
            ps->p++;
            if (*ps->p == '\\') {
                ps->p++;
                hi = re_escape_byte(ps);
            } else {
                hi = (unsigned char)*ps->p++;
            }
            if (hi < lo) {
                ps->error = "a range in [] goes down";
                return -1;
            }
        }
        if (ps->error != NULL)
            return -1;
        for (i = lo; i <= hi; i++)
            re_class_add(ps, c, i);
    }
    ps->p++;
    if (negate)
        for (i = 0; i < 32; i++)
            c->bits[i] = (unsigned char)~c->bits[i];
    node = re_node_new(ps, RN_CLASS);
    if (node >= 0)
        ps->nodes[node].value = idx;
    return node;
}

/*
 * Parses one atom: a character, an escape, a class, an anchor or a
 * group. Returns the node index, or -1.
 */
static int re_parse_atom(struct re_parser *ps)
{
    char c = *ps->p;
    int node;

    if (ps->flags & NB_RE_LITERAL) {
        node = re_node_new(ps, RN_CHAR);
        if (node >= 0)
            ps->nodes[node].value = (unsigned char)*ps->p++;
        return node;
    }
    switch (c) {
    case '(': {
        int group = -1, inner;
        ps->p++;
        if (ps->p[0] == '?' && ps->p[1] == ':') {
            ps->p += 2;
        } else {
            if (ps->re->groups >= NB_RE_GROUPS) {
                ps->error = "the pattern has more than 9 groups";
                return -1;
            }
            group = ps->re->groups++;
        }
        inner = re_parse_alt(ps);
        if (inner < 0)
            return -1;
        if (*ps->p != ')') {
            ps->error = "a ( has no )";
            return -1;
        }
        ps->p++;
        node = re_node_new(ps, RN_GROUP);
        if (node >= 0) {
            ps->nodes[node].value = group;
            ps->nodes[node].left = inner;
        }
        return node;
    }
    case '[':
        ps->p++;
        return re_parse_class(ps);
    case '.':
        ps->p++;
        return re_node_new(ps, RN_ANY);
    case '^':
        ps->p++;
        return re_node_new(ps, RN_BOL);
    case '$':
        ps->p++;
        return re_node_new(ps, RN_EOL);
    case '\\': {
        char e = ps->p[1];
        if (e == 'b' || e == 'B') {
            ps->p += 2;
            return re_node_new(ps, e == 'b' ? RN_WORDB : RN_NWORDB);
        }
        if (e != '\0' && strchr("dwsDWS", e) != NULL) {
            int idx = re_class_new(ps);
            if (idx < 0)
                return -1;
            re_class_escape(ps, &ps->re->classes[idx], e);
            ps->p += 2;
            node = re_node_new(ps, RN_CLASS);
            if (node >= 0)
                ps->nodes[node].value = idx;
            return node;
        }
        ps->p++;
        node = re_node_new(ps, RN_CHAR);
        if (node >= 0)
            ps->nodes[node].value = re_escape_byte(ps);
        return ps->error != NULL ? -1 : node;
    }
    case '*': case '+': case '?':
        ps->error = "a quantifier has nothing to repeat";
        return -1;
    default:
        ps->p++;
        node = re_node_new(ps, RN_CHAR);
        if (node >= 0)
            ps->nodes[node].value = (unsigned char)c;
        return node;
    }
}

/*
 * Reads a decimal number for {m,n}. Returns -1 if there is no digit.
 */
static int re_parse_count(struct re_parser *ps)
{
    int v = -1;

    while (*ps->p >= '0' && *ps->p <= '9') {
        v = (v < 0 ? 0 : v) * 10 + (*ps->p++ - '0');
        if (v > RE_MAX_REPEAT)
            v = RE_MAX_REPEAT + 1;
    }
    return v;
}

/*
 * Parses an atom and its quantifier. Returns the node index, or -1.
 */
static int re_parse_repeat(struct re_parser *ps)
{
    int atom = re_parse_atom(ps), min, max, node;

    if (atom < 0 || (ps->flags & NB_RE_LITERAL))
        return atom;
    for (;;) {
        char c = *ps->p;
        if (c == '*') {
            min = 0;
            max = RE_INFINITE;
            ps->p++;
        } else if (c == '+') {
            min = 1;
            max = RE_INFINITE;
            ps->p++;
        } else if (c == '?') {
            min = 0;
            max = 1;
            ps->p++;
        } else if (c == '{' && ps->p[1] >= '0' && ps->p[1] <= '9') {
            ps->p++;
            min = re_parse_count(ps);
            max = min;
            if (*ps->p == ',') {
                ps->p++;
                max = re_parse_count(ps);
                if (max < 0)
                    max = RE_INFINITE;
            }
            if (*ps->p != '}') {
                ps->error = "a { has no }";
                return -1;
            }
            ps->p++;
            if (min > RE_MAX_REPEAT || max > RE_MAX_REPEAT || (max != RE_INFINITE && max < min)) {
                ps->error = "a {m,n} count is not valid (at most 255)";
                return -1;
            }
        } else {
            return atom;
        }
        node = re_node_new(ps, RN_REPEAT);
        if (node < 0)
            return -1;
        ps->nodes[node].left = atom;
        ps->nodes[node].min = min;
        ps->nodes[node].max = max;
        if (*ps->p == '?') {
            ps->nodes[node].greedy = FALSE;
            ps->p++;
        }
        atom = node;
    }
}

/*
 * Parses a sequence of repeats up to '|', ')' or the end. Returns the
 * node index, or -1.
 */
static int re_parse_cat(struct re_parser *ps)
{
    int result = -1;

    while (*ps->p != '\0' &&
           ((ps->flags & NB_RE_LITERAL) || (*ps->p != '|' && *ps->p != ')'))) {
        int next = re_parse_repeat(ps);
        if (next < 0)
            return -1;
        if (result < 0) {
            result = next;
        } else {
            int cat = re_node_new(ps, RN_CAT);
            if (cat < 0)
                return -1;
            ps->nodes[cat].left = result;
            ps->nodes[cat].right = next;
            result = cat;
        }
    }
    return result >= 0 ? result : re_node_new(ps, RN_EMPTY);
}

/*
 * Parses alternatives separated by '|'. Returns the node index, or -1.
 */
static int re_parse_alt(struct re_parser *ps)
{
    int left = re_parse_cat(ps);

    while (left >= 0 && *ps->p == '|' && !(ps->flags & NB_RE_LITERAL)) {
        int right, alt;
        ps->p++;
        right = re_parse_cat(ps);
        if (right < 0)
            return -1;
        alt = re_node_new(ps, RN_ALT);
        if (alt < 0)
            return -1;
        ps->nodes[alt].left = left;
        ps->nodes[alt].right = right;
        left = alt;
    }
    return left;
}

/*
 * Adds an instruction and returns its index, or -1 with an error.
 */
static int re_emit(struct re_parser *ps, int op, int arg, int arg2)
{
    struct nb_regex *re = ps->re;

    if (re->ncode >= RE_MAX_CODE) {
        ps->error = "the pattern makes a program that is too large";
        return -1;
    }
    re->code[re->ncode].op = (unsigned char)op;
    re->code[re->ncode].arg = arg;
    re->code[re->ncode].arg2 = arg2;
    return re->ncode++;
}

/*
 * Makes a split instruction that prefers the next instruction if
 * greedy, else the target. re_patch sets the target later.
 */
static int re_emit_split(struct re_parser *ps, BOOL greedy)
{
    int at = re_emit(ps, RE_SPLIT, 0, 0);

    if (at >= 0) {
        if (greedy)
            ps->re->code[at].arg = at + 1;
        else
            ps->re->code[at].arg2 = at + 1;
    }
    return at;
}

/*
 * Puts target into the open target of a split from re_emit_split.
 */
static void re_patch(struct re_parser *ps, int split, BOOL greedy, int target)
{
    if (greedy)
        ps->re->code[split].arg2 = target;
    else
        ps->re->code[split].arg = target;
}

/*
 * Compiles a syntax tree node into instructions. Returns FALSE on an
 * error.
 */
static BOOL re_compile_node(struct re_parser *ps, int idx)
{
    const struct re_node *n = &ps->nodes[idx];
    int i, a, b;

    switch (n->kind) {
    case RN_EMPTY:
        return TRUE;
    case RN_CHAR: {
        int c = n->value;
        if ((ps->flags & NB_RE_ICASE) && re_lower(c) != c)
            c = re_lower(c);
        return re_emit(ps, RE_CHAR, c, 0) >= 0;
    }
    case RN_ANY: return re_emit(ps, RE_ANY, 0, 0) >= 0;
    case RN_CLASS: return re_emit(ps, RE_CLASS, n->value, 0) >= 0;
    case RN_BOL: return re_emit(ps, RE_BOL, 0, 0) >= 0;
    case RN_EOL: return re_emit(ps, RE_EOL, 0, 0) >= 0;
    case RN_WORDB: return re_emit(ps, RE_WORDB, 0, 0) >= 0;
    case RN_NWORDB: return re_emit(ps, RE_NWORDB, 0, 0) >= 0;
    case RN_CAT:
        return re_compile_node(ps, n->left) && re_compile_node(ps, n->right);
    case RN_GROUP:
        if (n->value >= 0 && re_emit(ps, RE_SAVE, 2 * n->value, 0) < 0)
            return FALSE;
        if (!re_compile_node(ps, n->left))
            return FALSE;
        return n->value < 0 || re_emit(ps, RE_SAVE, 2 * n->value + 1, 0) >= 0;
    case RN_ALT:
        /* SPLIT L1, L2; L1: left; JMP end; L2: right; end: */
        if ((a = re_emit_split(ps, TRUE)) < 0 || !re_compile_node(ps, n->left) ||
            (b = re_emit(ps, RE_JMP, 0, 0)) < 0)
            return FALSE;
        ps->re->code[a].arg2 = ps->re->ncode;
        if (!re_compile_node(ps, n->right))
            return FALSE;
        ps->re->code[b].arg = ps->re->ncode;
        return TRUE;
    case RN_REPEAT: {
        int ends[RE_MAX_REPEAT], nends = 0;
        for (i = 0; i < n->min; i++)
            if (!re_compile_node(ps, n->left))
                return FALSE;
        if (n->max == RE_INFINITE) {
            /* L: SPLIT body, end; body: SAVE k; child; CHECK k; JMP L;
               end: The check stops a loop whose body matches nothing. */
            int slot = 2 * NB_RE_GROUPS + ps->re->loops;
            if (ps->re->loops >= RE_MAX_LOOPS) {
                ps->error = "the pattern has too many * and + quantifiers";
                return FALSE;
            }
            ps->re->loops++;
            if ((a = re_emit_split(ps, n->greedy)) < 0 || re_emit(ps, RE_SAVE, slot, 0) < 0 ||
                !re_compile_node(ps, n->left) || re_emit(ps, RE_CHECK, slot, 0) < 0 ||
                re_emit(ps, RE_JMP, a, 0) < 0)
                return FALSE;
            re_patch(ps, a, n->greedy, ps->re->ncode);
            return TRUE;
        }
        for (i = n->min; i < n->max; i++) {
            if ((a = re_emit_split(ps, n->greedy)) < 0 || !re_compile_node(ps, n->left))
                return FALSE;
            ends[nends++] = a;
        }
        for (i = 0; i < nends; i++)
            re_patch(ps, ends[i], n->greedy, ps->re->ncode);
        return TRUE;
    }
    default:
        return FALSE;
    }
}

/*
 * Compiles pattern with NB_RE_* flags. Returns NULL if the pattern is
 * not valid; then *error points to a description.
 */
struct nb_regex *nb_regex_compile(const char *pattern, unsigned flags, const char **error)
{
    struct re_parser ps;
    int root;

    memset(&ps, 0, sizeof ps);
    ps.p = pattern;
    ps.flags = flags;
    ps.nodes = (struct re_node *)nb_alloc(RE_MAX_NODES * sizeof *ps.nodes);
    ps.re = (struct nb_regex *)nb_alloc(sizeof *ps.re);
    if (ps.re != NULL) {
        memset(ps.re, 0, sizeof *ps.re);
        ps.re->code = (struct re_inst *)nb_alloc(RE_MAX_CODE * sizeof *ps.re->code);
        ps.re->groups = 1;
        ps.re->icase = (flags & NB_RE_ICASE) != 0;
    }
    if (ps.nodes == NULL || ps.re == NULL || ps.re->code == NULL) {
        ps.error = "not sufficient memory";
    } else {
        root = re_parse_alt(&ps);
        if (root >= 0 && ps.error == NULL && *ps.p != '\0')
            ps.error = "a ) has no (";
        if (root >= 0 && ps.error == NULL) {
            re_emit(&ps, RE_SAVE, 0, 0);
            if (re_compile_node(&ps, root)) {
                re_emit(&ps, RE_SAVE, 1, 0);
                re_emit(&ps, RE_MATCH, 0, 0);
            }
        }
    }
    nb_free(ps.nodes);
    if (ps.error != NULL) {
        if (error != NULL)
            *error = ps.error;
        nb_regex_free(ps.re);
        return NULL;
    }
    return ps.re;
}

/*
 * Releases a compiled pattern. re can be NULL.
 */
void nb_regex_free(struct nb_regex *re)
{
    if (re == NULL)
        return;
    nb_free(re->code);
    nb_free(re->classes);
    nb_free(re);
}

/*
 * Pushes one entry on the backtrack stack. Returns FALSE if there is
 * not sufficient memory.
 */
static BOOL re_push(struct re_frame **stack, int *n, int *cap, int pc, int sp, int saved)
{
    if (*n == *cap) {
        int c = *cap ? *cap * 2 : 256;
        void *p = nb_realloc(*stack, c * sizeof **stack);
        if (p == NULL)
            return FALSE;
        *stack = (struct re_frame *)p;
        *cap = c;
    }
    (*stack)[*n].pc = pc;
    (*stack)[*n].sp = sp;
    (*stack)[*n].saved = saved;
    (*n)++;
    return TRUE;
}

/*
 * Runs the program at text position start only. Returns 1 for a match
 * (slots has the groups), 0 for no match, or -1 at the step limit.
 * *steps counts the steps of the whole search.
 */
static int re_run(const struct nb_regex *re, const unsigned char *text, int len, int start,
                  int *slots, struct re_frame **stack, int *cap, long *steps)
{
    int n = 0, i;

    for (i = 0; i < RE_SLOTS; i++)
        slots[i] = -1;
    if (!re_push(stack, &n, cap, 0, start, 0))
        return -1;
    while (n > 0) {
        struct re_frame f = (*stack)[--n];
        int pc = f.pc, sp = f.sp;
        if (pc < 0) {
            slots[f.sp] = f.saved;
            continue;
        }
        for (;;) {
            const struct re_inst *in = &re->code[pc];
            if (++*steps > RE_STEP_LIMIT)
                return -1;
            switch (in->op) {
            case RE_CHAR:
                if (sp >= len || (re->icase ? re_lower(text[sp]) : text[sp]) != in->arg)
                    goto fail;
                pc++;
                sp++;
                continue;
            case RE_ANY:
                if (sp >= len || text[sp] == '\n')
                    goto fail;
                pc++;
                sp++;
                continue;
            case RE_CLASS: {
                const struct re_class *c = &re->classes[in->arg];
                if (sp >= len || !(c->bits[text[sp] >> 3] & (1 << (text[sp] & 7))))
                    goto fail;
                pc++;
                sp++;
                continue;
            }
            case RE_BOL:
                if (sp != 0)
                    goto fail;
                pc++;
                continue;
            case RE_EOL:
                if (sp != len)
                    goto fail;
                pc++;
                continue;
            case RE_WORDB:
            case RE_NWORDB: {
                BOOL before = sp > 0 && re_is_word(text[sp - 1]);
                BOOL after = sp < len && re_is_word(text[sp]);
                if ((before != after) != (in->op == RE_WORDB))
                    goto fail;
                pc++;
                continue;
            }
            case RE_SPLIT:
                if (!re_push(stack, &n, cap, in->arg2, sp, 0))
                    return -1;
                pc = in->arg;
                continue;
            case RE_JMP:
                pc = in->arg;
                continue;
            case RE_SAVE:
                if (!re_push(stack, &n, cap, -1, in->arg, slots[in->arg]))
                    return -1;
                slots[in->arg] = sp;
                pc++;
                continue;
            case RE_CHECK:
                if (slots[in->arg] == sp)
                    goto fail;
                pc++;
                continue;
            case RE_MATCH:
                return 1;
            default:
                goto fail;
            }
        }
    fail:;
    }
    return 0;
}

/*
 * Finds the first match in text at or after offset from. Returns 1 for
 * a match, 0 for no match, or -1 if the step limit stopped the search.
 */
int nb_regex_search(const struct nb_regex *re, const char *text, int len, int from,
                    struct nb_rematch *m)
{
    const unsigned char *t = (const unsigned char *)text;
    struct re_frame *stack = NULL;
    int slots[RE_SLOTS], cap = 0, start, r = 0, i;
    long steps = 0;

    /* The first instruction is SAVE 0. A literal first byte allows a
       fast scan for the start positions. */
    int first = re->ncode > 1 && re->code[1].op == RE_CHAR ? re->code[1].arg : -1;
    BOOL anchored = re->ncode > 1 && re->code[1].op == RE_BOL;

    for (start = from; start <= len; start++) {
        if (first >= 0) {
            while (start < len && (re->icase ? re_lower(t[start]) : t[start]) != first)
                start++;
            if (start >= len)
                break;
        }
        r = re_run(re, t, len, start, slots, &stack, &cap, &steps);
        if (r != 0 || anchored)
            break;
    }
    nb_free(stack);
    if (r == 1) {
        for (i = 0; i < NB_RE_GROUPS; i++) {
            m->start[i] = slots[2 * i];
            m->end[i] = slots[2 * i + 1];
            if (m->start[i] < 0 || m->end[i] < 0)
                m->start[i] = m->end[i] = -1;
        }
    }
    return r;
}

/*
 * Adds n bytes to out at *o. Returns FALSE if out is too small.
 */
static BOOL re_put(char *out, int size, int *o, const char *p, int n)
{
    if (*o + n >= size)
        return FALSE;
    memcpy(out + *o, p, n);
    *o += n;
    return TRUE;
}

/*
 * Replaces the first match, or all matches if all is TRUE, with
 * replacement. In replacement, $0 to $9 give the groups and $$ gives a
 * dollar sign. Writes the result in out. Returns the number of
 * replacements, or -1 if out is too small or the step limit stopped
 * the search.
 */
int nb_regex_replace(const struct nb_regex *re, const char *text, const char *replacement,
                     BOOL all, char *out, int size)
{
    int len = lstrlenA(text), pos = 0, o = 0, count = 0;
    struct nb_rematch m;

    for (;;) {
        const char *r;
        int found = pos <= len ? nb_regex_search(re, text, len, pos, &m) : 0;
        if (found < 0)
            return -1;
        if (found == 0)
            break;
        if (!re_put(out, size, &o, text + pos, m.start[0] - pos))
            return -1;
        for (r = replacement; *r != '\0'; r++) {
            if (r[0] == '$' && r[1] >= '0' && r[1] <= '9') {
                int g = r[1] - '0';
                if (m.start[g] >= 0 && !re_put(out, size, &o, text + m.start[g],
                                               m.end[g] - m.start[g]))
                    return -1;
                r++;
            } else if (r[0] == '$' && r[1] == '$') {
                if (!re_put(out, size, &o, "$", 1))
                    return -1;
                r++;
            } else if (!re_put(out, size, &o, r, 1)) {
                return -1;
            }
        }
        count++;
        if (m.end[0] == m.start[0]) {
            /* An empty match: copy one byte, so that the search moves. */
            if (m.end[0] < len && !re_put(out, size, &o, text + m.end[0], 1))
                return -1;
            pos = m.end[0] + 1;
        } else {
            pos = m.end[0];
        }
        if (!all)
            break;
    }
    if (pos < len && !re_put(out, size, &o, text + pos, len - pos))
        return -1;
    out[o] = '\0';
    return count;
}
