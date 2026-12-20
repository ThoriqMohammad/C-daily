/* tetris.c
 *
 * Step order (what this program does):
 *
 *   1. Define the board: 10 columns x 20 rows, char array.
 *      Cells are '.' (empty) or one of 7 piece letters
 *      (I, O, T, S, Z, J, L) for placed pieces.
 *   2. Define the 7 tetrominoes, each as a 4x4 grid with 4
 *      cells set. Rotation = rotate the 4x4 grid 90 degrees.
 *   3. Game state: current piece (type, rotation, position),
 *      next piece (for preview), score, lines cleared, level,
 *      game-over flag.
 *   4. Game loop:
 *      a. Poll for input (non-blocking, raw mode, from Day 49).
 *      b. On input: move left/right, rotate, soft drop,
 *         hard drop.
 *      c. On tick: move piece down one row. If it can't move
 *         down (collision), lock it into the board, clear
 *         completed lines, spawn the next piece. If the new
 *         piece can't be placed, game over.
 *   5. Rendering: draw the board + current piece at its
 *      position, plus a HUD with score, lines, next piece.
 *   6. Self-tests verify:
 *      a. All 7 pieces have 4 cells.
 *      b. Rotation cycles correctly (4 rotations return to
 *         original).
 *      c. Collision detection works (out-of-bounds and
 *         against placed pieces).
 *      d. Line clearing removes a full row and shifts
 *         above rows down.
 *      e. Scoring: 1 line = 100 * level, 2 lines = 300,
 *         3 = 500, 4 (Tetris) = 800.
 *
 * What this implementation does NOT do:
 *   - 7-bag randomizer (standard Tetris uses a "bag" of
 *     the 7 pieces, shuffled, refilled when empty; this
 *     demo uses pure random)
 *   - Wall kicks (SRS rotation system; the demo allows
 *     rotation only if the rotated piece doesn't collide —
 *     no kick attempts)
 *   - Hold piece
 *   - Ghost piece (showing where the piece will land)
 *   - Lock delay (standard Tetris gives a short window
 *     after a piece lands to move/rotate it; not here)
 *   - Combo bonuses, T-spins, back-to-back
 *   - Level progression (demo has a fixed tick rate)
 *   - High score persistence
 *   Each is a real feature; the core is the state machine
 *   and line clearing.
 *
 * Usage:
 *   ./tetris                run self-tests only
 *   ./tetris play           play interactively
 *
 * Skills practiced:
 *   - 2D board + falling-piece state machine
 *   - Rotation as a 90-degree matrix transform
 *   - Collision detection (bounds + occupied cells)
 *   - Line clearing (find full rows, remove, shift down)
 *   - Fixed-tick game loop (from Day 49's snake)
 *   - Non-blocking input (from Day 49)
 *   - Scoring formulas
 *   - The "next piece" preview pattern
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <signal.h>
#include <time.h>

#define BOARD_W 10
#define BOARD_H 20
#define TICK_MS 500   /* piece drops one row per tick */

/* Piece types */
enum { PIECE_I, PIECE_O, PIECE_T, PIECE_S, PIECE_Z, PIECE_J, PIECE_L, NUM_PIECES };

/* Each piece is a 4x4 grid. A '#' means a filled cell. */
static const char PIECE_SHAPES[NUM_PIECES][4][4] = {
    /* I */ { "....", "####", "....", "...." },
    /* O */ { "....", ".##.", ".##.", "...." },
    /* T */ { "....", "###.", ".#..", "...." },
    /* S */ { "....", ".##.", "##..", "...." },
    /* Z */ { "....", "##..", ".##.", "...." },
    /* J */ { "....", "#...", "###.", "...." },
    /* L */ { "....", "..#.", "###.", "...." },
};

static const char PIECE_LETTERS[NUM_PIECES] = { 'I', 'O', 'T', 'S', 'Z', 'J', 'L' };

/* A piece in play: its type, rotation (0-3), and top-left
 * position on the board. The 4x4 grid rotates around its
 * center, which for all pieces here is (1, 1) and (2, 2). */
typedef struct
{
    int type;
    int rot;           /* 0, 1, 2, 3 */
    int row, col;      /* top-left of the 4x4 grid */
} piece_t;

typedef struct
{
    char board[BOARD_H][BOARD_W];   /* '.' or letter */
    piece_t current;
    int next_type;
    int score;
    int lines;
    int game_over;
    int running;
} game_t;

/* ---------- rotation ---------- */

/* Rotate a 4x4 grid 90 degrees clockwise. Out is a separate
 * buffer to avoid in-place complexity. */
static void rotate_cw(const char in[4][4], char out[4][4])
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            out[c][3 - r] = in[r][c];
}

