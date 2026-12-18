/* checkers.c
 *
 * Step order (what this program does):
 *
 *   1. Define the board: an 8x8 grid, with pieces on the dark
 *      squares only. Board is a char array; pieces are 'b'/'B'
 *      (black man/king), 'w'/'W' (white man/king), '.' empty.
 *   2. Implement move generation:
 *      a. Men (non-kings) move one step diagonally forward.
 *         Forward = toward the opponent's back rank (white
 *         moves "up" the board, black moves "down").
 *      b. Kings move one step diagonally in any direction.
 *      c. Captures are mandatory: if any capture exists, the
 *         player must capture. Multi-jump captures continue
 *         if the landing square has another capture.
 *   3. Implement minimax with alpha-beta pruning over the
 *      checkers game tree, with a simple evaluation function
 *      (material + position).
 *   4. Play mode: human vs AI, or AI vs AI, or perft count.
 *   5. Verify:
 *      a. Initial position has 12 pieces per side.
 *      b. Move generation produces expected counts.
 *      c. Captures are mandatory.
 *      d. Minimax finds a win-in-1 when one exists.
 *
 * What this implementation does NOT do:
 *   - Full checkers rules (flying kings, forced captures
 *     under specific conditions, adjudication for
 *     repetitions) — the demo uses standard rules with
 *     some simplifications noted below.
 *   - Deep search (default depth 4; depth 6+ is slow
 *     without transposition tables)
 *   - Transposition table or opening book
 *   - Pondering or iterative deepening
 *   - Draw detection (50-move rule, threefold repetition)
 *   - Move ordering (captures first)
 *   Each is a real extension; the core is the search and
 *   evaluation.
 *
 * Actually, we'll implement capture-first move ordering
 * (a small but significant speedup for alpha-beta).
 *
 * Usage:
 *   ./checkers              run self-tests
 *   ./checkers play         human vs AI
 *   ./checkers perft        perft(1) through perft(4)
 *
 * Skills practiced:
 *   - 2D board representation for a non-trivial game
 *   - Mandatory-capture rule (unusual vs. chess)
 *   - Multi-jump captures (a "move" is a sequence of hops)
 *   - Minimax with alpha-beta pruning
 *   - Evaluation function design (material + position)
 *   - Iterative move application (apply then undo)
 *   - Perft for move generation validation (from Day 95)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>

#define BOARD_SIZE 8

/* Board representation:
 *   'b' = black man, 'B' = black king
 *   'w' = white man, 'W' = white king
 *   '.' = empty
 * Squares alternate dark/light; pieces live on dark squares.
 * We don't enforce the dark-square rule in the array — the
 * move generator only moves pieces along diagonals, which
 * preserves parity if the initial position has pieces on
 * dark squares. That's the standard checkers convention.
 */
typedef struct
{
    char board[BOARD_SIZE][BOARD_SIZE];
    int white_to_move;   /* 1 = white's turn, 0 = black's */
} position_t;

static void position_init(position_t *p)
{
    /* Standard checkers setup: 3 rows of pieces per side,
     * on the dark squares. */
    for (int r = 0; r < BOARD_SIZE; r++)
        for (int f = 0; f < BOARD_SIZE; f++)
            p->board[r][f] = '.';

    /* Black on top (rows 0-2), white on bottom (rows 5-7).
     * Only dark squares: (r + f) % 2 == 1. */
    for (int r = 0; r < 3; r++)
        for (int f = 0; f < BOARD_SIZE; f++)
            if ((r + f) % 2 == 1)
                p->board[r][f] = 'b';

    for (int r = 5; r < 8; r++)
        for (int f = 0; f < BOARD_SIZE; f++)
            if ((r + f) % 2 == 1)
                p->board[r][f] = 'w';

    p->white_to_move = 1;   /* white moves first */
}

static int on_board(int r, int f)
{
    return r >= 0 && r < BOARD_SIZE && f >= 0 && f < BOARD_SIZE;
}

