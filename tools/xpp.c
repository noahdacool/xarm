/*
 * xpp.c - xarm's build-time source preprocessor.
 *
 * usage: xpp <input> <output>
 *
 * Rewrites every invocation of
 *
 *     BC(val, pattern)          val: C identifier;  pattern: [!]?[01x]+  (MSB first)
 *
 * into the expression
 *
 *     ((val & MASK) == BITS)
 *
 * If the pattern is prefixed with '!' (blanks allowed after it), the match is
 * negated and the expression uses != instead of ==:
 *
 *     BC(val, !pattern)   ->   ((val & MASK) != BITS)
 *
 * where, per pattern character:   0 -> mask 1, bits 0
 *                                 1 -> mask 1, bits 1
 *                                 x -> mask 0, bits 0
 *
 * Rules:
 *   - Spaces/tabs are allowed between the tokens of an invocation; newlines
 *     and comments are not. The expansion is exactly one line, so input and
 *     output line numbers stay in sync (a single `#line` at the top suffices).
 *   - BC inside comments, string/char literals, other identifiers (ABC,
 *     BC_X) and numbers (0xBC) is left alone, as is `#define BC` / `#undef BC`.
 *   - A bare `BC` that is not followed by '(' is passed through unchanged.
 *   - Any syntax error is reported as "file:line:col: error: ..." and xpp
 *     exits 1 without leaving an output file behind, so `make` fails.
 *   - Output is written to <output>.tmp and renamed on success.
 *
 * Created by Claude Sonnet 5.5
 */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BC_MAX_BITS 64

typedef struct {
    const char *name;   /* file name, for diagnostics and #line */
    const char *src;    /* NUL-terminated contents */
    size_t      len;
    size_t      pos;
    int         line;        /* 1-based line of pos */
    size_t      line_start;  /* offset of the start of that line */
} Src;

static int g_errors;

/* ---- small helpers ------------------------------------------------------ */

static int at(const Src *s, size_t i)
{
    return i < s->len ? (unsigned char)s->src[i] : 0;
}

static int is_blank(int c)
{
    return c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == '\r';
}

static int is_digit(int c) { return c >= '0' && c <= '9'; }

static int is_id_start(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

static int is_id_char(int c) { return is_id_start(c) || is_digit(c); }

static int at_eol(const Src *s, size_t p)
{
    int c = at(s, p);
    return c == 0 || c == '\n';
}

static size_t skip_blanks(const Src *s, size_t p)
{
    while (is_blank(at(s, p)))
        p++;
    return p;
}

static void diag(const Src *s, size_t at_off, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "%s:%d:%zu: error: ", s->name, s->line, at_off - s->line_start + 1);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    g_errors++;
}

static void newline_seen(Src *s)    /* call after consuming a '\n' at s->pos - 1 */
{
    s->line++;
    s->line_start = s->pos;
}

/* ---- pass-through copying of things we must not touch --------------------- */

static void copy_block_comment(Src *s, FILE *out)
{
    size_t start = s->pos;
    fputs("/*", out);
    s->pos += 2;
    for (;;) {
        int c = at(s, s->pos);
        if (s->pos >= s->len) {
            diag(s, start, "unterminated /* comment");
            return;
        }
        fputc(c, out);
        s->pos++;
        if (c == '\n')
            newline_seen(s);
        if (c == '*' && at(s, s->pos) == '/') {
            fputc('/', out);
            s->pos++;
            return;
        }
    }
}

static void copy_line_comment(Src *s, FILE *out)
{
    while (s->pos < s->len && at(s, s->pos) != '\n')
        fputc(at(s, s->pos++), out);
}

/* String or char literal. An unterminated literal ends at the newline;
 * the compiler will diagnose it. */
static void copy_quoted(Src *s, FILE *out, int quote)
{
    fputc(quote, out);
    s->pos++;
    while (s->pos < s->len) {
        int c = at(s, s->pos);
        if (c == '\n')
            return;
        fputc(c, out);
        s->pos++;
        if (c == quote)
            return;
        if (c == '\\' && s->pos < s->len) {
            int n = at(s, s->pos);
            fputc(n, out);
            s->pos++;
            if (n == '\n')
                newline_seen(s);
        }
    }
}

