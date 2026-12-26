# Day 107 — csv_parser

A **CSV parser** implemented as a character-by-character
state machine. Handles quoted fields, escaped quotes (`""`),
newlines inside quotes, CRLF vs LF line endings, empty
fields, and trailing delimiters. Rejects malformed input
(unterminated quotes, data after closing quote).

## Build and run

```
gcc -Wall -Wextra -std=c99 -o csv_parser csv_parser.c
./csv_parser              # run self-tests
./csv_parser file.csv     # parse a file and print rows
```

No extra flags or libraries.

## How it works

### The four-state machine

CSV looks like "split on comma", but the real rules (RFC 4180)
require handling quoted fields and escaped quotes. The parser
tracks four states:

| State | Meaning |
|-------|---------|
| **SOF** | Start of field |
| **UNQUOTED** | Inside an unquoted field |
| **QUOTED** | Inside a quoted field |
| **QUOTE_IN_QUOTED** | Just saw `"` while in QUOTED |

Transitions (simplified):

```
SOF:
  '"'     -> QUOTED
  ','     -> emit empty field, stay in SOF
  '\n'    -> emit empty field, end row, stay in SOF
  other   -> append char, enter UNQUOTED

UNQUOTED:
  ','     -> emit field, enter SOF
  '\n'    -> emit field, end row, enter SOF
  other   -> append char

QUOTED:
  '"'     -> enter QUOTE_IN_QUOTED
  other   -> append char (even ',' and '\n')

QUOTE_IN_QUOTED:
  '"'     -> append '"', enter QUOTED (escaped quote)
  ','     -> emit field, enter SOF
  '\n'    -> emit field, end row, enter SOF
  other   -> error (data after closing quote)
```

The `QUOTE_IN_QUOTED` state is what makes `""` work: when
you're inside a quoted field and see `"`, you can't know
yet whether it's the closing quote or the first half of an
escaped `""`. So you transition to `QUOTE_IN_QUOTED` and
look at the next character: if another `"`, it was an
escape (append one `"`); if `,` or newline, it was the
closing quote.

### The buffer

Each field is accumulated in a `buf_t`, a small dynamic
string:

```c
typedef struct {
    char *data;
    size_t len;
    size_t cap;
} buf_t;
```

`buf_append` grows the buffer by doubling (from 0 to 64,
then 128, 256, ...). When a field completes (on comma or
newline), `buf_take` transfers ownership to the row and
resets the buffer to empty. This gives arbitrary-length
fields without a fixed limit.

### Edge cases handled

| Input | Result |
|-------|--------|
| `"a,b,c"` | 1 row, 3 fields: `a`, `b`, `c` |
| `"a,b\nc,d"` | 2 rows: `[a,b]`, `[c,d]` |
| `"a,\"b,c\",d"` | 3 fields: `a`, `b,c`, `d` |
| `"\"a\"\"b\",c"` | 2 fields: `a"b`, `c` |
| `"a,\"b\nc\",d"` | 1 row (newline inside quotes), 3 fields |
| `"a,b\r\nc,d"` | 2 rows, CRLF handled as one row break |
| `"a,,b"` | 3 fields: `a`, ``, `b` |
| `",,"` | 3 empty fields |
| `"a,b,"` | 3 fields: `a`, `b`, `` (trailing comma) |
| `""` (empty) | 0 rows |
| `"\"unterminated"` | error (-1) |
| `"\"a\"x"` | error (-1) (data after closing quote) |

### Example

Parsing `a,"b,c",d`:

```
i=0, c='a': SOF -> UNQUOTED, field="a"
i=1, c=',': UNQUOTED -> SOF, emit "a"
i=2, c='"': SOF -> QUOTED, field=""
i=3, c='b': QUOTED -> QUOTED, field="b"
i=4, c=',': QUOTED -> QUOTED, field="b,"  (comma is data)
i=5, c='c': QUOTED -> QUOTED, field="b,c"
i=6, c='"': QUOTED -> QUOTE_IN_QUOTED
i=7, c=',': QUOTE_IN_QUOTED -> SOF, emit "b,c"
i=8, c='d': SOF -> UNQUOTED, field="d"
end of input: UNQUOTED, emit "d", end row

Result: 1 row, 3 fields: a, "b,c", d
```

Notice that the comma at i=4 is **data** (inside the quoted
field) while the comma at i=1 and i=7 are **delimiters**. The
state machine handles this: in `QUOTED` state, commas are
field content; in `UNQUOTED`, commas end the field.

## Tests

The self-tests print `ok`/`FAIL`. There are 10 tests with
~30 assertions.