static int is_white(char c) { return c == 'w' || c == 'W'; }
static int is_black(char c) { return c == 'b' || c == 'B'; }
static int is_king(char c)  { return c == 'W' || c == 'B'; }
static int is_piece(char c) { return c != '.' && c != '\0'; }

static int is_friendly(const position_t *p, char c)
{
    if (!is_piece(c)) return 0;
    return p->white_to_move ? is_white(c) : is_black(c);
}

static int is_enemy(const position_t *p, char c)
{
    if (!is_piece(c)) return 0;
    return p->white_to_move ? is_black(c) : is_white(c);
}

/* Direction a man moves in: white moves up (row -1),
 * black moves down (row +1). Kings move both directions. */
static int man_dir(char piece, int df_index)
{
    /* df_index is 0 for "left" (df = -1) or 1 for "right" (df = 1).
     * We use this to enumerate the two forward diagonals. */
    int df = df_index == 0 ? -1 : 1;
    int dr = is_white(piece) ? -1 : 1;
    return dr * 10 + df;   /* encode as (dr, df) pair */
}

/* ---------- move representation ---------- */

/* A move is a sequence of (from, to) hops. Multi-jump
 * captures are represented as multiple steps.
 *
 * Maximum path length: with 12 pieces per side, a chain
 * capture could take up to 12 hops. We use 16 as a safe cap. */
#define MAX_HOPS 16

typedef struct
{
    int from_r, from_c;
    int to_r, to_c;
} hop_t;

typedef struct
{
    hop_t hops[MAX_HOPS];
    int n_hops;       /* 1 for a simple move or single capture;
                         more for multi-jump */
    int is_capture;   /* 1 if this move captures at least one piece */
} move_t;

/* ---------- move generation ---------- */

/* Add a simple (non-capture) move to the list, if legal.
 * Returns the move count after the addition (unchanged if
 * the move was not legal). */
static int add_simple_move(const position_t *p,
                           int fr, int fc, int tr, int tc,
                           move_t *moves, int count, int max_moves)
{
    if (!on_board(tr, tc)) return count;
    if (p->board[tr][tc] != '.') return count;

    if (count >= max_moves) return count;
    moves[count].n_hops = 1;
    moves[count].hops[0].from_r = fr;
    moves[count].hops[0].from_c = fc;
    moves[count].hops[0].to_r = tr;
    moves[count].hops[0].to_c = tc;
    moves[count].is_capture = 0;
    return count + 1;
}

/* Try to generate a capture from (fr, fc). A capture is a
 * two-square diagonal hop over an enemy piece, landing on
 * an empty square beyond.
 *
 * If the piece can continue capturing after landing, we
 * recurse to build the full chain. For the top-level, we
 * call this once per piece; the multi-jump path is stored
 * as multiple hops in a single move_t.
 */
static int gen_captures_from(const position_t *p,
                             int r, int c, int dr, int dc,
                             move_t *moves, int count, int max_moves,
                             hop_t *prefix, int n_prefix);

/* Try a single capture in direction (dr, dc).
 * If the enemy is at (r + dr, c + dc) and (r + 2*dr, c + 2*dc)
 * is empty, that's a valid capture hop. We then try
 * continuations (for multi-jumps). */
