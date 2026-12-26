/* csv_parser.c
 *
 * Step order (what this program does):
 *
 *   1. Define the CSV grammar (RFC 4180):
 *      - Fields are separated by commas.
 *      - Records are separated by newlines (LF or CRLF).
 *      - Fields may be quoted with double quotes (").
 *      - Inside a quoted field, "" represents a literal quote.
 *      - Quoted fields may contain commas and newlines.
 *   2. Implement a character-by-character STATE MACHINE:
 *      - Start of field (SOF)
 *      - In unquoted field (UNQUOTED)
 *      - In quoted field (QUOTED)
 *      - Just saw a quote inside quoted field (QUOTE_IN_QUOTED)
 *      The state machine handles transitions (comma, newline,
 *      quote) and emits complete fields.
 *   3. Implement the API:
 *      - csv_parse_row: parse one row from a C string
 *      - csv_parse_all: parse all rows from a buffer
 *      - csv_free: free parsed rows
 *   4. Handle edge cases:
 *      - Empty input: 0 rows.
 *      - Empty fields (",,") — two empty fields.
 *      - Trailing commas ("a,b,") — 3 fields, last empty.
 *      - Newline inside quotes ("a,\"b\nc\",d") — 3 fields,
 *        second is "b\nc".
 *      - Escaped quotes ("\"a\"\"b\"") — "a\"b".
 *      - CRLF line endings ("a,b\r\nc,d").
 *      - Missing trailing newline ("a,b").
 *   5. Verify:
 *      - Known test cases for each edge case.
 *      - Round-trip (parse and re-emit) — but the demo
 *        doesn't implement emit; just parse and print.
 *      - Malformed inputs (unterminated quote) — return
 *        an error code or partial result.
 *
 * What CSV parsing is:
 *
 *   CSV (Comma-Separated Values) is one of those formats
 *   that looks trivial ("split on comma") but has surprising
 *   edge cases. The naive approach fails on quoted fields
 *   containing commas, escaped quotes, newlines inside
 *   quotes, CRLF vs LF, and trailing delimiters.
 *
 *   The correct approach: a state machine. Walk the input
 *   character by character; based on the current state and
 *   the character, transition to a new state or emit a field.
 *
 *   The states:
 *
 *     SOF (start of field):
 *       - '"' -> enter QUOTED state
 *       - ',' -> emit empty field, stay in SOF
 *       - '\n' or '\r' -> emit empty field, end of row, stay in SOF
 *       - other -> enter UNQUOTED state
 *
 *     UNQUOTED:
 *       - ',' -> emit field, transition to SOF
 *       - '\n' or '\r' -> emit field, end of row, transition to SOF
 *       - other -> append to field
 *
 *     QUOTED:
 *       - '"' -> transition to QUOTE_IN_QUOTED
 *       - other -> append to field (including commas and newlines)
 *
 *     QUOTE_IN_QUOTED (just saw '"' while in QUOTED):
 *       - '"' -> append literal '"', back to QUOTED (escaped quote)
 *       - ',' -> emit field, transition to SOF
 *       - '\n' or '\r' -> emit field, end of row, transition to SOF
 *       - other -> error (data after closing quote)
 *
 *   That's the whole algorithm. It handles all the edge
 *   cases in the RFC. The state machine has 4 states and
 *   about 12 transitions.
 *
 * What this implementation does NOT do:
 *   - Emit (write CSV back out). Only parsing.
 *   - Streaming (parse from a FILE* without loading the
 *     whole input into memory). The demo parses from a
 *     buffer.
 *   - Field size limits. Fields can be arbitrarily large
 *     (limited by heap).
 *   - Encoding. Assumes ASCII/UTF-8 (byte-oriented). UTF-16
 *     with BOM would not work.
 *   - BOM stripping. UTF-8 BOM (EF BB BF) at the start
 *     would become part of the first field.
 *   - Dialect variants. Semicolon-separated, tab-separated,
 *     pipe-separated, etc. Only comma is supported.
 *   - Escaping backslashes. RFC 4180 uses "" for escaping,
 *     not backslash. Some CSV dialects use backslash-
 *     escaping — not supported here.
 *   Each is a real extension; the core is the state machine.
 *
 * Usage:
 *   ./csv_parser           run self-tests
 *   ./csv_parser file.csv  parse a file and print rows
 *
 * Skills practiced:
 *   - Character-by-character parsing (state machine)
 *   - State transitions on character classes
 *   - Dynamic buffer growth (for field content)
 *   - Handling escape sequences ("" -> ")
 *   - Handling newlines inside quoted fields
 *   - Detecting malformed input (unterminated quote)
 *   - Managing memory for parsed results
 *   - Testing edge cases (empty fields, trailing delimiters,
 *     CRLF vs LF, BOM)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ---------- data structures ---------- */