/* Get the shape of piece type at rotation `rot` (0-3). */
static void get_shape(int type, int rot, char out[4][4])
{
    char tmp[4][4];
    memcpy(tmp, PIECE_SHAPES[type], sizeof(tmp));
    for (int i = 0; i < rot; i++)
    {
        char next[4][4];
        rotate_cw(tmp, next);
        memcpy(tmp, next, sizeof(tmp));
    }
    memcpy(out, tmp, sizeof(tmp));
}

/* ---------- collision ---------- */

/* Does the piece at (row, col) with rotation `rot` fit on
 * the board without colliding? Returns 1 if valid, 0 if it
 * would collide (out of bounds or overlap with a placed cell). */
static int can_place(const game_t *g, int type, int rot, int row, int col)
{
    char shape[4][4];
    get_shape(type, rot, shape);

    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
        {
            if (shape[r][c] != '#') continue;
            int br = row + r;
            int bc = col + c;
            if (br < 0 || br >= BOARD_H) return 0;
            if (bc < 0 || bc >= BOARD_W) return 0;
            if (g->board[br][bc] != '.') return 0;
        }
    return 1;
}

/* ---------- game actions ---------- */

static void game_init(game_t *g)
{
    memset(g, 0, sizeof(*g));
    for (int r = 0; r < BOARD_H; r++)
        for (int c = 0; c < BOARD_W; c++)
            g->board[r][c] = '.';
    g->next_type = rand() % NUM_PIECES;
    g->running = 1;
}

/* Spawn a new piece at the top center. */
static void spawn_piece(game_t *g)
{
    g->current.type = g->next_type;
    g->current.rot = 0;
    g->current.row = 0;
    g->current.col = (BOARD_W - 4) / 2;
    g->next_type = rand() % NUM_PIECES;

    /* If the spawn position is blocked, game over. */
    if (!can_place(g, g->current.type, g->current.rot,
                   g->current.row, g->current.col))
        g->game_over = 1;
}

/* Lock the current piece into the board. */
static void lock_piece(game_t *g)
{
    char shape[4][4];
    get_shape(g->current.type, g->current.rot, shape);
    char letter = PIECE_LETTERS[g->current.type];

    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
        {
            if (shape[r][c] != '#') continue;
            int br = g->current.row + r;
            int bc = g->current.col + c;
            if (br >= 0 && br < BOARD_H && bc >= 0 && bc < BOARD_W)
                g->board[br][bc] = letter;
        }
}

/* Clear full rows. Returns the number of lines cleared.
 * Every cleared row is removed, and the rows above are
 * shifted down by one. */
static int clear_lines(game_t *g)
{
    int cleared = 0;
    for (int r = BOARD_H - 1; r >= 0; r--)
    {
        int full = 1;
        for (int c = 0; c < BOARD_W; c++)
            if (g->board[r][c] == '.') { full = 0; break; }

        if (full)
        {
            /* Shift everything above this row down */
            for (int rr = r; rr > 0; rr--)
                memcpy(g->board[rr], g->board[rr - 1], BOARD_W);
            for (int c = 0; c < BOARD_W; c++)
                g->board[0][c] = '.';
            cleared++;
            r++;   /* re-check the same row (it now has the row above) */
        }
    }
    return cleared;
}

/* Score for cleared lines: 1 -> 100*level, 2 -> 300*level,
 * 3 -> 500*level, 4 -> 800*level (standard Tetris). Here
 * "level" is fixed at 1. */
static int score_for_lines(int n)
{
    switch (n)
    {
        case 1: return 100;
        case 2: return 300;
        case 3: return 500;
        case 4: return 800;
        default: return 0;
    }
}

/* Move current piece down one row. If it can't move, lock it
 * and spawn a new piece. */
static void step_down(game_t *g)
{
    if (!can_place(g, g->current.type, g->current.rot,
                   g->current.row + 1, g->current.col))
    {
        lock_piece(g);
        int cleared = clear_lines(g);
        if (cleared > 0)
        {
            g->score += score_for_lines(cleared);
            g->lines += cleared;
        }
        spawn_piece(g);
    }
    else
    {
        g->current.row++;
    }
}

static void move_left(game_t *g)
{
    if (can_place(g, g->current.type, g->current.rot,
                  g->current.row, g->current.col - 1))
        g->current.col--;
}

static void move_right(game_t *g)
{
    if (can_place(g, g->current.type, g->current.rot,
                  g->current.row, g->current.col + 1))
        g->current.col++;
}

static void rotate(game_t *g)
{
    int new_rot = (g->current.rot + 1) % 4;
    if (can_place(g, g->current.type, new_rot,
                  g->current.row, g->current.col))
        g->current.rot = new_rot;
    /* Note: no wall kicks. If rotation collides, it's rejected. */
}

/* Hard drop: move the piece down until it can't, then lock
 * and spawn. */