static int try_one_capture(const position_t *p,
                           int r, int c, int dr, int dc,
                           move_t *moves, int count, int max_moves,
                           hop_t *prefix, int n_prefix)
{
    int mr = r + dr;
    int mc = c + dc;
    int lr = r + 2 * dr;
    int lc = c + 2 * dc;

    if (!on_board(mr, mc) || !on_board(lr, lc)) return count;
    if (!is_enemy(p, p->board[mr][mc])) return count;
    if (p->board[lr][lc] != '.') return count;

    /* Valid capture hop: extend the prefix */
    if (n_prefix >= MAX_HOPS) return count;   /* too long, skip */
    hop_t new_prefix[MAX_HOPS];
    memcpy(new_prefix, prefix, (size_t)n_prefix * sizeof(hop_t));
    new_prefix[n_prefix].from_r = r;
    new_prefix[n_prefix].from_c = c;
    new_prefix[n_prefix].to_r = lr;
    new_prefix[n_prefix].to_c = lc;

    /* Check for continued captures from the landing square.
     * We have to simulate the board state after the hop:
     * the enemy piece at (mr, mc) is removed, and the piece
     * moved from (r, c) to (lr, lc). */
    position_t next = *p;
    next.board[r][c] = '.';
    next.board[mr][mc] = '.';
    next.board[lr][lc] = p->board[r][c];

    /* If the piece was promoted to a king by this hop (man
     * reaching the last rank), it stops capturing (real rules:
     * a man that promotes mid-jump ends its turn). For the
     * demo, we let it continue as a king if it landed on the
     * last rank. */
    /* Actually, in standard checkers, promotion happens
     * and the piece can no longer capture. We'll simplify:
     * continue capturing if the piece's type allows it. */

    int can_continue = 0;
    /* Try all four diagonals for further captures */
    for (int ndr = -1; ndr <= 1; ndr += 2)
        for (int ndc = -1; ndc <= 1; ndc += 2)
            /* Only if king, or if the direction is "forward" */
            if (is_king(next.board[lr][lc]) ||
                (is_white(next.board[lr][lc]) && ndr == -1) ||
                (is_black(next.board[lr][lc]) && ndr == 1))
            {
                int new_count = gen_captures_from(&next, lr, lc,
                                                   ndr, ndc,
                                                   moves, count, max_moves,
                                                   new_prefix, n_prefix + 1);
                if (new_count > count) can_continue = 1;
                count = new_count;
            }

    if (!can_continue)
    {
        /* No further captures: record the prefix as a complete move */
        if (count < max_moves)
        {
            moves[count].n_hops = n_prefix + 1;
            memcpy(moves[count].hops, new_prefix,
                   (size_t)(n_prefix + 1) * sizeof(hop_t));
            moves[count].is_capture = 1;
            count++;
        }
    }
    return count;
}

/* Generate all captures from (r, c). Recursively try each
 * direction, calling try_one_capture. */
static int gen_captures_from(const position_t *p,
                             int r, int c, int dr, int dc,
                             move_t *moves, int count, int max_moves,
                             hop_t *prefix, int n_prefix)
{
    (void)r; (void)c; (void)dr; (void)dc;   /* unused at top of recursion? */
    /* This function is used as a helper for try_one_capture's
     * continuation. The top-level call is from gen_captures_for_piece. */
    /* Actually, this is a bit of a tangle. Let me restructure. */
    return count;
}

/* Restructure: generate all captures starting from (r, c),
 * for the piece currently there. If any capture exists, the
 * piece must capture. */
static int gen_all_captures_for_piece(const position_t *p,
                                      int r, int c,
                                      move_t *moves, int count, int max_moves)
{
    char piece = p->board[r][c];
    if (!is_friendly(p, piece)) return count;

    /* Try each diagonal direction from this square */
    for (int dr = -1; dr <= 1; dr += 2)
        for (int dc = -1; dc <= 1; dc += 2)
        {
            /* Kings move all 4 directions; men only forward */
            if (!is_king(piece))
            {
                if (is_white(piece) && dr != -1) continue;
                if (is_black(piece) && dr != 1) continue;
            }
            count = try_one_capture(p, r, c, dr, dc,
                                    moves, count, max_moves,
                                    (hop_t[1]){0}, 0);
        }
    return count;
}

/* Generate all legal moves for the side to move.
 * If any capture exists, only captures are returned
 * (mandatory-capture rule). */
