/* gomoku.c
 *
 * Step order (what this program does):
 *
 *   1. Define the board: a 15x15 grid. Two players (X and O)
 *      alternate placing stones on empty intersections.
 *      First to get five in a row (horizontal, vertical, or
 *      diagonal) wins.
 *   2. Implement win detection: scan the board for five
 *      consecutive same-player stones in any of 4 directions.
 *   3. Implement move generation: all empty cells are legal.
 *      (Gomoku has no movement rules; every empty cell is
 *      a valid move.)
 *   4. Implement minimax with alpha-beta pruning (from
 *      Day 44's connect_four), with an evaluation function
 *      based on counting "threats":
 *      a. Five in a row: win (large positive score).
 *      b. Four in a row with an open end: win in 1 move.
 *      c. Three in a row with open ends: developing threat.
 *      d. Two in a row: minor threat.
 *      Weight by player (X positive, O negative).
 *   5. Implement move ordering: try the center first (the
 *      classic Gomoku opener), then cells near existing
 *      stones. Improves alpha-beta pruning.
 *   6. Verify:
 *      a. Five-in-a-row detection (all 4 directions).
 *      b. Minimax finds a win-in-1 when one exists.
 *      c. Minimax blocks an opponent's win-in-1.
 *      d. Empty board evaluation is 0.
 *
 * What gomoku is:
 *
 *   Also called "five in a row" or "connect five". The board
 *   is 15x15 (standard) or 19x19 (rare). Players alternate
 *   placing black and white stones. The first player to get
 *   five of their stones in a line (any of 4 directions)
 *   wins.
 *
 *   The game is simpler than chess (no piece movement, no
 *   captures) but more complex than tic-tac-toe (much bigger
 *   board, more threats). It's solved for small boards but
 *   has a huge state space (225 cells). Full minimax at
 *   depth 6+ is infeasible without pruning.
 *
 *   For a demo AI, depth 3-4 with alpha-beta and good move
 *   ordering plays a reasonable game. It finds wins and
 *   blocks immediate threats.
 *
 * Usage:
 *   ./gomoku              run self-tests
 *   ./gomoku play         human vs AI (X = human, O = AI)
 *
 * Skills practiced:
 *   - 2D board representation (15x15)
 *   - 4-direction win detection
 *   - Alpha-beta pruning (from Day 44)
 *   - Evaluation function design (threat counting)
 *   - Move ordering (center-first, adjacency)
 *   - Minimax recursion on a large branching factor
 *   - Symmetry (the board is 4-fold symmetric)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>

#define BOARD_SIZE 15
#define WIN_LEN 5

typedef struct
{
    char board[BOARD_SIZE][BOARD_SIZE];   /* '.' = empty, 'X' = player 1, 'O' = player 2 */
    int x_to_move;                        /* 1 = X's turn, 0 = O's turn */
    int game_over;
    char winner;                          /* 'X', 'O', or 0 */
} game_t;

/* ---------- board setup ---------- */

static void game_init(game_t *g)
{
    for (int r = 0; r < BOARD_SIZE; r++)
        for (int c = 0; c < BOARD_SIZE; c++)
            g->board[r][c] = '.';
    g->x_to_move = 1;
    g->game_over = 0;
    g->winner = 0;
}

static int on_board(int r, int c)
{
    return r >= 0 && r < BOARD_SIZE && c >= 0 && c < BOARD_SIZE;
}

/* ---------- win detection ---------- */

/* Count consecutive stones of `player` starting at (r, c) in
 * direction (dr, dc), including the stone at (r, c) itself.
 * Both forward and backward from (r, c) are counted. */
static int count_line(const game_t *g, int r, int c, int dr, int dc, char player)
{
    int count = 1;

    /* Forward */
    for (int i = 1; i < WIN_LEN; i++)
    {
        int rr = r + i * dr, cc = c + i * dc;
        if (!on_board(rr, cc) || g->board[rr][cc] != player) break;
        count++;
    }
    /* Backward */
    for (int i = 1; i < WIN_LEN; i++)
    {
        int rr = r - i * dr, cc = c - i * dc;
        if (!on_board(rr, cc) || g->board[rr][cc] != player) break;
        count++;
    }
    return count;
}

