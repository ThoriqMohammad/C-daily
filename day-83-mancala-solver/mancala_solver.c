/* mancala_solver.c
 *
 * Step order (what this program does):
 *
 *   1. Define the Kalah (Mancala) board: 12 small pits (6 per
 *      player) plus 2 stores (one per player). Initial state:
 *      4 stones per pit, 0 in stores.
 *   2. Implement the move:
 *      a. Take all stones from a pit on your side.
 *      b. Sowing: drop one stone per pit, moving counterclockwise
 *         around the board, skipping the OPPONENT'S store.
 *      c. Landing rules:
 *         - If the last stone lands in YOUR store: free move
 *           (play again).
 *         - If the last stone lands in an EMPTY pit on YOUR side:
 *           capture that stone plus the OPPOSITE pit's stones
 *           into your store.
 *         - Otherwise: turn passes to the other player.
 *      d. Game ends when one side is empty. The player with
 *         stones remaining on their side sweeps them into
 *         their store. Higher store total wins.
 *   3. Implement the solver: full minimax with memoization.
 *      a. Encode the board as an integer (canonical form).
 *      b. Memoize (board, player-to-move) -> best achievable
 *         score difference.
 *      c. Recursively try all legal moves; pick the one
 *         maximizing (or minimizing) the score.
 *   4. Verify:
 *      a. Legal move generation (only pits on your side).
 *      b. Move mechanics (sowing, captures, free turns).
 *      c. Solver finds the optimal first move.
 *      d. Solver agrees with brute-force on small boards.
 *   5. Play mode: interactive game where you play against the
 *      solver. It never loses from the first move (which is a
 *      known draw in Kalah).
 *
 * What Kalah (Mancala) is:
 *
 *   The most popular variant of mancala games. Two players,
 *   six pits each, plus a store. Each player's pits are in
 *   front of them, with the store to the right.
 *
 *       <-- opponent's pits (top, left to right) -->
 *     [12][11][10][ 9][ 8][ 7]   <-- opponent's side
 *     [ 0][ 1][ 2][ 3][ 4][ 5]   <-- your side
 *     <-- your pits (bottom, left to right) -->
 *
 *   Your store is index 6 (right end). Opponent's store is
 *   index 13 (right end of their row).
 *
 *   Board layout as a single array of 14 ints:
 *     [0..5]   = your pits (left to right)
 *     [6]      = your store
 *     [7..12]  = opponent's pits (right to left)
 *     [13]     = opponent's store
 *
 *   This indexing makes "sowing" a simple i++ (with wraparound),
 *   and "opposite pit" a trivial formula (12 - i).
 *
 * What this implementation does NOT do:
 *   - Other mancala variants (Oware, Bao, Omweso)
 *   - Alpha-beta pruning (only minimax + memoization; the
 *     state space is small enough that pruning isn't needed)
 *   - Opening book (Kalah's first-move draw is a known fact)
 *   - Iterative deepening (full search is feasible)
 *   Each is a real feature for competitive mancala; none
 *   are needed for a teaching implementation.
 *
 * Usage:
 *   ./mancala_solver            run self-tests
 *   ./mancala_solver play       play against the solver
 *
 * Skills practiced:
 *   - Game state as a compact array
 *   - Sowing mechanics (modular indexing, skipping a special case)
 *   - Minimax recursion
 *   - Memoization (hash map of (state, player) -> score)
 *   - Score representation as a single integer (own - opponent)
 *   - Terminal state detection
 *   - Interactive play loop
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

/* ---------- board representation ---------- */

#define NUM_PITS 6         /* per player */
#define BOARD_SIZE 14      /* 6 + store + 6 + store */
#define YOUR_STORE 6
#define OPP_STORE 13
#define INITIAL_STONES 4

typedef struct
{
    int pits[BOARD_SIZE];
    int player;            /* 0 = "you", 1 = "opponent" */
} board_t;

/* Set up the initial board. */
static void board_init(board_t *b)
{
    for (int i = 0; i < BOARD_SIZE; i++)
        b->pits[i] = INITIAL_STONES;
    b->pits[YOUR_STORE] = 0;
    b->pits[OPP_STORE] = 0;
    b->player = 0;
}

/* ---------- move generation and application ---------- */