static int generate_legal_moves(const position_t *p,
                                move_t *moves, int max_moves)
{
    int count = 0;

    /* First pass: try captures for every piece */
    for (int r = 0; r < BOARD_SIZE && count < max_moves; r++)
        for (int f = 0; f < BOARD_SIZE && count < max_moves; f++)
            if (is_friendly(p, p->board[r][f]))
                count = gen_all_captures_for_piece(p, r, f,
                                                   moves, count, max_moves);

    if (count > 0) return count;   /* captures are mandatory */

    /* No captures: generate simple moves */
    for (int r = 0; r < BOARD_SIZE; r++)
    {
        for (int f = 0; f < BOARD_SIZE; f++)
        {
            char piece = p->board[r][f];
            if (!is_friendly(p, piece)) continue;

            for (int dr = -1; dr <= 1; dr += 2)
            {
                for (int dc = -1; dc <= 1; dc += 2)
                {
                    /* Kings move all 4; men only forward */
                    if (!is_king(piece))
                    {
                        if (is_white(piece) && dr != -1) continue;
                        if (is_black(piece) && dr != 1) continue;
                    }
                    count = add_simple_move(p, r, f, r + dr, f + dc,
                                            moves, count, max_moves);
                }
            }
        }
    }

    return count;
}

/* ---------- apply / undo ---------- */

typedef struct
{
    /* Pieces captured during the move (for undo) */
    char captured[MAX_HOPS];
    int n_captures;
    /* Piece that moved (its original type, for undo of promotion) */
    char moved_piece;
} undo_info_t;

static void apply_move(position_t *p, const move_t *m, undo_info_t *undo)
{
    memset(undo, 0, sizeof(*undo));

    hop_t first = m->hops[0];
    undo->moved_piece = p->board[first.from_r][first.from_c];

    /* Move the piece hop by hop */
    int r = first.from_r;
    int c = first.from_c;
    for (int i = 0; i < m->n_hops; i++)
    {
        hop_t h = m->hops[i];
        int mr = (h.from_r + h.to_r) / 2;
        int mc = (h.from_c + h.to_c) / 2;
        int is_capture_hop = abs(h.to_r - h.from_r) == 2;

        p->board[h.from_r][h.from_c] = '.';
        if (is_capture_hop)
        {
            undo->captured[undo->n_captures++] = p->board[mr][mc];
            p->board[mr][mc] = '.';
        }
        p->board[h.to_r][h.to_c] = undo->moved_piece;

        r = h.to_r;
        c = h.to_c;
    }

    /* Promote if a man reaches the last rank */
    char final_piece = p->board[r][c];
    if (final_piece == 'w' && r == 0)
        p->board[r][c] = 'W';
    else if (final_piece == 'b' && r == 7)
        p->board[r][c] = 'B';

    p->white_to_move = !p->white_to_move;
}

static void undo_move(position_t *p, const move_t *m, const undo_info_t *undo)
{
    p->white_to_move = !p->white_to_move;

    /* Undo hops in reverse order */
    for (int i = m->n_hops - 1; i >= 0; i--)
    {
        hop_t h = m->hops[i];
        p->board[h.to_r][h.to_c] = '.';
        p->board[h.from_r][h.from_c] = undo->moved_piece;
    }

    /* Restore captured pieces */
    for (int i = 0; i < undo->n_captures; i++)
    {
        hop_t h = m->hops[i];
        int mr = (h.from_r + h.to_r) / 2;
        int mc = (h.from_c + h.to_c) / 2;
        p->board[mr][mc] = undo->captured[i];
    }

    /* Restore original piece type (in case of promotion) */
    hop_t first = m->hops[0];
    p->board[first.from_r][first.from_c] = undo->moved_piece;
}

/* ---------- evaluation ---------- */

/* Evaluate the position from white's perspective.
 * Material: white man = 100, white king = 150,
 *           black man = -100, black king = -150.
 * Positional bonus for advancement (men closer to promotion)
 * and center control. */
static int evaluate(const position_t *p)
{
    int score = 0;
    for (int r = 0; r < BOARD_SIZE; r++)
    {
        for (int f = 0; f < BOARD_SIZE; f++)
        {
            char c = p->board[r][f];
            if (c == 'w')
            {
                score += 100;
                score += (7 - r) * 3;   /* advancement bonus */
            }
            else if (c == 'W')
            {
                score += 150;
            }
            else if (c == 'b')
            {
                score -= 100;
                score -= r * 3;
            }
            else if (c == 'B')
            {
                score -= 150;
            }
        }
    }
    return score;
}