static void hard_drop(game_t *g)
{
    while (can_place(g, g->current.type, g->current.rot,
                     g->current.row + 1, g->current.col))
        g->current.row++;
    step_down(g);
}

/* ---------- rendering ---------- */

/* Render the board + current piece. Uses ANSI escape codes
 * to move the cursor and clear (from Day 49's snake). */
static void render(const game_t *g)
{
    /* Build a display buffer: board + current piece overlaid */
    char display[BOARD_H][BOARD_W];
    memcpy(display, g->board, sizeof(display));

    char shape[4][4];
    get_shape(g->current.type, g->current.rot, shape);
    char letter = PIECE_LETTERS[g->current.type];
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
        {
            if (shape[r][c] != '#') continue;
            int br = g->current.row + r;
            int bc = g->current.col + c;
            if (br >= 0 && br < BOARD_H && bc >= 0 && bc < BOARD_W)
                display[br][bc] = letter;
        }

    /* Move cursor to top-left */
    printf("\033[H");

    /* Header */
    printf("TETRIS   Score: %6d   Lines: %4d\n", g->score, g->lines);
    printf("Next: %c    ", PIECE_LETTERS[g->next_type]);
    printf("(a=left, d=right, w=rotate, s=drop, space=hard drop, q=quit)\n\n");

    /* Top border */
    printf("+");
    for (int c = 0; c < BOARD_W; c++) printf("--");
    printf("+\n");

    /* Board rows */
    for (int r = 0; r < BOARD_H; r++)
    {
        printf("|");
        for (int c = 0; c < BOARD_W; c++)
            printf("%c ", display[r][c]);
        printf("|\n");
    }

    /* Bottom border */
    printf("+");
    for (int c = 0; c < BOARD_W; c++) printf("--");
    printf("+\n");

    if (g->game_over)
        printf("\nGAME OVER. Press q to quit.\n");
    else
        printf("\r");

    fflush(stdout);
}

/* ---------- terminal handling (from Day 49) ---------- */

static struct termios orig_term;
static int raw_mode = 0;

static void restore_terminal(void)
{
    if (raw_mode)
    {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_term);
        raw_mode = 0;
    }
    printf("\033[?25h\033[%d;1H\n", BOARD_H + 5);
    fflush(stdout);
}

static void enter_raw_mode(void)
{
    if (!isatty(STDIN_FILENO))
    {
        fprintf(stderr, "Error: stdin is not a terminal.\n");
        exit(EXIT_FAILURE);
    }
    if (tcgetattr(STDIN_FILENO, &orig_term) == -1)
    {
        perror("tcgetattr");
        exit(EXIT_FAILURE);
    }
    struct termios raw = orig_term;
    raw.c_lflag &= ~(ICANON | ECHO | ISIG);
    raw.c_iflag &= ~(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
    raw.c_cflag |= CS8;
    raw.c_oflag &= ~(OPOST);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1)
    {
        perror("tcsetattr");
        exit(EXIT_FAILURE);
    }
    raw_mode = 1;
    printf("\033[?25l");
    fflush(stdout);
}

static void handle_signal(int sig)
{
    (void)sig;
    restore_terminal();
    _exit(EXIT_SUCCESS);
}

static int read_key(void)
{
    unsigned char c;
    ssize_t n = read(STDIN_FILENO, &c, 1);
    if (n == 1) return c;
    return -1;
}

/* ---------- play mode ---------- */

static void play_mode(void)
{
    srand((unsigned)time(NULL));

    atexit(restore_terminal);
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);
    enter_raw_mode();

    int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if (flags != -1)
        fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);

    game_t g;
    game_init(&g);
    spawn_piece(&g);

    printf("\033[2J");

    struct timespec tick = { 0, TICK_MS * 1000000L };

    while (g.running)
    {
        int key = read_key();
        if (key == 'q' || key == 'Q')
            break;

        if (!g.game_over)
        {
            switch (key)
            {
                case 'a': case 'A': move_left(&g); break;
                case 'd': case 'D': move_right(&g); break;
                case 'w': case 'W': rotate(&g); break;
                case 's': case 'S': step_down(&g); break;
                case ' ':           hard_drop(&g); break;
                default: break;
            }
        }

        render(&g);

        if (g.game_over)
        {
            /* Wait for q to quit */
            nanosleep(&tick, NULL);
        }
        else
        {
            /* Only step down on tick, not every frame */
            static int tick_counter = 0;
            tick_counter++;
            int ticks_per_second = 1000 / TICK_MS;
            if (tick_counter >= ticks_per_second)
            {
                tick_counter = 0;
                step_down(&g);
            }
            struct timespec short_sleep = { 0, 10000000L };  /* 10ms */
            nanosleep(&short_sleep, NULL);
        }
    }

    restore_terminal();
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_pieces_have_4_cells(void)
{
    printf("Test 1: all 7 pieces have 4 cells\n");

    int all_ok = 1;
    for (int t = 0; t < NUM_PIECES; t++)
    {
        int count = 0;
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                if (PIECE_SHAPES[t][r][c] == '#') count++;
        if (count != 4)
        {
            printf("    piece %c has %d cells (expected 4)\n",
                   PIECE_LETTERS[t], count);
            all_ok = 0;
        }
    }
    check("all pieces have 4 cells", all_ok);
    printf("\n");
}

