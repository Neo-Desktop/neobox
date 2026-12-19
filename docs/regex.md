# The regular expression engine

`src/lib/nbregex.cpp` is a small regular expression engine for the
applets. The `rename` applet uses it. The engine uses no C++ standard
library and operates on Windows 95.

## Syntax

| Item | Meaning |
| --- | --- |
| `.` | Any byte except a line feed |
| `[abc]`, `[a-z]`, `[^...]` | A byte in the set, or not in the set |
| `\d`, `\w`, `\s` | A digit, a word character (letter, digit, `_`), white space |
| `\D`, `\W`, `\S` | The opposite sets |
| `\b`, `\B` | A word boundary, no word boundary |
| `^`, `$` | The start and the end of the text |
| `( )` | A group. Groups 1 to 9 are available in the replacement as `$1` to `$9`. |
| `(?: )` | A group that does not capture |
| `a\|b` | One of the alternatives |
| `*`, `+`, `?`, `{m}`, `{m,}`, `{m,n}` | Repetition (at most 255 for `m` and `n`) |
| `*?`, `+?`, `??`, `{m,n}?` | Lazy repetition |
| `\n`, `\t`, `\r`, `\xHH`, `\.` | Escapes |

With `NB_RE_ICASE`, the compare ignores the case of ASCII letters. With
`NB_RE_LITERAL`, the pattern is plain text.

## Design

1. The parser makes a syntax tree.
2. The compiler makes a program from the tree. The program has these
   instructions: `CHAR`, `ANY`, `CLASS`, `BOL`, `EOL`, `WORDB`,
   `NWORDB`, `SPLIT`, `JMP`, `SAVE`, `CHECK` and `MATCH`.
3. The matcher runs the program with backtracking. It keeps the
   backtrack entries on its own stack, not on the C stack. Thus a long
   text cannot cause a stack overflow.

An unbounded loop records its start position. The `CHECK` instruction
stops an iteration that matched nothing, so `(a*)*` does not loop
forever. A limit of 4,000,000 steps stops a pattern with exponential
backtracking. Then the search gives -1.

## Performance

A pattern that starts with a literal byte gets a fast scan for its
start positions. On a test computer, the pattern
`^(.*)_(\d+)\.(jpg|png)$` with `NB_RE_ICASE` takes 0.7 microseconds
for a 41-byte file name. `(a*)*b` on 31 bytes stops at the step limit
after 13 milliseconds.