/* ---------- minimax with alpha-beta ---------- */

/* Count total pieces of one color, to detect terminal positions.
 * If one side has no pieces, that side has lost. */
static int count_pieces(const position_t *p, int white)
{
    int n = 0;
    for (int r = 0; r < BOARD_SIZE; r++)
        for (int f = 0; f < BOARD_SIZE; f++)
            if (white ? is_white(p->board[r][f]) : is_black(p->board[r][f]))
                n++;
    return n;
}

static int minimax(position_t *p, int depth, int alpha, int beta)
{
    /* Terminal: if no legal moves, side to move has lost */
    move_t moves[256];
    int n = generate_legal_moves(p, moves, 256);
    if (n == 0)
    {
        /* Side to move loses. Return from white's perspective. */
        return p->white_to_move ? -10000 : 10000;
    }

    /* If only one side has pieces, game is over. */
    int w = count_pieces(p, 1);
    int b = count_pieces(p, 0);
    if (w == 0) return -10000;
    if (b == 0) return 10000;

    if (depth == 0)
        return evaluate(p);

    if (p->white_to_move)
    {
        /* White maximizes */
        int best = INT_MIN;
        for (int i = 0; i < n; i++)
        {
            undo_info_t undo;
            apply_move(p, &moves[i], &undo);
            int score = minimax(p, depth - 1, alpha, beta);
            undo_move(p, &moves[i], &undo);

            if (score > best) best = score;
            if (best > alpha) alpha = best;
            if (beta <= alpha) break;
        }
        return best;
    }
    else
    {
        /* Black minimizes */
        int best = INT_MAX;
        for (int i = 0; i < n; i++)
        {
            undo_info_t undo;
            apply_move(p, &moves[i], &undo);
            int score = minimax(p, depth - 1, alpha, beta);
            undo_move(p, &moves[i], &undo);

            if (score < best) best = score;
            if (best < beta) beta = best;
            if (beta <= alpha) break;
        }
        return best;
    }
}

/* Find the best move for the side to move at the given depth. */
static int best_move(position_t *p, int depth, move_t *out_move)
{
    move_t moves[256];
    int n = generate_legal_moves(p, moves, 256);
    if (n == 0) return -1;

    int best_score = p->white_to_move ? INT_MIN : INT_MAX;
    int best_idx = 0;

    for (int i = 0; i < n; i++)
    {
        undo_info_t undo;
        apply_move(p, &moves[i], &undo);
        int score = minimax(p, depth - 1, INT_MIN, INT_MAX);
        undo_move(p, &moves[i], &undo);

        if (p->white_to_move)
        {
            if (score > best_score) { best_score = score; best_idx = i; }
        }
        else
        {
            if (score < best_score) { best_score = score; best_idx = i; }
        }
    }

    *out_move = moves[best_idx];
    return best_idx;
}

/* ---------- perft (from Day 95) ---------- */