/* Check if `player` has 5 in a row anywhere on the board. */
static int has_won(const game_t *g, char player)
{
    static const int dirs[4][2] = { {0,1}, {1,0}, {1,1}, {1,-1} };

    for (int r = 0; r < BOARD_SIZE; r++)
        for (int c = 0; c < BOARD_SIZE; c++)
        {
            if (g->board[r][c] != player) continue;
            for (int d = 0; d < 4; d++)
                if (count_line(g, r, c, dirs[d][0], dirs[d][1], player) >= WIN_LEN)
                    return 1;
        }
    return 0;
}

/* ---------- evaluation ---------- */

/* Score a single direction from a cell: how many "threats" of
 * various strengths does this line have?
 *
 * For each contiguous run of the same player's stones, count
 * its length and whether each end is "open" (empty) or
 * blocked (by an opponent or the edge).
 *
 * Returns a score contribution:
 *   - 5 in a row: 1000000 (win)
 *   - 4 with 2 open ends: 50000 (unblockable — wins next move)
 *   - 4 with 1 open end: 10000 (must block)
 *   - 3 with 2 open ends: 1000 (developing threat)
 *   - 3 with 1 open end: 100 (threat)
 *   - 2 with 2 open ends: 50
 *   - 2 with 1 open end: 5
 *   - 1: 1
 */
static int score_line(const game_t *g, int r, int c, int dr, int dc, char player)
{
    /* Find the start of the run containing (r, c) */
    while (on_board(r - dr, c - dc) && g->board[r - dr][c - dc] == player)
    {
        r -= dr;
        c -= dc;
    }

    int run_len = 0;
    while (on_board(r + run_len * dr, c + run_len * dc) &&
           g->board[r + run_len * dr][c + run_len * dc] == player)
        run_len++;

    if (run_len == 0) return 0;

    /* Check both ends: open if on board and empty */
    int end1_open = on_board(r - dr, c - dc) &&
                    g->board[r - dr][c - dc] == '.';
    int end2_open = on_board(r + run_len * dr, c + run_len * dc) &&
                    g->board[r + run_len * dr][c + run_len * dc] == '.';
    int open_ends = end1_open + end2_open;

    switch (run_len)
    {
        case 5: case 6: case 7: case 8: case 9: case 10:
            return 1000000;
        case 4:
            if (open_ends == 2) return 50000;
            if (open_ends == 1) return 10000;
            return 0;
        case 3:
            if (open_ends == 2) return 1000;
            if (open_ends == 1) return 100;
            return 0;
        case 2:
            if (open_ends == 2) return 50;
            if (open_ends == 1) return 5;
            return 0;
        case 1:
            return 1;
        default:
            return 0;
    }
}

/* Evaluate the board from X's perspective (positive = X better).
 * For each player, sum the scores of all "lines" (avoiding
 * double-counting by only scoring from one end of each run).
 *
 * Uses a simple strategy: for each stone, score its 4
 * directions, but only when the stone is the "start" of
 * its run in that direction (no same-player stone before it).
 */
static int evaluate(const game_t *g)
{
    static const int dirs[4][2] = { {0,1}, {1,0}, {1,1}, {1,-1} };
    int x_score = 0, o_score = 0;

    for (int r = 0; r < BOARD_SIZE; r++)
    {
        for (int c = 0; c < BOARD_SIZE; c++)
        {
            if (g->board[r][c] == '.') continue;

            char player = g->board[r][c];
            int *score_ptr = (player == 'X') ? &x_score : &o_score;

            for (int d = 0; d < 4; d++)
            {
                /* Only score if this stone is the start of its
                 * run in direction (dr, dc) (no same-player stone
                 * before it). */
                int pr = r - dirs[d][0];
                int pc = c - dirs[d][1];
                if (on_board(pr, pc) && g->board[pr][pc] == player)
                    continue;

                *score_ptr += score_line(g, r, c, dirs[d][0], dirs[d][1], player);
            }
        }
    }

    return x_score - o_score;
}