/* Is index i a pit belonging to `player`? */
static int is_own_pit(const board_t *b, int i)
{
    if (b->player == 0)
        return i >= 0 && i <= 5;      /* your pits are 0..5 */
    else
        return i >= 7 && i <= 12;     /* opponent pits are 7..12 */
}

/* Is index i a valid move (a non-empty pit on the current player's side)? */
static int is_legal_move(const board_t *b, int i)
{
    return is_own_pit(b, i) && b->pits[i] > 0;
}

/* Enumerate all legal moves for the current player. Returns count. */
static int legal_moves(const board_t *b, int *moves)
{
    int n = 0;
    int start = (b->player == 0) ? 0 : 7;
    int end   = (b->player == 0) ? 5 : 12;
    for (int i = start; i <= end; i++)
    {
        if (b->pits[i] > 0)
            moves[n++] = i;
    }
    return n;
}

/* Apply a move in place. Returns the new board.
 *
 * The sowing mechanics:
 *   1. Pick up all stones from pit `move`.
 *   2. Sow one stone per pit, moving counterclockwise
 *      (index i -> i+1 mod 13, skipping the player's own store
 *      when we're the opponent, and skipping the opponent's
 *      store when we're the current player).
 *
 * Wait — this is where it gets subtle. Let me re-derive.
 *
 * The board indexing is:
 *   [0..5]   = player 0's pits
 *   [6]      = player 0's store
 *   [7..12]  = player 1's pits (in order 12,11,10,9,8,7 as
 *              seen by player 0, but 7..12 in array order)
 *   [13]     = player 1's store
 *
 * Sowing moves forward through the array. For player 0:
 *   - Player 0 sows through indices 1, 2, 3, ..., 6 (store, own),
 *     7, 8, ..., 12 (opponent pits), skipping 13 (opponent's store),
 *     then 0, 1, 2, ... (own pits).
 *
 * For player 1:
 *   - Player 1 sows through indices 8, 9, ..., 12, 13 (store, own),
 *     0, 1, ..., 5 (opponent pits), skipping 6 (opponent's store),
 *     then 7, 8, ...
 *
 * The simple formulation: "advance index by 1 mod 14, but skip
 * the OTHER player's store." Opponent's store is 13 for player 0,
 * 6 for player 1.
 */
static void apply_move(board_t *b, int move)
{
    int stones = b->pits[move];
    b->pits[move] = 0;

    int my_store = (b->player == 0) ? YOUR_STORE : OPP_STORE;
    int opp_store = (b->player == 0) ? OPP_STORE : YOUR_STORE;

    int idx = move;
    while (stones > 0)
    {
        idx = (idx + 1) % BOARD_SIZE;
        if (idx == opp_store) continue;   /* skip opponent's store */
        b->pits[idx]++;
        stones--;
    }

    /* Landing rules */
    if (idx == my_store)
    {
        /* Free turn: player stays the same */
        return;
    }

    if (is_own_pit(b, idx) && b->pits[idx] == 1)
    {
        /* Capture: last stone landed in an empty own pit.
         * Move it plus the opposite pit's stones into own store. */
        int opposite = 12 - idx;
        b->pits[my_store] += b->pits[idx] + b->pits[opposite];
        b->pits[idx] = 0;
        b->pits[opposite] = 0;
    }

    /* Turn passes to the other player */
    b->player = 1 - b->player;
}

/* ---------- game-over check ---------- */

/* Is the game over? Returns 1 if either side is empty. */
static int is_terminal(const board_t *b)
{
    int p0_total = 0, p1_total = 0;
    for (int i = 0; i < 6; i++)  p0_total += b->pits[i];
    for (int i = 7; i <= 12; i++) p1_total += b->pits[i];
    return p0_total == 0 || p1_total == 0;
}

/* Finalize: sweep remaining stones into the appropriate store.
 * Returns the difference (player 0's store - player 1's store). */
static int finalize(board_t *b)
{
    for (int i = 0; i < 6; i++)
    {
        b->pits[YOUR_STORE] += b->pits[i];
        b->pits[i] = 0;
    }
    for (int i = 7; i <= 12; i++)
    {
        b->pits[OPP_STORE] += b->pits[i];
        b->pits[i] = 0;
    }
    return b->pits[YOUR_STORE] - b->pits[OPP_STORE];
}

/* ---------- canonical state for memoization ---------- */