| Test | What it verifies |
|------|------------------|
| 1. Simple row | `a,b,c` → 1 row, 3 fields |
| 2. Multiple rows | `a,b\nc,d\ne,f` → 3 rows |
| 3. Quoted comma | `a,"b,c",d` → `b,c` as one field |
| 4. Escaped quote | `"a""b",c` → `a"b`, `c` |
| 5. Newline in quote | `a,"b\nc",d` → 1 row, field with newline |
| 6. CRLF | `a,b\r\nc,d` → 2 rows |
| 7. Empty fields | `a,,b` → 3 fields, middle empty |
| 8. Trailing comma | `a,b,` → 3 fields, last empty |
| 9. Empty input | `""` → 0 rows |
| 10. Unterminated | `"\"unterminated"` → error |

Test 5 is the most revealing: if the parser treats newlines
as always row terminators, `a,"b\nc",d` would produce two
rows (`a, "b` and `c", d`) instead of one. The `QUOTED`
state must suppress newline-as-delimiter behavior. A parser
that gets this wrong would fail on any CSV with multi-line
quoted fields (e.g., embedded newlines in description fields).

Test 10 verifies error detection: an unclosed quote is
malformed and should be reported, not silently truncated.

## Implementation notes

- **Strict on data after closing quote.** `"a"x` is invalid
  per RFC 4180: after the closing `"`, only `,`, `\r`, `\n`,
  or EOF are valid. The demo treats `"a"x` as an error. Some
  parsers are lenient and append `x` to the field (giving
  `ax`). Being strict catches typos and malformed input;
  being lenient is more "forgiving". The demo is strict.

- **No BOM handling.** If a CSV file starts with a UTF-8
  BOM (`EF BB BF`), those bytes become part of the first
  field. Real-world CSV files from Excel sometimes have
  this. A production parser would detect and strip the
  BOM. The demo doesn't.

- **Assumes ASCII/UTF-8.** The parser is byte-oriented. It
  doesn't validate UTF-8 or handle multi-byte characters
  specially. For UTF-8 CSVs (with non-ASCII content),
  the parser works fine — multi-byte characters are just
  sequences of bytes that go through the state machine.
  But it doesn't validate them (invalid UTF-8 would be
  passed through unchanged).

- **No fixed field limit.** Fields can be arbitrarily long
  (the buffer grows by doubling). Memory is bounded only
  by available heap. A malicious CSV with a 1 GB field
  would allocate 1 GB. Not a vulnerability per se, but
  worth knowing for untrusted input.

- **No row count limit.** A CSV with millions of rows
  would allocate proportional memory (one `csv_row_t` per
  row + all the field strings). For large files, a
  streaming parser (callback per row) would be better.
  Not implemented.

- **No dialect variants.** RFC 4180 says comma-separated
  with double-quote quoting. Some CSVs use semicolons,
  tabs, or pipes; some use single quotes or backslash
  escaping. The demo only handles RFC 4180 (comma +
  double-quote). Extending to other dialects would be
  parameterizing the delimiter and quote characters.

- **`csv_parse` returns -1 on error**, but the `csv` output
  may be partially populated. On error, the caller should
  still call `csv_free` to avoid leaks. The demo does this
  in the test.

- **The `\r\n` vs `\n` handling.** When the parser sees
  `\r`, it checks if the next byte is `\n`; if so, it
  consumes both as a single row break. If `\r` is followed
  by anything else, it's a lone `\r` (also a row break,
  but the next character starts a new row). Similarly for
  `\n` alone. This handles all three conventions: LF
  (Unix), CRLF (Windows), and lone CR (old Mac, rare).

- **Empty input yields 0 rows, not 1.** The state machine
  starts in `SOF` with an empty field. If input is empty,
  no transitions occur, and the final flush doesn't emit
  anything (because the state is SOF with no pending data).
  So `csv_parse("", 0, &csv)` gives `csv.n_rows == 0`.
  A parser that always emits at least one row would give
  `csv.n_rows == 1` with an empty field. Both behaviors
  are defensible; the demo chose 0 rows.

- **Trailing newline handling.** `"a,b\n"` (with trailing
  newline) parses to 1 row (`a,b`), not 2 rows. The
  trailing `\n` ends the first row, and the subsequent
  empty state (SOF, no data) doesn't emit a second row.
  This matches most CSV parsers (Excel, Python's csv
  module, etc.).

- **Multiple consecutive newlines.** `"a\n\nb"` parses to
  3 rows: `[a]`, `[]`, `[b]`. The empty row between
  `a` and `b` has 1 field (empty string). Some parsers
  would treat consecutive newlines as a single row break
  (skipping empty rows); the demo treats each newline as
  a row break. Both behaviors are seen in the wild;
  the demo uses the simpler rule.

- **No escaping of `\r` or `\n` in output.** Since there's
  no emit function, this isn't tested. But if you
  implemented emit, you'd need to quote fields containing
  commas, quotes, or newlines, and double the quotes
  inside. Not implemented.