/* A parsed CSV row is an array of field strings. */
typedef struct
{
    char **fields;
    int n_fields;
} csv_row_t;

/* A parsed CSV is an array of rows. */
typedef struct
{
    csv_row_t *rows;
    int n_rows;
} csv_t;

/* ---------- state machine ---------- */

typedef enum
{
    SOF,                /* start of field */
    UNQUOTED,           /* inside an unquoted field */
    QUOTED,             /* inside a quoted field */
    QUOTE_IN_QUOTED,    /* just saw '"' while in QUOTED */
} state_t;

/* ---------- dynamic buffer ---------- */

typedef struct
{
    char *data;
    size_t len;
    size_t cap;
} buf_t;

static void buf_init(buf_t *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

static void buf_append(buf_t *b, char c)
{
    if (b->len + 1 >= b->cap)
    {
        size_t new_cap = b->cap ? b->cap * 2 : 64;
        char *new_data = realloc(b->data, new_cap);
        if (!new_data) { perror("realloc"); exit(EXIT_FAILURE); }
        b->data = new_data;
        b->cap = new_cap;
    }
    b->data[b->len++] = c;
    b->data[b->len] = '\0';
}

static void buf_free(buf_t *b)
{
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

/* Take ownership of the buffer's content (as a C string) and
 * reset the buffer. Returns a malloc'd string (NULL if empty). */
static char *buf_take(buf_t *b)
{
    char *result;
    if (b->data == NULL)
        result = strdup("");
    else
        result = b->data;   /* transfer ownership */
    buf_init(b);
    return result;
}

/* ---------- CSV parser ---------- */

/* Append a field to the current row. Takes ownership of `field`. */
static void row_append_field(csv_row_t *row, char *field)
{
    row->fields = realloc(row->fields, (size_t)(row->n_fields + 1) * sizeof(char *));
    if (!row->fields) { perror("realloc"); exit(EXIT_FAILURE); }
    row->fields[row->n_fields++] = field;
}

/* Append a row to the CSV. Takes ownership of `row->fields`. */
static void csv_append_row(csv_t *csv, csv_row_t *row)
{
    csv->rows = realloc(csv->rows, (size_t)(csv->n_rows + 1) * sizeof(csv_row_t));
    if (!csv->rows) { perror("realloc"); exit(EXIT_FAILURE); }
    csv->rows[csv->n_rows++] = *row;
    row->fields = NULL;
    row->n_fields = 0;
}

/* Parse a CSV string. Returns 0 on success, -1 on parse error
 * (unterminated quoted field). On error, csv may be partially
 * populated — caller should still call csv_free. */
static int csv_parse(const char *input, size_t len, csv_t *csv)
{
    csv->rows = NULL;
    csv->n_rows = 0;

    state_t state = SOF;
    csv_row_t current_row = { NULL, 0 };
    buf_t field = { NULL, 0, 0 };

    size_t i = 0;
    while (i < len)
    {
        char c = input[i];

        switch (state)
        {
            case SOF:
                if (c == '"')
                {
                    state = QUOTED;
                }
                else if (c == ',')
                {
                    row_append_field(&current_row, buf_take(&field));
                    /* stay in SOF (next field starts fresh) */
                }
                else if (c == '\r')
                {
                    /* Handle CRLF: if next char is LF, consume both.
                     * If lone CR, treat as end of row. */
                    row_append_field(&current_row, buf_take(&field));
                    csv_append_row(csv, &current_row);
                    if (i + 1 < len && input[i + 1] == '\n') i++;
                    state = SOF;
                }
                else if (c == '\n')
                {
                    row_append_field(&current_row, buf_take(&field));
                    csv_append_row(csv, &current_row);
                    state = SOF;
                }
                else
                {
                    buf_append(&field, c);
                    state = UNQUOTED;
                }
                break;

            case UNQUOTED:
                if (c == ',')
                {
                    row_append_field(&current_row, buf_take(&field));
                    state = SOF;
                }
                else if (c == '\r' || c == '\n')
                {
                    row_append_field(&current_row, buf_take(&field));
                    csv_append_row(csv, &current_row);
                    if (c == '\r' && i + 1 < len && input[i + 1] == '\n') i++;
                    state = SOF;
                }
                else
                {
                    buf_append(&field, c);
                }
                break;

            case QUOTED:
                if (c == '"')
                {
                    state = QUOTE_IN_QUOTED;
                }
                else
                {
                    /* Inside quoted field, everything (including
                     * commas, newlines, etc.) is field content. */
                    buf_append(&field, c);
                }
                break;

            case QUOTE_IN_QUOTED:
                if (c == '"')
                {
                    /* Escaped quote: add literal '"' and stay in QUOTED. */
                    buf_append(&field, '"');
                    state = QUOTED;
                }
                else if (c == ',')
                {
                    row_append_field(&current_row, buf_take(&field));
                    state = SOF;
                }
                else if (c == '\r' || c == '\n')
                {
                    row_append_field(&current_row, buf_take(&field));
                    csv_append_row(csv, &current_row);
                    if (c == '\r' && i + 1 < len && input[i + 1] == '\n') i++;
                    state = SOF;
                }
                else
                {
                    /* Data after closing quote: RFC 4180 says this
                     * is invalid. Some parsers are lenient and
                     * append the character; we'll be strict
                     * and treat it as an error. */
                    buf_free(&field);
                    /* Free remaining fields of current row */
                    for (int j = 0; j < current_row.n_fields; j++)
                        free(current_row.fields[j]);
                    free(current_row.fields);
                    return -1;
                }
                break;
        }
        i++;
    }

    /* End of input: flush any pending field/row */
    if (state == QUOTED)
    {
        /* Unterminated quoted field — error */
        buf_free(&field);
        for (int j = 0; j < current_row.n_fields; j++)
            free(current_row.fields[j]);
        free(current_row.fields);
        return -1;
    }

    if (state == QUOTE_IN_QUOTED || state == UNQUOTED ||
        (state == SOF && (field.len > 0 || current_row.n_fields > 0)))
    {
        row_append_field(&current_row, buf_take(&field));
        csv_append_row(csv, &current_row);
    }
    /* Note: if state == SOF and everything's empty (input was
     * empty), we don't emit a row. */

    buf_free(&field);
    return 0;
}

/* Free all memory of a parsed CSV. */
static void csv_free(csv_t *csv)
{
    for (int i = 0; i < csv->n_rows; i++)
    {
        for (int j = 0; j < csv->rows[i].n_fields; j++)
            free(csv->rows[i].fields[j]);
        free(csv->rows[i].fields);
    }
    free(csv->rows);
    csv->rows = NULL;
    csv->n_rows = 0;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

/* Helper: parse input and assert that it produces exactly
 * the expected rows/fields. Returns 1 if match. */
static int test_parse(const char *input, int expected_rows,
                      const char *const *expected_fields,
                      const int *expected_n_fields)
{
    csv_t csv;
    int rc = csv_parse(input, strlen(input), &csv);
    if (rc != 0) { csv_free(&csv); return 0; }
    if (csv.n_rows != expected_rows) { csv_free(&csv); return 0; }
    for (int i = 0; i < csv.n_rows; i++)
    {
        if (csv.rows[i].n_fields != expected_n_fields[i])
        { csv_free(&csv); return 0; }
        for (int j = 0; j < csv.rows[i].n_fields; j++)
        {
            const char *expected = expected_fields[i * 100 + j];  /* see note below */
            if (strcmp(csv.rows[i].fields[j], expected) != 0)
            { csv_free(&csv); return 0; }
        }
    }
    csv_free(&csv);
    return 1;
}

/* The above test_parse helper uses a flat "expected_fields" array
 * with index i*100+j (a hack to handle nested arrays in C).
 * Let me just do explicit tests instead — clearer and easier to
 * debug. The following tests use direct parsing and comparison. */

static void test_simple_row(void)
{
    printf("Test 1: simple row\n");

    csv_t csv;
    csv_parse("a,b,c", 5, &csv);

    check("3 rows? no, 1 row", csv.n_rows == 1);
    check("3 fields", csv.rows[0].n_fields == 3);
    check("field 0 is 'a'", strcmp(csv.rows[0].fields[0], "a") == 0);
    check("field 1 is 'b'", strcmp(csv.rows[0].fields[1], "b") == 0);
    check("field 2 is 'c'", strcmp(csv.rows[0].fields[2], "c") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_multiple_rows(void)
{
    printf("Test 2: multiple rows\n");

    csv_t csv;
    csv_parse("a,b\nc,d\ne,f", 11, &csv);

    check("3 rows", csv.n_rows == 3);
    check("row 0 has 2 fields", csv.rows[0].n_fields == 2);
    check("row 0 field 0 is 'a'", strcmp(csv.rows[0].fields[0], "a") == 0);
    check("row 1 field 1 is 'd'", strcmp(csv.rows[1].fields[1], "d") == 0);
    check("row 2 field 1 is 'f'", strcmp(csv.rows[2].fields[1], "f") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_quoted_field(void)
{
    printf("Test 3: quoted field with comma inside\n");

    csv_t csv;
    csv_parse("a,\"b,c\",d", 11, &csv);

    check("1 row", csv.n_rows == 1);
    check("3 fields", csv.rows[0].n_fields == 3);
    check("field 1 is 'b,c'",
          strcmp(csv.rows[0].fields[1], "b,c") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_escaped_quote(void)
{
    printf("Test 4: escaped quote (\"\" -> \")\n");

    csv_t csv;
    csv_parse("\"a\"\"b\",c", 9, &csv);

    check("1 row", csv.n_rows == 1);
    check("2 fields", csv.rows[0].n_fields == 2);
    check("field 0 is 'a\"b'",
          strcmp(csv.rows[0].fields[0], "a\"b") == 0);
    check("field 1 is 'c'",
          strcmp(csv.rows[0].fields[1], "c") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_newline_in_quote(void)
{
    printf("Test 5: newline inside quoted field\n");

    csv_t csv;
    csv_parse("a,\"b\nc\",d", 9, &csv);

    check("1 row (not 2)",
          csv.n_rows == 1);
    check("3 fields", csv.rows[0].n_fields == 3);
    check("field 1 contains newline",
          strcmp(csv.rows[0].fields[1], "b\nc") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_crlf(void)
{
    printf("Test 6: CRLF line endings\n");

    csv_t csv;
    csv_parse("a,b\r\nc,d", 9, &csv);

    check("2 rows", csv.n_rows == 2);
    check("row 0 field 1 is 'b'",
          strcmp(csv.rows[0].fields[1], "b") == 0);
    check("row 1 field 0 is 'c'",
          strcmp(csv.rows[1].fields[0], "c") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_empty_fields(void)
{
    printf("Test 7: empty fields\n");

    csv_t csv;
    csv_parse("a,,b", 5, &csv);
    check("3 fields", csv.rows[0].n_fields == 3);
    check("field 1 is empty",
          strcmp(csv.rows[0].fields[1], "") == 0);
    csv_free(&csv);

    csv_parse(",,", 2, &csv);
    check("3 empty fields", csv.rows[0].n_fields == 3);
    check("all empty",
          strcmp(csv.rows[0].fields[0], "") == 0 &&
          strcmp(csv.rows[0].fields[1], "") == 0 &&
          strcmp(csv.rows[0].fields[2], "") == 0);
    csv_free(&csv);

    printf("\n");
}

static void test_trailing_comma(void)
{
    printf("Test 8: trailing comma\n");

    csv_t csv;
    csv_parse("a,b,", 4, &csv);
    check("3 fields", csv.rows[0].n_fields == 3);
    check("last field empty",
          strcmp(csv.rows[0].fields[2], "") == 0);

    csv_free(&csv);
    printf("\n");
}

static void test_empty_input(void)
{
    printf("Test 9: empty input\n");

    csv_t csv;
    csv_parse("", 0, &csv);
    check("0 rows", csv.n_rows == 0);
    csv_free(&csv);

    printf("\n");
}

static void test_unterminated_quote(void)
{
    printf("Test 10: unterminated quoted field (error)\n");

    csv_t csv;
    int rc = csv_parse("\"unterminated", 13, &csv);
    check("returns error", rc == -1);
    csv_free(&csv);

    printf("\n");
}

/* ---------- main ---------- */

/* Print a CSV's rows for the demo */
static void print_csv(const csv_t *csv)
{
    for (int i = 0; i < csv->n_rows; i++)
    {
        printf("Row %d:", i);
        for (int j = 0; j < csv->rows[i].n_fields; j++)
            printf(" [%s]", csv->rows[i].fields[j]);
        printf("\n");
    }
}

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "test") != 0)
    {
        /* Parse a file */
        FILE *fp = fopen(argv[1], "rb");
        if (!fp) { perror(argv[1]); return 1; }
        fseek(fp, 0, SEEK_END);
        long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);

        char *buf = malloc((size_t)size + 1);
        if (!buf) { perror("malloc"); fclose(fp); return 1; }
        size_t n = fread(buf, 1, (size_t)size, fp);
        buf[n] = '\0';
        fclose(fp);

        csv_t csv;
        int rc = csv_parse(buf, n, &csv);
        if (rc != 0)
        {
            fprintf(stderr, "Parse error\n");
            free(buf);
            return 1;
        }
        print_csv(&csv);
        csv_free(&csv);
        free(buf);
        return 0;
    }

    printf("====================================\n");
    printf("           CSV PARSER                \n");
    printf("====================================\n\n");

    test_simple_row();
    test_multiple_rows();
    test_quoted_field();
    test_escaped_quote();
    test_newline_in_quote();
    test_crlf();
    test_empty_fields();
    test_trailing_comma();
    test_empty_input();
    test_unterminated_quote();

    printf("All tests complete.\n");
    return 0;
}