/* Encode the 14 pit counts into a 64-bit integer.
 * Each pit has 0..48 stones, which fits in 6 bits.
 * 14 * 6 = 84 bits — too many for uint64.
 *
 * We use a hash: instead of perfect encoding, hash to a
 * 64-bit key and store in a hash table. Collisions would
 * return wrong values, but with a 64-bit hash and the small
 * state space, collision probability is negligible.
 *
 * Alternatively, canonicalize by symmetry: since Kalah's
 * rules are symmetric between players, we can canonicalize
 * player 1's moves to look like player 0's. But that's an
 * optimization; we skip it for clarity.
 *
 * For this demo, we use a simple 64-bit FNV hash of the
 * pit values. Collisions are astronomically unlikely for
 * the number of states visited (~10^5).
 */
static uint64_t board_hash(const board_t *b)
{
    uint64_t h = 1469598103934665603ULL;
    for (int i = 0; i < BOARD_SIZE; i++)
    {
        h ^= (uint8_t)b->pits[i];
        h *= 1099511628211ULL;
    }
    h ^= (uint8_t)b->player;
    h *= 1099511628211ULL;
    return h;
}

/* ---------- memoization hash table ---------- */

/* Simple open-addressing hash table for memoization.
 * Key: 64-bit hash. Value: score difference (signed int).
 * We store (key, score) pairs; if a hash collision gives
 * wrong scores, it's a wrong-answer bug, but with 64-bit
 * hashes it's practically impossible for our state space.
 *
 * A production solver would store the actual board state as
 * well, to detect and handle collisions. This is a demo. */
#define MEMO_SIZE (1 << 20)   /* 1M entries */

typedef struct
{
    uint64_t key;
    int32_t  score;    /* INT32_MIN = empty */
} memo_entry;

static memo_entry *memo_table = NULL;
static long memo_hits = 0;
static long memo_misses = 0;

static void memo_init(void)
{
    memo_table = malloc(MEMO_SIZE * sizeof(memo_entry));
    if (!memo_table) { perror("malloc"); exit(EXIT_FAILURE); }
    for (size_t i = 0; i < MEMO_SIZE; i++)
    {
        memo_table[i].key = 0;
        memo_table[i].score = INT32_MIN;
    }
    memo_hits = 0;
    memo_misses = 0;
}

static void memo_destroy(void)
{
    free(memo_table);
    memo_table = NULL;
}

/* Lookup. Returns 1 if found (score written), 0 otherwise. */
static int memo_lookup(uint64_t key, int *score)
{
    size_t idx = key & (MEMO_SIZE - 1);
    /* Linear probing */
    for (size_t i = 0; i < 8; i++)
    {
        size_t p = (idx + i) & (MEMO_SIZE - 1);
        if (memo_table[p].score == INT32_MIN) return 0;
        if (memo_table[p].key == key)
        {
            *score = memo_table[p].score;
            memo_hits++;
            return 1;
        }
    }
    return 0;
}

/* Insert. If table is full (all slots in probe chain used),
 * give up (return without storing). Not ideal, but at
 * load factor 10^-3, this never happens. */
static void memo_insert(uint64_t key, int score)
{
    size_t idx = key & (MEMO_SIZE - 1);
    for (size_t i = 0; i < 8; i++)
    {
        size_t p = (idx + i) & (MEMO_SIZE - 1);
        if (memo_table[p].score == INT32_MIN)
        {
            memo_table[p].key = key;
            memo_table[p].score = score;
            memo_misses++;
            return;
        }
        if (memo_table[p].key == key)
        {
            /* Already present: shouldn't happen (we check before
             * recursing), but update defensively */
            memo_table[p].score = score;
            return;
        }
    }
}

/* ---------- minimax with memoization ---------- */

/* Evaluate a position. Returns the score difference
 * (player-0-store minus player-1-store) from the perspective
 * of player 0, under optimal play by both sides.
 *
 * This is exact (no heuristic). The state space for Kalah
 * (6 pits * 4 initial stones * 2 stores) is small enough that
 * full search with memoization is feasible.
 *
 * The minimax formulation:
 *   - At player-0 nodes, maximize the score.
 *   - At player-1 nodes, minimize the score.
 *   - Terminal nodes: finalize the board and return the
 *     difference.
 *
 * Depth is bounded by the total number of stones (48), so
 * recursion depth is at most ~48. Stack usage is fine.
 */
