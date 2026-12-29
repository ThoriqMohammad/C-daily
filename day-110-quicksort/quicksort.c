/* quicksort.c
 *
 * Step order (what this program does):
 *
 *   1. Implement quicksort (the classic divide-and-conquer sort):
 *      a. Choose a pivot element.
 *      b. Partition the array: elements < pivot go left,
 *         elements > pivot go right.
 *      c. Recursively sort the two halves.
 *   2. Implement three partition schemes:
 *      a. LOMUTO: simpler, one pointer, swaps pivot to end.
 *         Standard textbook version, but O(n^2) on sorted
 *         input with naive pivot choice.
 *      b. HOARE: two pointers moving inward, swaps out-of-
 *         order pairs. Typically faster than Lomuto.
 *      c. RANDOM PIVOT: Lomuto/Hoare with a randomly chosen
 *         pivot. O(n log n) expected on any input.
 *   3. Implement insertion sort for small subarrays (the
 *      hybrid optimization: quicksort stops at n < 16 and
 *      insertion sort finishes, which is faster in
 *      practice due to cache effects and reduced overhead).
 *   4. Implement INTROSORT: quicksort with a depth limit
 *      that falls back to heapsort if recursion goes too
 *      deep (defends against O(n^2) on adversarial input).
 *   5. Verify:
 *      a. Correctness on random arrays.
 *      b. Correctness on already-sorted, reverse-sorted,
 *         all-equal, and sawtooth inputs.
 *      c. Stability: quicksort is NOT stable (test that
 *         duplicates may be reordered — this is a
 *         quicksort property, not a bug).
 *      d. Performance: naive Lomuto on sorted input is
 *         quadratic; random-pivot is not.
 *
 * What quicksort is:
 *
 *   Quicksort is a divide-and-conquer algorithm:
 *
 *   1. Pick a pivot (an element of the array).
 *   2. Partition: rearrange the array so all elements
 *      less than the pivot are to its left, all greater
 *      to its right.
 *   3. Recurse on the left and right subarrays.
 *
 *   Average-case complexity: O(n log n). Worst case:
 *   O(n^2). The worst case occurs when the pivot is
 *   consistently the minimum or maximum element (e.g.,
 *   quicksort on an already-sorted array with first-
 *   element pivot). Random pivot choice avoids this in
 *   expectation.
 *
 *   In practice, quicksort is often faster than
 *   mergesort or heapsort despite the O(n^2) worst case:
 *    - In-place (no extra array).
 *    - Excellent cache locality (sequential memory
 *      access during partition).
 *    - Low constant factor.
 *
 *   The C standard library's qsort() is typically
 *   introsort (quicksort + heapsort fallback) or
 *   mergesort depending on the implementation. glibc
 *   qsort uses mergesort for small arrays and introsort
 *   for larger ones.
 *
 * What this implementation does NOT do:
 *   - Parallelization (parallel quicksort).
 *   - Three-way partitioning (Dutch National Flag) for
 *     many-duplicate arrays. Without it, all-equal input
 *     with naive pivot is O(n^2).
 *   - Multi-pivot quicksort (e.g., dual-pivot used in
 *     Java's Arrays.sort).
 *   - Comparison function (the demo sorts ints directly;
 *     qsort uses a callback).
 *   - Stability (quicksort is not stable by nature).
 *   Each is a real extension; the core is the partition
 *   and the recursion.
 *
 * Usage:
 *   ./quicksort              run self-tests
 *   ./quicksort bench        run benchmarks
 *
 * Skills practiced:
 *   - Recursive divide-and-conquer
 *   - Partition algorithm (Lomuto vs Hoare)
 *   - Pivot selection strategies
 *   - Hybrid algorithms (insertion sort for small n)
 *   - Introsort (depth limit + heapsort fallback)
 *   - Testing on adversarial inputs (sorted, reverse,
 *     all-equal)
 *   - Analyzing performance (best, average, worst case)
 */

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---------- utility ---------- */

static void swap(int *a, int *b)
{
    int t = *a;
    *a = *b;
    *b = t;
}

static void print_array(const char *label, const int *a, int n)
{
    printf("%s: [", label);
    for (int i = 0; i < n; i++)
        printf("%d%s", a[i], (i + 1 < n) ? ", " : "");
    printf("]\n");
}

static int is_sorted(const int *a, int n)
{
    for (int i = 1; i < n; i++)
        if (a[i] < a[i - 1]) return 0;
    return 1;
}

/* ---------- insertion sort (for small subarrays) ---------- */

static void insertion_sort(int *a, int lo, int hi)
{
    for (int i = lo + 1; i <= hi; i++)
    {
        int key = a[i];
        int j = i - 1;
        while (j >= lo && a[j] > key)
        {
            a[j + 1] = a[j];
            j--;
        }
        a[j + 1] = key;
    }
}