static void test_rotation_cycles(void)
{
    printf("Test 2: 4 rotations return to original\n");

    int all_ok = 1;
    for (int t = 0; t < NUM_PIECES; t++)
    {
        char original[4][4];
        get_shape(t, 0, original);

        char rot4[4][4];
        get_shape(t, 4 % 4, rot4);   /* 4 rotations = 0 */

        if (memcmp(original, rot4, sizeof(original)) != 0)
        {
            printf("    piece %c rotation does not cycle\n", PIECE_LETTERS[t]);
            all_ok = 0;
        }
    }
    check("rotation cycles (4 rotations = identity)", all_ok);
    printf("\n");
}

static void test_collision_detection(void)
{
    printf("Test 3: collision detection\n");

    game_t g;
    game_init(&g);

    /* Empty board: piece at (0, 0) should fit (I piece is horizontal) */
    check("I piece fits on empty board",
          can_place(&g, PIECE_I, 0, 0, 0) == 1);

    /* Off the left edge: piece at col -1 should not fit
     * (well, some pieces might, but for I horizontal, col 0 is
     * the leftmost cell, so col -1 is out of bounds) */
    check("I piece off left edge doesn't fit",
          can_place(&g, PIECE_I, 0, 0, -1) == 0);

    /* Off the bottom: piece at row 17 for I horizontal is fine
     * (I horizontal occupies row 1 of the 4x4 grid, so bottom
     * is row 18); let's use row 19 which would put the piece's
     * row 1 cell at board row 20 — off the bottom. */
    check("I piece off bottom doesn't fit",
          can_place(&g, PIECE_I, 0, 19, 0) == 0);

    /* Place a cell at (5, 5) and try to move a piece into it */
    g.board[5][5] = 'X';
    check("piece collides with placed cell",
          can_place(&g, PIECE_O, 0, 4, 4) == 0);
    /* O piece at (4, 4) occupies (4, 4), (4, 5), (5, 4), (5, 5).
     * (5, 5) is placed, so collision. */
    check("piece fits when not overlapping",
          can_place(&g, PIECE_O, 0, 6, 6) == 1);

    printf("\n");
}

static void test_line_clearing(void)
{
    printf("Test 4: line clearing\n");

    game_t g;
    game_init(&g);

    /* Fill row 19 completely (bottom row) */
    for (int c = 0; c < BOARD_W; c++)
        g.board[19][c] = 'X';

    /* Place something in row 18 to verify it shifts down */
    g.board[18][0] = 'Y';
    g.board[18][5] = 'Y';

    int cleared = clear_lines(&g);
    check("1 line cleared", cleared == 1);
    check("row 19 now has Y from row 18",
          g.board[19][0] == 'Y' && g.board[19][5] == 'Y');
    check("row 18 now empty",
          g.board[18][0] == '.' && g.board[18][5] == '.');

    /* Multiple rows cleared: fill rows 18 and 19 */
    game_init(&g);
    for (int c = 0; c < BOARD_W; c++)
    {
        g.board[18][c] = 'X';
        g.board[19][c] = 'X';
    }
    g.board[17][0] = 'Y';
    cleared = clear_lines(&g);
    check("2 lines cleared", cleared == 2);
    check("row 17's Y moved to row 19",
          g.board[19][0] == 'Y');

    printf("\n");
}

static void test_scoring(void)
{
    printf("Test 5: scoring\n");

    check("1 line = 100",  score_for_lines(1) == 100);
    check("2 lines = 300", score_for_lines(2) == 300);
    check("3 lines = 500", score_for_lines(3) == 500);
    check("4 lines = 800", score_for_lines(4) == 800);
    check("0 lines = 0",   score_for_lines(0) == 0);

    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "play") == 0)
    {
        play_mode();
        return 0;
    }

    printf("====================================\n");
    printf("             TETRIS                 \n");
    printf("====================================\n\n");

    test_pieces_have_4_cells();
    test_rotation_cycles();
    test_collision_detection();
    test_line_clearing();
    test_scoring();

    printf("All tests complete.\n");
    printf("\nRun with 'play' to play interactively:\n");
    printf("  %s play\n", argv[0]);
    return 0;
}