/* Preprocessing number: so that the BC in 0xBC is never seen as an identifier. */
static void copy_pp_number(Src *s, FILE *out)
{
    int prev = 0;
    for (;;) {
        int c = at(s, s->pos);
        int sign_ok = (c == '+' || c == '-') &&
                      (prev == 'e' || prev == 'E' || prev == 'p' || prev == 'P');
        if (!(is_id_char(c) || c == '.' || sign_ok))
            return;
        fputc(c, out);
        prev = c;
        s->pos++;
    }
}

/* ---- the BC() macro ----------------------------------------------------- */

/* Called with s->pos just past the identifier "BC" (which starts at `bc`).
 * On success writes the expansion and advances s->pos past the ')'.
 * If this isn't an invocation, or on a syntax error, writes "BC" and leaves
 * s->pos alone so the rest is rescanned as ordinary text. */
static void expand_bc(Src *s, size_t bc, FILE *out)
{
    size_t p = s->pos;
    size_t vb, ve, pb, pe, i, nbits;
    uint64_t mask = 0, bits = 0;
    int nl = 0, digits, negate = 0;
    const char *suffix;

    while (is_blank(at(s, p)) || at(s, p) == '\n') {
        if (at(s, p) == '\n')
            nl = 1;
        p++;
    }
    if (at(s, p) != '(') {                  /* just an identifier named BC */
        fputs("BC", out);
        return;
    }
    if (nl) {
        diag(s, bc, "'BC' and '(' must be on the same line");
        goto fail;
    }

    /* val */
    p = skip_blanks(s, p + 1);
    if (at_eol(s, p))
        goto eol;
    if (!is_id_start(at(s, p))) {
        diag(s, p, "expected a variable name after 'BC('");
        goto fail;
    }
    vb = p;
    while (is_id_char(at(s, p)))
        p++;
    ve = p;

    /* ',' */
    p = skip_blanks(s, p);
    if (at_eol(s, p))
        goto eol;
    if (at(s, p) != ',') {
        diag(s, p, "expected ',' after variable name");
        goto fail;
    }

    /* pattern, optionally prefixed with '!' (negated match) */
    p = skip_blanks(s, p + 1);
    if (at(s, p) == '!') {
        negate = 1;
        p = skip_blanks(s, p + 1);
    }
    if (at_eol(s, p))
        goto eol;
    pb = p;
    while (is_id_char(at(s, p)))
        p++;
    pe = p;
    if (pb == pe) {
        diag(s, p, "expected a bit pattern ([01x]+)");
        goto fail;
    }
    for (i = pb; i < pe; i++) {
        int c = at(s, i);
        if (c != '0' && c != '1' && c != 'x') {
            diag(s, i, "invalid character '%c' in bit pattern (allowed: 0 1 x)%s", c,
                 c == 'X' ? "; use lowercase 'x'" : "");
            goto fail;
        }
    }
    nbits = pe - pb;
    if (nbits > BC_MAX_BITS) {
        diag(s, pb, "bit pattern has %zu bits; the maximum is %d", nbits, BC_MAX_BITS);
        goto fail;
    }

    /* ')' */
    p = skip_blanks(s, p);
    if (at_eol(s, p))
        goto eol;
    if (at(s, p) != ')') {
        int c = at(s, p);
        diag(s, p, "expected ')' after bit pattern%s",
             (c == '0' || c == '1' || c == 'x') ? " (whitespace is not allowed inside the pattern)" : "");
        goto fail;
    }

    for (i = pb; i < pe; i++) {
        int c = at(s, i);
        mask = (mask << 1) | (uint64_t)(c != 'x');
        bits = (bits << 1) | (uint64_t)(c == '1');
    }
    digits = (int)((nbits + 3) / 4);
    suffix = nbits > 32 ? "ull" : "u";
    /* Outer parens so e.g. `!BC(x, 01)` and `a == BC(...)` group correctly. */
    fprintf(out, "((%.*s & 0x%0*llx%s) %s 0x%0*llx%s)",
            (int)(ve - vb), s->src + vb,
            digits, (unsigned long long)mask, suffix,
            negate ? "!=" : "==",
            digits, (unsigned long long)bits, suffix);
    s->pos = p + 1;
    return;

eol:
    diag(s, p, "BC(...) must be written on one line (missing ')'?)");
fail:
    fputs("BC", out);
}