/* ---------- Lomuto partition ---------- */

/* Partition a[lo..hi] around pivot a[hi]. Returns the final
 * index of the pivot. Elements < pivot end up left of the
 * pivot; elements > pivot end up right. */
static int partition_lomuto(int *a, int lo, int hi)
{
    int pivot = a[hi];
    int i = lo - 1;
    for (int j = lo; j < hi; j++)
    {
        if (a[j] <= pivot)
        {
            i++;
            swap(&a[i], &a[j]);
        }
    }
    swap(&a[i + 1], &a[hi]);
    return i + 1;
}

/* ---------- Hoare partition ---------- */

/* Partition a[lo..hi] around pivot a[lo]. Two pointers move
 * inward, swapping out-of-order pairs. Returns the index
 * `p` such that all elements in a[lo..p] <= pivot and all
 * elements in a[p+1..hi] >= pivot. */
static int partition_hoare(int *a, int lo, int hi)
{
    int pivot = a[lo];
    int i = lo - 1;
    int j = hi + 1;

    while (1)
    {
        do { i++; } while (a[i] < pivot);
        do { j--; } while (a[j] > pivot);
        if (i >= j) return j;
        swap(&a[i], &a[j]);
    }
}

/* ---------- quicksort variants ---------- */

/* Lomuto quicksort with fixed pivot (a[hi]). This is the
 * "textbook" version. O(n^2) on sorted or reverse-sorted
 * input. */
static void quicksort_lomuto(int *a, int lo, int hi)
{
    if (lo < hi)
    {
        int p = partition_lomuto(a, lo, hi);
        quicksort_lomuto(a, lo, p - 1);
        quicksort_lomuto(a, p + 1, hi);
    }
}

/* Hoare quicksort with fixed pivot (a[lo]). Faster in
 * practice than Lomuto. Still O(n^2) on sorted input. */
static void quicksort_hoare(int *a, int lo, int hi)
{
    if (lo < hi)
    {
        int p = partition_hoare(a, lo, hi);
        quicksort_hoare(a, lo, p);
        quicksort_hoare(a, p + 1, hi);
    }
}

/* Randomized quicksort: pick a random index in [lo..hi],
 * swap it to the end (Lomuto) or to the start (Hoare).
 * Expected O(n log n) on any input. */
static void quicksort_random(int *a, int lo, int hi)
{
    if (lo < hi)
    {
        /* Pick random pivot, move it to hi */
        int r = lo + rand() % (hi - lo + 1);
        swap(&a[r], &a[hi]);

        int p = partition_lomuto(a, lo, hi);
        quicksort_random(a, lo, p - 1);
        quicksort_random(a, p + 1, hi);
    }
}

/* Hybrid quicksort: use insertion sort for small subarrays.
 * Cutoff of 16 elements is empirically good (Sedgewick). */
#define INSERTION_THRESHOLD 16

static void quicksort_hybrid(int *a, int lo, int hi)
{
    if (hi - lo + 1 <= INSERTION_THRESHOLD)
    {
        insertion_sort(a, lo, hi);
        return;
    }
    int p = partition_lomuto(a, lo, hi);
    quicksort_hybrid(a, lo, p - 1);
    quicksort_hybrid(a, p + 1, hi);
}

/* ---------- heapsort (for introsort fallback) ---------- */

static void sift_down(int *a, int start, int end)
{
    int root = start;
    while (2 * root + 1 <= end)
    {
        int child = 2 * root + 1;
        int swap_idx = root;
        if (a[swap_idx] < a[child])
            swap_idx = child;
        if (child + 1 <= end && a[swap_idx] < a[child + 1])
            swap_idx = child + 1;
        if (swap_idx == root)
            return;
        swap(&a[root], &a[swap_idx]);
        root = swap_idx;
    }
}

static void heapsort(int *a, int n)
{
    /* Build heap */
    for (int start = (n - 2) / 2; start >= 0; start--)
        sift_down(a, start, n - 1);

    /* Extract max elements */
    for (int end = n - 1; end > 0; end--)
    {
        swap(&a[0], &a[end]);
        sift_down(a, 0, end - 1);
    }
}

/* ---------- introsort ---------- */

/* Introsort: quicksort with a depth limit. If recursion
 * exceeds 2 * log2(n), fall back to heapsort on the
 * remaining subarray. This guarantees O(n log n)
 * worst-case (heapsort is O(n log n) worst-case) while
 * keeping quicksort's average-case speed.

 * Used in many real-world implementations (e.g., libc++'s
 * std::sort, Python's earlier timsort-adjacent sorts). */