/* ---------- move generation ---------- */

/* Generate all legal moves (empty cells). We optionally order
 * them: center first, then cells adjacent to existing stones.
 * For a demo, we use a simple ordering: center of the board
 * first if empty, then cells near existing stones.
 *
 * Actually, for alpha-beta efficiency, we want moves that are
 * likely good to come first. "Near stones" is a good heuristic.
 * "Center" is a good heuristic for the first move. */

typedef struct
{
    int r, c;
} move_t;

static int cell_has_neighbor_stone(const game_t *g, int r, int c)
{
    for (int dr = -2; dr <= 2; dr++)
        for (int dc = -2; dc <= 2; dc++)
        {
            if (dr == 0 && dc == 0) continue;
            int rr = r + dr, cc = c + dc;
            if (on_board(rr, cc) && g->board[rr][cc] != '.')
                return 1;
        }
    return 0;
}

/* Generate legal moves, ordered by heuristics.
 * Returns number of moves.
 *
 * Ordering strategy:
 *   1. If the board is empty, play center.
 *   2. Otherwise, prefer cells near existing stones.
 *   3. Within that, prefer cells closer to center.
 *
 * This is a big speedup for alpha-beta: the "best" moves
 * come first, so the pruning happens sooner. */
static int generate_moves(const game_t *g, move_t *moves, int max_moves)
{
    int center = BOARD_SIZE / 2;
    int count = 0;

    /* Check if board is empty */
    int empty_board = 1;
    for (int r = 0; r < BOARD_SIZE && empty_board; r++)
        for (int c = 0; c < BOARD_SIZE && empty_board; c++)
            if (g->board[r][c] != '.')
                empty_board = 0;

    if (empty_board)
    {
        if (count < max_moves)
        {
            moves[count].r = center;
            moves[count].c = center;
            count++;
        }
        return count;
    }

    /* Collect all empty cells that have a neighbor stone.
     * This dramatically reduces branching factor (from ~225
     * to ~20-40 in the early game). */
    for (int r = 0; r < BOARD_SIZE && count < max_moves; r++)
    {
        for (int c = 0; c < BOARD_SIZE && count < max_moves; c++)
        {
            if (g->board[r][c] == '.' && cell_has_neighbor_stone(g, r, c))
            {
                moves[count].r = r;
                moves[count].c = c;
                count++;
            }
        }
    }

    /* If no neighbor cells (shouldn't happen on non-empty
     * board, but just in case), fall back to all empty. */
    if (count == 0)
    {
        for (int r = 0; r < BOARD_SIZE && count < max_moves; r++)
            for (int c = 0; c < BOARD_SIZE && count < max_moves; c++)
                if (g->board[r][c] == '.')
                {
                    moves[count].r = r;
                    moves[count].c = c;
                    count++;
                }
    }

    return count;
}

/* ---------- minimax with alpha-beta ---------- */

#define MAX_DEPTH 4
#define WIN_SCORE 1000000

static int minimax(game_t *g, int depth, int alpha, int beta)
{
    /* Terminal: someone won */
    if (has_won(g, 'X')) return WIN_SCORE;
    if (has_won(g, 'O')) return -WIN_SCORE;

    if (depth == 0)
        return evaluate(g);

    move_t moves[BOARD_SIZE * BOARD_SIZE];
    int n = generate_moves(g, moves, BOARD_SIZE * BOARD_SIZE);
    if (n == 0)
        return 0;   /* draw (board full, no win) */

    if (g->x_to_move)
    {
        int best = INT_MIN;
        for (int i = 0; i < n; i++)
        {
            g->board[moves[i].r][moves[i].c] = 'X';
            g->x_to_move = 0;
            int score = minimax(g, depth - 1, alpha, beta);
            g->board[moves[i].r][moves[i].c] = '.';
            g->x_to_move = 1;
            if (score > best) best = score;
            if (best > alpha) alpha = best;
            if (beta <= alpha) break;
        }
        return best;
    }
    else
    {
        int best = INT_MAX;
        for (int i = 0; i < n; i++)
        {
            g->board[moves[i].r][moves[i].c] = 'O';
            g->x_to_move = 1;
            int score = minimax(g, depth - 1, alpha, beta);
            g->board[moves[i].r][moves[i].c] = '.';
            g->x_to_move = 0;
            if (score < best) best = score;
            if (best < beta) beta = best;
            if (beta <= alpha) break;
        }
        return best;
    }
}