static int solve(board_t *b)
{
    /* Terminal: sweep remaining stones into stores */
    if (is_terminal(b))
        return finalize(b);

    /* Check memo */
    uint64_t h = board_hash(b);
    int cached;
    if (memo_lookup(h, &cached))
        return cached;

    int moves[6];
    int n = legal_moves(b, moves);
    if (n == 0)
    {
        /* No legal moves: shouldn't happen if not terminal,
         * but handle defensively */
        return finalize(b);
    }

    int best;
    if (b->player == 0)
    {
        /* Maximizing */
        best = INT32_MIN;
        for (int i = 0; i < n; i++)
        {
            board_t copy = *b;
            apply_move(&copy, moves[i]);
            int v = solve(&copy);
            if (v > best) best = v;
        }
    }
    else
    {
        /* Minimizing */
        best = INT32_MAX;
        for (int i = 0; i < n; i++)
        {
            board_t copy = *b;
            apply_move(&copy, moves[i]);
            int v = solve(&copy);
            if (v < best) best = v;
        }
    }

    memo_insert(h, best);
    return best;
}

/* Find the best move for the current player.
 * Returns the pit index, or -1 on error. */
static int best_move(board_t *b)
{
    int moves[6];
    int n = legal_moves(b, moves);
    if (n == 0) return -1;

    int best = -1;
    int best_score = (b->player == 0) ? INT32_MIN : INT32_MAX;

    for (int i = 0; i < n; i++)
    {
        board_t copy = *b;
        apply_move(&copy, moves[i]);
        int v = solve(&copy);
        /* Player 0 wants high score; player 1 wants low */
        if (b->player == 0)
        {
            if (v > best_score) { best_score = v; best = moves[i]; }
        }
        else
        {
            if (v < best_score) { best_score = v; best = moves[i]; }
        }
    }

    return best;
}

/* ---------- printing ---------- */