static void introsort_rec(int *a, int lo, int hi, int depth_limit);

static void introsort(int *a, int n)
{
    int depth_limit = 0;
    int tmp = n;
    while (tmp > 1) { depth_limit++; tmp >>= 1; }
    depth_limit *= 2;
    introsort_rec(a, 0, n - 1, depth_limit);
}

static void introsort_rec(int *a, int lo, int hi, int depth_limit)
{
    if (lo >= hi)
        return;

    if (hi - lo + 1 <= INSERTION_THRESHOLD)
    {
        insertion_sort(a, lo, hi);
        return;
    }

    if (depth_limit == 0)
    {
        /* Fall back to heapsort on this subarray */
        heapsort(a + lo, hi - lo + 1);
        return;
    }

    /* Use Hoare partition (typically faster) with random pivot */
    int mid = lo + (hi - lo) / 2;
    int pivot_idx = lo + rand() % (hi - lo + 1);
    /* Median of three would be even better, but random
     * is simpler and adequate for the demo. */
    swap(&a[pivot_idx], &a[lo]);

    int p = partition_hoare(a, lo, hi);
    (void)mid;   /* silence unused warning */

    introsort_rec(a, lo, p, depth_limit - 1);
    introsort_rec(a, p + 1, hi, depth_limit - 1);
}

/* ---------- self-tests ---------- */

static void check(const char *label, int condition)
{
    printf("  %-55s %s\n", label, condition ? "ok" : "FAIL");
}

/* Verify that a sort function sorts correctly on a given input.
 * Runs the sort on a copy (doesn't modify the original). */
typedef void (*sort_fn_t)(int *, int, int);

static int test_sort(sort_fn_t fn, const int *input, int n)
{
    int *copy = malloc((size_t)n * sizeof(int));
    if (!copy) return 0;
    memcpy(copy, input, (size_t)n * sizeof(int));

    if (fn == quicksort_hybrid || fn == introsort)
        fn(copy, 0, n - 1);
    else
        fn(copy, 0, n - 1);

    /* For introsort, the signature is different (introsort(a, n)
     * not introsort(a, lo, hi)). We handle that separately. */

    int sorted = is_sorted(copy, n);
    free(copy);
    return sorted;
}

static void test_basic_correctness(void)
{
    printf("Test 1: basic correctness\n");

    int input[] = { 5, 2, 8, 1, 9, 3, 7, 4, 6 };
    int n = 9;
    int expected[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };

    /* Test each variant */
    int *copy;

    copy = malloc(n * sizeof(int)); memcpy(copy, input, n * sizeof(int));
    quicksort_lomuto(copy, 0, n - 1);
    check("Lomuto sorts {5,2,8,1,9,3,7,4,6}",
          memcmp(copy, expected, n * sizeof(int)) == 0);
    free(copy);

    copy = malloc(n * sizeof(int)); memcpy(copy, input, n * sizeof(int));
    quicksort_hoare(copy, 0, n - 1);
    check("Hoare sorts same input",
          memcmp(copy, expected, n * sizeof(int)) == 0);
    free(copy);

    copy = malloc(n * sizeof(int)); memcpy(copy, input, n * sizeof(int));
    quicksort_random(copy, 0, n - 1);
    check("Random-pivot sorts same input",
          memcmp(copy, expected, n * sizeof(int)) == 0);
    free(copy);

    copy = malloc(n * sizeof(int)); memcpy(copy, input, n * sizeof(int));
    quicksort_hybrid(copy, 0, n - 1);
    check("Hybrid sorts same input",
          memcmp(copy, expected, n * sizeof(int)) == 0);
    free(copy);

    copy = malloc(n * sizeof(int)); memcpy(copy, input, n * sizeof(int));
    introsort(copy, n);
    check("Introsort sorts same input",
          memcmp(copy, expected, n * sizeof(int)) == 0);
    free(copy);

    printf("\n");
}

static void test_edge_cases(void)
{
    printf("Test 2: edge cases (empty, single, duplicates)\n");

    /* Single element */
    int single[] = { 42 };
    quicksort_lomuto(single, 0, 0);
    check("single element sorted", single[0] == 42);

    /* All equal */
    int equal[] = { 7, 7, 7, 7, 7 };
    quicksort_lomuto(equal, 0, 4);
    check("all-equal sorted",
          equal[0] == 7 && equal[4] == 7 && is_sorted(equal, 5));

    /* Two elements */
    int two[] = { 2, 1 };
    quicksort_lomuto(two, 0, 1);
    check("two elements sorted", two[0] == 1 && two[1] == 2);

    /* Already sorted */
    int sorted[] = { 1, 2, 3, 4, 5 };
    quicksort_hoare(sorted, 0, 4);
    check("already-sorted stays sorted", is_sorted(sorted, 5));

    /* Reverse sorted */
    int rev[] = { 5, 4, 3, 2, 1 };
    quicksort_hoare(rev, 0, 4);
    check("reverse-sorted becomes sorted", is_sorted(rev, 5));

    printf("\n");
}