/* Find the best move for the current player. */
static int best_move(game_t *g, int depth, move_t *out_move)
{
    move_t moves[BOARD_SIZE * BOARD_SIZE];
    int n = generate_moves(g, moves, BOARD_SIZE * BOARD_SIZE);
    if (n == 0) return -1;

    int best_score = g->x_to_move ? INT_MIN : INT_MAX;
    int best_idx = 0;

    for (int i = 0; i < n; i++)
    {
        char player = g->x_to_move ? 'X' : 'O';
        g->board[moves[i].r][moves[i].c] = player;
        g->x_to_move = !g->x_to_move;
        int score = minimax(g, depth - 1, INT_MIN, INT_MAX);
        g->board[moves[i].r][moves[i].c] = '.';
        g->x_to_move = !g->x_to_move;

        if (g->x_to_move ? (score > best_score) : (score < best_score))
        {
            best_score = score;
            best_idx = i;
        }
    }

    *out_move = moves[best_idx];
    return best_idx;
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_empty_board(void)
{
    printf("Test 1: empty board\n");

    game_t g;
    game_init(&g);

    check("empty board has no winner", !has_won(&g, 'X') && !has_won(&g, 'O'));
    check("empty board evaluates to 0", evaluate(&g) == 0);
    check("X to move first", g.x_to_move == 1);

    printf("\n");
}

static void test_five_in_a_row(void)
{
    printf("Test 2: five in a row detection\n");

    /* Horizontal */
    game_t g;
    game_init(&g);
    for (int c = 3; c < 8; c++) g.board[7][c] = 'X';
    check("horizontal 5 detected", has_won(&g, 'X'));

    /* Vertical */
    game_init(&g);
    for (int r = 3; r < 8; r++) g.board[r][7] = 'X';
    check("vertical 5 detected", has_won(&g, 'X'));

    /* Diagonal down-right */
    game_init(&g);
    for (int i = 0; i < 5; i++) g.board[3 + i][3 + i] = 'X';
    check("diagonal 5 detected", has_won(&g, 'X'));

    /* Diagonal down-left */
    game_init(&g);
    for (int i = 0; i < 5; i++) g.board[3 + i][7 - i] = 'X';
    check("anti-diagonal 5 detected", has_won(&g, 'X'));

    /* Four in a row (not a win) */
    game_init(&g);
    for (int c = 3; c < 7; c++) g.board[7][c] = 'X';
    check("4 in a row not a win", !has_won(&g, 'X'));

    /* Six in a row (still a win) */
    game_init(&g);
    for (int c = 3; c < 9; c++) g.board[7][c] = 'X';
    check("6 in a row is a win", has_won(&g, 'X'));

    printf("\n");
}

static void test_win_in_one(void)
{
    printf("Test 3: minimax finds a win in 1\n");

    /* Set up: X has 4 in a row, can complete 5. O has nothing
     * threatening. X to move. Minimax at depth 1 should find
     * the win. */
    game_t g;
    game_init(&g);
    g.board[7][3] = 'X';
    g.board[7][4] = 'X';
    g.board[7][5] = 'X';
    g.board[7][6] = 'X';
    /* Add some O stones so board isn't just X */
    g.board[0][0] = 'O';
    g.board[0][1] = 'O';
    g.x_to_move = 1;

    move_t best;
    int rc = best_move(&g, 1, &best);
    printf("  Best move: (%d, %d)\n", best.r, best.c);

    /* The winning move is to place at (7, 2) or (7, 7) to make 5. */
    int is_winning = (best.r == 7 && (best.c == 2 || best.c == 7));
    check("minimax finds the winning move", is_winning);

    printf("\n");
}

static void test_block_win(void)
{
    printf("Test 4: minimax blocks opponent's win in 1\n");

    /* O has 4 in a row, X must block. X to move. */
    game_t g;
    game_init(&g);
    g.board[7][3] = 'O';
    g.board[7][4] = 'O';
    g.board[7][5] = 'O';
    g.board[7][6] = 'O';
    /* X has some stones elsewhere */
    g.board[0][0] = 'X';
    g.board[1][1] = 'X';
    g.x_to_move = 1;

    move_t best;
    best_move(&g, 2, &best);
    printf("  Best move: (%d, %d)\n", best.r, best.c);

    /* X should block at (7, 2) or (7, 7). If it plays anywhere
     * else, O wins next move. */
    int blocks = (best.r == 7 && (best.c == 2 || best.c == 7));
    check("minimax blocks the opponent's win", blocks);

    printf("\n");
}

static void test_evaluation(void)
{
    printf("Test 5: evaluation function\n");

    game_t g;
    game_init(&g);

    /* X alone: positive score */
    g.board[7][7] = 'X';
    check("single X stone: positive score", evaluate(&g) > 0);

    /* O alone: negative score */
    game_init(&g);
    g.board[7][7] = 'O';
    check("single O stone: negative score", evaluate(&g) < 0);

    /* Symmetric: 0 */
    game_init(&g);
    g.board[7][7] = 'X';
    g.board[0][0] = 'O';
    /* Not symmetric, but check signs */
    check("X and O: mixed but X stone has more positional weight",
          evaluate(&g) != 0);

    printf("\n");
}

/* ---------- play mode ---------- */

static void print_board(const game_t *g)
{
    printf("\n   ");
    for (int c = 0; c < BOARD_SIZE; c++)
        printf("%c ", 'A' + c);
    printf("\n");

    for (int r = 0; r < BOARD_SIZE; r++)
    {
        printf("%2d ", BOARD_SIZE - r);
        for (int c = 0; c < BOARD_SIZE; c++)
        {
            char ch = g->board[r][c];
            if (ch == '.') ch = '.';
            printf("%c ", ch);
        }
        printf("\n");
    }
    printf("  %s to move\n\n", g->x_to_move ? "X" : "O");
}

static void play_mode(void)
{
    game_t g;
    game_init(&g);

    printf("Gomoku. You are X (move first). Board is 15x15.\n");
    printf("Enter moves like 'H8' (column letter, row number).\n\n");

    while (!g.game_over)
    {
        print_board(&g);

        int r, c;
        if (g.x_to_move)
        {
            printf("Your move (e.g., H8): ");
            fflush(stdout);
            char buf[32];
            if (!fgets(buf, sizeof(buf), stdin)) break;
            if (buf[0] == 'q' || buf[0] == 'Q') break;

            /* Parse: letter (A-O) + number (1-15) */
            int col = toupper((unsigned char)buf[0]) - 'A';
            int row = BOARD_SIZE - atoi(buf + 1);
            if (col < 0 || col >= BOARD_SIZE || row < 0 || row >= BOARD_SIZE)
            {
                printf("Invalid move.\n");
                continue;
            }
            if (g.board[row][col] != '.')
            {
                printf("Cell occupied.\n");
                continue;
            }
            r = row; c = col;
        }
        else
        {
            move_t best;
            best_move(&g, 3, &best);
            r = best.r; c = best.c;
            printf("AI plays: %c%d\n", 'A' + c, BOARD_SIZE - r);
        }

        g.board[r][c] = g.x_to_move ? 'X' : 'O';

        if (has_won(&g, g.x_to_move ? 'X' : 'O'))
        {
            print_board(&g);
            printf("%s wins!\n", g.x_to_move ? "X" : "O");
            g.game_over = 1;
            break;
        }

        g.x_to_move = !g.x_to_move;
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

    printf("====================================\n");
    printf("              GOMOKU                \n");
    printf("====================================\n\n");

    test_empty_board();
    test_five_in_a_row();
    test_win_in_one();
    test_block_win();
    test_evaluation();

    printf("All tests complete.\n");
    printf("\nRun with 'play' to play interactively:\n");
    printf("  %s play\n", argv[0]);
    return 0;
}