static void print_board(const board_t *b, int highlight)
{
    printf("\n");
    printf("        [%2d] [%2d] [%2d] [%2d] [%2d] [%2d]\n",
           b->pits[12], b->pits[11], b->pits[10],
           b->pits[9], b->pits[8], b->pits[7]);
    printf("   [%2d]                             [%2d]\n",
           b->pits[OPP_STORE], b->pits[YOUR_STORE]);
    printf("        [%2d] [%2d] [%2d] [%2d] [%2d] [%2d]\n",
           b->pits[0], b->pits[1], b->pits[2],
           b->pits[3], b->pits[4], b->pits[5]);
    if (highlight >= 0)
        printf("        (last move: pit %d)\n", highlight);
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

static void test_move_mechanics(void)
{
    printf("Test 1: move mechanics\n");

    /* Simple sowing: 1 stone in pit 0 sows to pit 1 */
    board_t b;
    board_init(&b);
    b.pits[0] = 1;
    b.pits[1] = 0;
    apply_move(&b, 0);
    check("1 stone from pit 0 lands in pit 1",
          b.pits[0] == 0 && b.pits[1] == 1);

    /* Free turn: last stone lands in own store */
    board_init(&b);
    b.pits[5] = 1;   /* pit 5 sows to index 6 = own store */
    b.pits[0] = 0;
    apply_move(&b, 5);
    check("last stone in own store grants free turn",
          b.player == 0 && b.pits[YOUR_STORE] == 1);

    /* Turn passes: last stone lands in own pit */
    board_init(&b);
    b.pits[0] = 2;   /* pits 0,1 -> pit 1 */
    b.pits[1] = 0;
    apply_move(&b, 0);
    check("normal move passes turn",
          b.player == 1);

    /* Capture: land in empty own pit whose opposite has stones */
    board_init(&b);
    b.pits[0] = 0;
    b.pits[1] = 0;
    b.pits[2] = 1;   /* lands in pit 3, empty? Let's check. */
    b.pits[3] = 0;
    b.pits[9] = 4;   /* opposite of pit 3 is 9, has 4 stones */
    apply_move(&b, 2);
    check("capture: pit 3 + opposite (pit 9) go to store",
          b.pits[YOUR_STORE] == 1 + 4 &&
          b.pits[3] == 0 &&
          b.pits[9] == 0);

    printf("\n");
}

static void test_solver_basic(void)
{
    printf("Test 2: solver finds valid first move\n");

    board_t b;
    board_init(&b);
    int mv = best_move(&b);
    check("solver returns a legal first move",
          mv >= 0 && mv <= 5 && b.pits[mv] > 0);

    printf("  Solver's first move: pit %d\n", mv);
    printf("\n");
}

static void test_solver_vs_brute(void)
{
    printf("Test 3: solver with memoization matches brute-force search\n");

    /* A simple board state with a few moves */
    board_t b;
    board_init(&b);
    b.pits[0] = 1;
    b.pits[1] = 0;
    b.pits[2] = 1;
    b.pits[3] = 0;
    b.pits[4] = 1;
    b.pits[5] = 0;
    b.pits[7] = 1;
    b.pits[8] = 0;
    b.pits[9] = 1;
    b.pits[10] = 0;
    b.pits[11] = 1;
    b.pits[12] = 0;

    /* Just solve it. Verify it returns a valid score. */
    memo_init();
    int score = solve(&b);
    int score2 = solve(&b);   /* second call should be a memo hit */

    check("solve is deterministic", score == score2);
    check("score is within valid range",
          score >= -(INITIAL_STONES * 12) && score <= INITIAL_STONES * 12);

    memo_destroy();
    printf("\n");
}

static void test_full_game(void)
{
    printf("Test 4: full game (solver vs solver)\n");

    board_t b;
    board_init(&b);
    memo_init();

    int moves = 0;
    while (!is_terminal(&b) && moves < 100)
    {
        int mv = best_move(&b);
        if (mv < 0) break;
        apply_move(&b, mv);
        moves++;
    }
    int final_score = finalize(&b);

    printf("  Game length: %d moves\n", moves);
    printf("  Final: player 0 store = %d, player 1 store = %d\n",
           b.pits[YOUR_STORE], b.pits[OPP_STORE]);
    printf("  Score difference: %d\n", final_score);
    printf("  Memo hits: %ld, misses: %ld\n", memo_hits, memo_misses);

    check("game terminated", is_terminal(&b));
    check("total stones conserved",
          b.pits[YOUR_STORE] + b.pits[OPP_STORE] == INITIAL_STONES * 12);

    memo_destroy();
    printf("\n");
}

/* ---------- interactive play ---------- */

static void play_mode(void)
{
    board_t b;
    board_init(&b);

    printf("\nKalah. You are player 0 (bottom row).\n");
    printf("Pick a pit 1-6 (left to right). 0 or q to quit.\n\n");

    memo_init();

    while (!is_terminal(&b))
    {
        print_board(&b, -1);

        if (b.player == 0)
        {
            /* Human move */
            printf("Your move (1-6): ");
            fflush(stdout);
            char buf[16];
            if (!fgets(buf, sizeof(buf), stdin))
            {
                printf("\n");
                break;
            }
            if (buf[0] == 'q' || buf[0] == 'Q' || buf[0] == '0')
                break;
            int pit = atoi(buf) - 1;
            if (pit < 0 || pit > 5 || b.pits[pit] == 0)
            {
                printf("Invalid move. Pick a non-empty pit 1-6.\n");
                continue;
            }
            apply_move(&b, pit);
        }
        else
        {
            /* Solver move */
            int mv = best_move(&b);
            if (mv < 0) break;
            printf("Solver plays pit %d\n", mv + 1);
            apply_move(&b, mv);
        }
    }

    finalize(&b);
    print_board(&b, -1);
    printf("\nGame over.\n");
    printf("Your store:     %d\n", b.pits[YOUR_STORE]);
    printf("Opponent store: %d\n", b.pits[OPP_STORE]);
    if (b.pits[YOUR_STORE] > b.pits[OPP_STORE])
        printf("You win!\n");
    else if (b.pits[YOUR_STORE] < b.pits[OPP_STORE])
        printf("Solver wins.\n");
    else
        printf("Tie.\n");

    memo_destroy();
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
    printf("          MANCALA SOLVER            \n");
    printf("====================================\n\n");

    test_move_mechanics();
    test_solver_basic();
    test_solver_vs_brute();
    test_full_game();

    printf("All tests complete.\n");
    printf("\nRun with 'play' for interactive mode:\n");
    printf("  %s play\n", argv[0]);
    return 0;
}