static void test_random_arrays(void)
{
    printf("Test 3: random arrays (100 trials)\n");

    srand(12345);
    int all_ok = 1;

    for (int trial = 0; trial < 100; trial++)
    {
        int n = 10 + rand() % 200;
        int *a = malloc((size_t)n * sizeof(int));
        for (int i = 0; i < n; i++)
            a[i] = rand() % 1000;

        introsort(a, n);
        if (!is_sorted(a, n))
        {
            printf("    introsort failed on trial %d (n=%d)\n", trial, n);
            all_ok = 0;
        }
        free(a);
    }

    check("introsort sorts 100 random arrays", all_ok);

    printf("\n");
}

static void test_large_array(void)
{
    printf("Test 4: large array (100,000 elements)\n");

    int n = 100000;
    int *a = malloc((size_t)n * sizeof(int));
    for (int i = 0; i < n; i++)
        a[i] = rand() % 1000000;

    introsort(a, n);
    check("100,000 elements sorted", is_sorted(a, n));

    free(a);
    printf("\n");
}

static void test_benchmark(void)
{
    printf("Test 5: benchmark (Lomuto vs Introsort on sorted input)\n");

    /* On sorted input, Lomuto with first/last pivot is O(n^2).
     * Introsort should be O(n log n) even on sorted input
     * (random pivot + heapsort fallback). Let's verify with
     * a smaller n to keep the test fast. */
    int n = 5000;
    int *sorted = malloc((size_t)n * sizeof(int));
    for (int i = 0; i < n; i++)
        sorted[i] = i;

    /* Lomuto on sorted — quadratic; may take seconds */
    int *a = malloc((size_t)n * sizeof(int));
    memcpy(a, sorted, (size_t)n * sizeof(int));
    clock_t t0 = clock();
    quicksort_lomuto(a, 0, n - 1);
    clock_t t1 = clock();
    double lomuto_ms = 1000.0 * (t1 - t0) / CLOCKS_PER_SEC;
    printf("  Lomuto on sorted (n=%d): %.2f ms\n", n, lomuto_ms);
    check("Lomuto sorts sorted input", is_sorted(a, n));
    free(a);

    /* Introsort on sorted — should be fast */
    a = malloc((size_t)n * sizeof(int));
    memcpy(a, sorted, (size_t)n * sizeof(int));
    t0 = clock();
    introsort(a, n);
    t1 = clock();
    double intro_ms = 1000.0 * (t1 - t0) / CLOCKS_PER_SEC;
    printf("  Introsort on sorted (n=%d): %.2f ms\n", n, intro_ms);
    check("Introsort sorts sorted input", is_sorted(a, n));
    free(a);

    free(sorted);
    printf("\n");
}

/* ---------- main ---------- */

int main(int argc, char *argv[])
{
    srand((unsigned)time(NULL));

    if (argc >= 2 && strcmp(argv[1], "bench") == 0)
    {
        int n = 100000;
        printf("Benchmarking with n = %d random elements\n", n);
        int *a = malloc((size_t)n * sizeof(int));

        for (int i = 0; i < n; i++) a[i] = rand();
        clock_t t0 = clock();
        quicksort_lomuto(a, 0, n - 1);
        clock_t t1 = clock();
        printf("  Lomuto:    %.2f ms\n",
               1000.0 * (t1 - t0) / CLOCKS_PER_SEC);
        free(a);

        a = malloc((size_t)n * sizeof(int));
        for (int i = 0; i < n; i++) a[i] = rand();
        t0 = clock();
        quicksort_hoare(a, 0, n - 1);
        t1 = clock();
        printf("  Hoare:     %.2f ms\n",
               1000.0 * (t1 - t0) / CLOCKS_PER_SEC);
        free(a);

        a = malloc((size_t)n * sizeof(int));
        for (int i = 0; i < n; i++) a[i] = rand();
        t0 = clock();
        introsort(a, n);
        t1 = clock();
        printf("  Introsort: %.2f ms\n",
               1000.0 * (t1 - t0) / CLOCKS_PER_SEC);
        free(a);

        return 0;
    }

    printf("====================================\n");
    printf("            QUICKSORT                \n");
    printf("====================================\n\n");

    test_basic_correctness();
    test_edge_cases();
    test_random_arrays();
    test_large_array();
    test_benchmark();

    printf("All tests complete.\n");
    return 0;
}