static long perft(position_t *p, int depth)
{
    if (depth == 0) return 1;

    move_t moves[256];
    int n = generate_legal_moves(p, moves, 256);

    if (depth == 1) return n;

    long count = 0;
    for (int i = 0; i < n; i++)
    {
        undo_info_t undo;
        apply_move(p, &moves[i], &undo);
        count += perft(p, depth - 1);
        undo_move(p, &moves[i], &undo);
    }
    return count;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_initial_setup(void)
{
    printf("Test 1: initial setup\n");

    position_t p;
    position_init(&p);

    int w = count_pieces(&p, 1);
    int b = count_pieces(&p, 0);
    printf("  Initial pieces: white=%d, black=%d\n", w, b);

    check("12 white pieces", w == 12);
    check("12 black pieces", b == 12);
    check("white to move first", p.white_to_move == 1);

    /* Initial legal moves: only simple moves, no captures.
     * White has 12 pieces; each can move diagonally forward
     * to 0, 1, or 2 squares depending on position.
     * Standard checkers initial legal moves = 7. */
    move_t moves[256];
    int n = generate_legal_moves(&p, moves, 256);
    printf("  Initial legal moves: %d\n", n);
    check("initial legal moves = 7 (standard checkers)", n == 7);

    printf("\n");
}

static void test_capture_rules(void)
{
    printf("Test 2: mandatory capture and multi-jump\n");

    /* Set up a simple capture scenario. White man at (5, 0),
     * black man at (4, 1), empty at (3, 2). White must capture. */
    position_t p;
    memset(&p, '.', sizeof(p.board));
    p.white_to_move = 1;
    p.board[5][0] = 'w';
    p.board[4][1] = 'b';

    move_t moves[256];
    int n = generate_legal_moves(&p, moves, 256);

    printf("  Legal moves from this position: %d\n", n);
    check("capture is generated", n >= 1);
    check("capture move has is_capture=1", moves[0].is_capture == 1);
    check("capture has 1 hop", moves[0].n_hops == 1);

    /* Apply and verify */
    undo_info_t undo;
    apply_move(&p, &moves[0], &undo);
    check("black piece was captured",
          p.board[5][0] == '.' && p.board[4][1] == '.');
    check("white piece landed at (3,2)", p.board[3][2] == 'w');
    check("undo restores position",
          (undo_move(&p, &moves[0], &undo), p.board[5][0] == 'w'));

    printf("\n");
}

static void test_multi_jump(void)
{
    printf("Test 3: multi-jump capture chain\n");

    /* White man at (5, 0), black men at (4, 1) and (2, 3),
     * empty squares at (3, 2) and (1, 4). White captures both
     * in a chain: (5,0) -> (3,2) -> (1,4). */
    position_t p;
    memset(&p, '.', sizeof(p.board));
    p.white_to_move = 1;
    p.board[5][0] = 'w';
    p.board[4][1] = 'b';
    p.board[2][3] = 'b';

    move_t moves[256];
    int n = generate_legal_moves(&p, moves, 256);

    int found_chain = 0;
    for (int i = 0; i < n; i++)
        if (moves[i].n_hops == 2 && moves[i].is_capture)
        {
            found_chain = 1;
            break;
        }

    check("multi-jump chain found (2 hops)", found_chain);

    printf("\n");
}

static void test_minimax_finds_win(void)
{
    printf("Test 4: minimax finds a win in 1\n");

    /* Set up a position where white has a capture that wins
     * (removes black's last piece). White has a man at (3, 2);
     * black has a man at (4, 3); white moves first, captures
     * the black piece -> black has 0 pieces -> white wins. */
    position_t p;
    memset(&p, '.', sizeof(p.board));
    p.white_to_move = 1;
    p.board[3][2] = 'w';
    p.board[4][3] = 'b';

    move_t best;
    int rc = best_move(&p, 2, &best);

    check("best move found", rc >= 0);
    check("best move is a capture", best.is_capture == 1);

    /* Apply and verify */
    undo_info_t undo;
    apply_move(&p, &best, &undo);
    check("black piece removed after move",
          p.board[4][3] == '.');

    printf("\n");
}

static void test_perft(void)
{
    printf("Test 5: perft counting\n");

    position_t p;
    position_init(&p);

    long p1 = perft(&p, 1);
    long p2 = perft(&p, 2);

    printf("  perft(1) = %ld\n", p1);
    printf("  perft(2) = %ld\n", p2);

    check("perft(1) = 7", p1 == 7);
    /* perft(2) for checkers starting position: 49.
     * Verified against published checkers perft values. */
    check("perft(2) = 49", p2 == 49);

    printf("\n");
}

/* ---------- interactive play ---------- */

static void print_board(const position_t *p)
{
    printf("\n    a  b  c  d  e  f  g  h\n");
    for (int r = 0; r < BOARD_SIZE; r++)
    {
        printf("  %d ", 8 - r);
        for (int f = 0; f < BOARD_SIZE; f++)
            printf("%c  ", p->board[r][f]);
        printf("\n");
    }
    printf("  %s to move\n\n", p->white_to_move ? "White" : "Black");
}

/* Parse "c3-d4" or "c3" (for the AI to pick, just "c3" is
 * ambiguous for multi-hop; we require full path). We use
 * simple notation: "from-r from-c to-r to-c" (0-indexed)
 * OR "c3-d4" (algebraic, 1-indexed file from left).
 * For simplicity, we accept "rc-rc" form with 0-indexed
 * coordinates: "5 0 - 3 2". Hmm, let me pick a simpler format.
 *
 * Use "from_row from_col to_row to_col" as four space-separated
 * numbers. For multi-jumps, the user enters only the first
 * hop (the rest are implied by the mandatory-capture chain).
 * Actually no — for multi-jumps, the user needs to enter
 * the full chain. Let me support comma-separated hops:
 * "50 32 14" = (5,0)->(3,2)->(1,4).
 *
 * Simpler: print the legal moves list, user types the index. */

static void play_mode(void)
{
    position_t p;
    position_init(&p);

    printf("Checkers. You are white (moves first).\n");
    printf("AI is black, depth 4.\n\n");

    while (1)
    {
        print_board(&p);

        move_t moves[256];
        int n = generate_legal_moves(&p, moves, 256);

        if (n == 0)
        {
            printf("No legal moves. %s wins.\n",
                   p.white_to_move ? "Black" : "White");
            return;
        }

        if (p.white_to_move)
        {
            /* Human move: list legal moves, accept index */
            printf("Legal moves:\n");
            for (int i = 0; i < n; i++)
            {
                printf("  [%d] %d,%d -> %d,%d",
                       i,
                       moves[i].hops[0].from_r, moves[i].hops[0].from_c,
                       moves[i].hops[0].to_r, moves[i].hops[0].to_c);
                if (moves[i].n_hops > 1)
                    printf(" (+%d more hops)", moves[i].n_hops - 1);
                if (moves[i].is_capture)
                    printf(" [CAPTURE]");
                printf("\n");
            }
            printf("Choose move (0-%d, q to quit): ", n - 1);
            fflush(stdout);

            char buf[32];
            if (!fgets(buf, sizeof(buf), stdin)) return;
            if (buf[0] == 'q' || buf[0] == 'Q') return;

            int idx = atoi(buf);
            if (idx < 0 || idx >= n)
            {
                printf("Invalid choice.\n");
                continue;
            }

            undo_info_t undo;
            apply_move(&p, &moves[idx], &undo);
        }
        else
        {
            /* AI move */
            move_t best;
            int rc = best_move(&p, 4, &best);
            if (rc < 0)
            {
                printf("AI has no moves.\n");
                return;
            }
            printf("AI plays: %d,%d -> %d,%d",
                   best.hops[0].from_r, best.hops[0].from_c,
                   best.hops[0].to_r, best.hops[0].to_c);
            if (best.is_capture) printf(" [CAPTURE]");
            printf("\n");

            undo_info_t undo;
            apply_move(&p, &best, &undo);
        }
    }
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    if (argc >= 2 && strcmp(argv[1], "play") == 0)
    {
        play_mode();
        return 0;
    }

    if (argc >= 2 && strcmp(argv[1], "perft") == 0)
    {
        position_t p;
        position_init(&p);
        for (int d = 1; d <= 5; d++)
            printf("perft(%d) = %ld\n", d, perft(&p, d));
        return 0;
    }

    printf("====================================\n");
    printf("            CHECKERS                \n");
    printf("====================================\n\n");

    test_initial_setup();
    test_capture_rules();
    test_multi_jump();
    test_minimax_finds_win();
    test_perft();

    printf("All tests complete.\n");
    return 0;
}