/* ---- main scan loop ----------------------------------------------------- */

static void process(Src *s, FILE *out)
{
    int after_def = 0;      /* previous token was `define` or `undef` */

    while (s->pos < s->len) {
        size_t start = s->pos;
        int c = at(s, start);

        if (c == '\n') {
            fputc(c, out);
            s->pos++;
            newline_seen(s);
            after_def = 0;
        } else if (is_blank(c)) {
            fputc(c, out);
            s->pos++;
        } else if (c == '/' && at(s, start + 1) == '*') {
            copy_block_comment(s, out);
        } else if (c == '/' && at(s, start + 1) == '/') {
            copy_line_comment(s, out);
        } else if (c == '"' || c == '\'') {
            copy_quoted(s, out, c);
            after_def = 0;
        } else if (is_digit(c) || (c == '.' && is_digit(at(s, start + 1)))) {
            copy_pp_number(s, out);
            after_def = 0;
        } else if (is_id_start(c)) {
            size_t end = start;
            size_t n;
            while (is_id_char(at(s, end)))
                end++;
            n = end - start;
            if (n == 2 && memcmp(s->src + start, "BC", 2) == 0 && !after_def) {
                s->pos = end;
                expand_bc(s, start, out);
                after_def = 0;
            } else {
                after_def = (n == 6 && memcmp(s->src + start, "define", 6) == 0) ||
                            (n == 5 && memcmp(s->src + start, "undef", 5) == 0);
                fwrite(s->src + start, 1, n, out);
                s->pos = end;
            }
        } else {
            fputc(c, out);
            s->pos++;
            after_def = 0;
        }
    }
}

/* ---- I/O ---------------------------------------------------------------- */

static char *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    char *buf = NULL;
    long sz;

    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0)
        goto done;
    buf = malloc((size_t)sz + 1);
    if (!buf)
        goto done;
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        buf = NULL;
        goto done;
    }
    buf[sz] = '\0';
    *len = (size_t)sz;
done:
    fclose(f);
    return buf;
}

static void emit_line_directive(FILE *out, int line, const char *file)
{
    fprintf(out, "#line %d \"", line);
    for (const char *p = file; *p; p++) {
        if (*p == '\\' || *p == '"')
            fputc('\\', out);
        fputc(*p, out);
    }
    fputs("\"\n", out);
}

int main(int argc, char **argv)
{
    const char *in_path, *out_path;
    char *tmp_path;
    Src s;
    FILE *out;

    if (argc != 3) {
        fprintf(stderr, "usage: %s <input> <output>\n", argv[0]);
        return 2;
    }
    in_path = argv[1];
    out_path = argv[2];

    s.name = in_path;
    s.pos = 0;
    s.line = 1;
    s.line_start = 0;
    s.src = read_file(in_path, &s.len);
    if (!s.src) {
        perror(in_path);
        return 1;
    }

    tmp_path = malloc(strlen(out_path) + 5);
    if (!tmp_path) {
        perror("malloc");
        return 1;
    }
    strcpy(tmp_path, out_path);
    strcat(tmp_path, ".tmp");

    out = fopen(tmp_path, "wb");
    if (!out) {
        perror(tmp_path);
        return 1;
    }

    emit_line_directive(out, 1, in_path);
    process(&s, out);

    if (fclose(out) != 0) {
        perror(tmp_path);
        g_errors++;
    }
    if (g_errors) {
        remove(tmp_path);
        remove(out_path);       /* never leave stale output after a failed run */
        fprintf(stderr, "%s: %d error%s\n", in_path, g_errors, g_errors == 1 ? "" : "s");
        return 1;
    }
    if (rename(tmp_path, out_path) != 0) {
        perror(out_path);
        remove(tmp_path);
        return 1;
    }
    return 0;
}

/* S. D. G. */