## What you can extend

- **Emit function**: `csv_emit(csv, buf)` that writes a
  CSV back out. Needs quoting rules (quote fields with
  commas, quotes, or newlines; escape `"` as `""`). This
  is the symmetric operation — useful for round-tripping.
- **Streaming parser**: `csv_parse_stream(FILE*, callback)`
  that calls a per-row callback as rows complete. Handles
  arbitrarily large files without loading into memory.
- **Dialect support**: parameterize separator char and
  quote char (for semicolon-separated, TSV, etc.).
- **BOM stripping**: detect and strip UTF-8 BOM (`EF BB BF`)
  at the start of input.
- **UTF-16/UTF-32 support**: detect BOM and transcode.
  Requires decoding the fixed-width characters.
- **Column name header handling**: treat the first row as
  header, then return each subsequent row as a dict-like
  structure (column name → value). Useful for "CSV as
  records" use cases.
- **Numeric parsing**: convert fields to `int`/`double`
  based on schema. Or auto-detect (try int, then double,
  then string).
- **Lenient parsing**: allow `"a"x` → `ax` instead of
  erroring. Useful for CSVs from buggy exporters.
- **Writer with quoting**: a `csv_writer` that takes
  rows and writes them, automatically quoting fields
  that need it.
- **Tests with random inputs**: fuzz the parser with
  random strings, verify it either parses cleanly or
  reports an error (no crashes, no infinite loops).
- **Compare with Python's `csv` module**: read a CSV with
  both, verify the same fields come out. Python's `csv`
  module has quirks (e.g., how it handles empty lines) that
  are worth comparing.
- **RFC 4180 compliance tests**: there's no official test
  suite, but the RFC itself has examples. Verify them all.

## Assumptions to verify

- **Input is valid UTF-8 (or ASCII).** The parser doesn't
  validate encoding, but it treats each byte as a
  character. For UTF-8 CSVs with non-ASCII content,
  this works (multi-byte chars are just sequences of
  bytes). For latin-1 or other encodings, it works as
  a byte-oriented parser (field content is bytes, not
  "characters" in the Unicode sense). For UTF-16, it
  would fail (the `\0` bytes would be treated as data).
- **No BOM at the start of input.** A UTF-8 BOM
  (`EF BB BF`) would be parsed as part of the first
  field. If your CSV files have BOMs (common from
  Excel), the first field would start with `\xef\xbb\xbf`
  instead of its actual content.
- **Line endings are one of: `\n`, `\r\n`, or `\r`.**
  Mixed line endings in the same file (some CRLF, some
  LF) are handled per-row, so mixed is OK. But an
  unusual sequence like `\n\r` (LF then CR) would be
  two row breaks, giving an empty row between them.
- **No trailing data after a closing quote.** `"a"x` is
  an error in this parser. Some lenient parsers allow
  it (treating `x` as part of the field). If your CSVs
  are from a lenient source, this parser may reject
  them.
- **The `csv_parse` return value is checked by the caller.**
  On error (-1), the `csv` output may be partially
  populated. The caller should still call `csv_free`.
  In the demo, the tests check `rc == -1` and free.
- **Empty input produces 0 rows.** This is a design
  choice. A parser that produces 1 empty row for empty
  input would behave differently (e.g., `csv.n_rows == 1
  && csv.rows[0].n_fields == 1 && strcmp(fields[0], "") == 0`).
  If you're comparing to another parser, check its
  empty-input behavior.
- **Trailing newline doesn't produce an extra empty row.**
  `"a,b\n"` gives 1 row, not 2. Same rule as empty input.
- **Multiple consecutive newlines produce empty rows.**
  `"a\n\nb"` gives 3 rows: `[a]`, `[]`, `[b]`. The
  middle row has 1 field (empty string). Different
  parsers differ here; some skip empty rows.
- **`buf_take` uses `strdup("")` for empty buffers.**
  If the buffer is NULL (never appended to), `buf_take`
  returns `strdup("")`. This is a malloc'd empty string,
  not NULL. Callers can `strcmp(field, "")` and get 0.
  Good.
- **No performance claims.** Parsing is O(n) in the
  input length (each character visited once, amortized
  buffer growth is O(1) per append). For a 10 MB CSV
  file, parsing takes tens of milliseconds on any
  modern CPU. No specific benchmark numbers claimed.
- **`long` size for `ftell`.** In the `main` function,
  `ftell` returns a `long`. On 64-bit Linux, `long` is
  64-bit, so files > 2 GB work. On 32-bit platforms,
  `long` is 32-bit and files > 2 GB would overflow.
  The demo assumes the file fits in a `long`-sized
  allocation. For very large files, a streaming
  parser would be needed.

## Commit message

```
Day 107: csv_parser — state machine parsing for RFC 4180 CSV
```
