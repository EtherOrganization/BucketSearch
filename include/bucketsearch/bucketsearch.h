/*
 * BucketSearch for sorted uint64_t and int64_t arrays
 * SPDX-License-Identifier: MIT
 *
 * MIT License
 *
 * Copyright (c) 2026 Matija Perovic
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#ifndef BUCKETSEARCH_BUCKETSEARCH_H
#define BUCKETSEARCH_BUCKETSEARCH_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

/* Number of size_t entries, including the final end offset. Zero means
 * invalid k or a table too large to represent in bytes on this platform. */
static inline size_t bucketsearch_u64_table_entries(uint32_t k) {
    if (k == 0 || k > 24) return 0;
    const uint32_t count = (UINT32_C(1) << k) + 1;
#if SIZE_MAX <= UINT32_MAX
    if (count > SIZE_MAX / sizeof(size_t)) return 0;
#endif
    return (size_t)count;
}

static inline uint32_t bucketsearch_detail_width(uint64_t x) {
#if (defined(__GNUC__) || defined(__clang__)) && ULLONG_MAX == UINT64_MAX
    return x ? 64u - (uint32_t)__builtin_clzll(x) : 1u;
#else
    uint32_t width = 1;
    while (x >>= 1) ++width;
    return width;
#endif
}

/* All offsets use the bit width of the span. Pad on the right if k is wider. */
static inline uint32_t bucketsearch_detail_prefix(uint64_t x, uint32_t width, uint32_t k) {
    if (width >= k) return (uint32_t)(x >> (width - k));
    return (uint32_t)(x << (k - width));
}

/* Build a table for n nondecreasing keys. a may be NULL only when n == 0.
 * start must be a separate writable array of capacity size_t entries.
 * Returns 0 on success. On error the table is unchanged.
 * -1 invalid pointer, -2 invalid k, -3 short table, -4 excessive n,
 * -5 unsorted keys. */
static inline int bucketsearch_u64_build_checked(const uint64_t *a, size_t n,
                                                 uint32_t k, size_t *start,
                                                 size_t capacity) {
    const size_t required = bucketsearch_u64_table_entries(k);
    if (!start || (!a && n)) return -1;
    if (!required) return -2;
    if (capacity < required) return -3;
    if (n > SIZE_MAX / sizeof(*a) || n > (size_t)PTRDIFF_MAX) return -4;

    /* Validate the range before using its endpoints to compute prefixes. */
    for (size_t i = 1; i < n; ++i) {
        if (a[i] < a[i - 1]) return -5;
    }

    /* Relative keys keep a large common prefix from wasting the table. */
    const uint64_t base = n ? a[0] : 0;
    const uint32_t width = bucketsearch_detail_width(n ? a[n - 1] - base : 0);
    size_t next = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t p = bucketsearch_detail_prefix(a[i] - base, width, k);
        /* Empty buckets and the first occupied bucket share a boundary. */
        while (next <= p) start[next++] = i;
    }
    while (next < required) start[next++] = n;
    return 0;
}

/* Use the same a, n, k and unmodified table as a successful build.
 * Return the first matching index or -1 on a miss or detected error.
 * capacity is measured in size_t entries, not bytes. */
static inline ptrdiff_t bucketsearch_u64_find_checked(const uint64_t *a, size_t n,
                                                      uint32_t k, const size_t *start,
                                                      size_t capacity, uint64_t x) {
    const size_t required = bucketsearch_u64_table_entries(k);
    if (!a || !start || !n || !required || capacity < required) return -1;
    if (n > SIZE_MAX / sizeof(*a) || n > (size_t)PTRDIFF_MAX) return -1;

    const uint64_t base = a[0], last = a[n - 1];
    if (x < base || x > last) return -1;
    const uint32_t width = bucketsearch_detail_width(last - base);
    const uint32_t p = bucketsearch_detail_prefix(x - base, width, k);
    size_t lo = start[p];
    const size_t end = start[p + 1];
    if (lo >= end || end > n) return -1;
    if (x < a[lo] || x > a[end - 1]) return -1;

    /* Lower bound in [lo, end) preserves first-match semantics for ties. */
    size_t hi = end;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (a[mid] < x) lo = mid + 1;
        else hi = mid;
    }
    return lo < end && a[lo] == x ? (ptrdiff_t)lo : -1;
}

/* Original API. The caller guarantees bucketsearch_u64_table_entries(k) slots.
 * Prefer the checked functions when the available capacity is known. */
static inline int bucketsearch_u64_build(const uint64_t *a, size_t n, uint32_t k,
                                         size_t *start) {
    return bucketsearch_u64_build_checked(a, n, k, start, bucketsearch_u64_table_entries(k));
}

static inline ptrdiff_t bucketsearch_u64_find(const uint64_t *a, size_t n, uint32_t k,
                                              const size_t *start, uint64_t x) {
    return bucketsearch_u64_find_checked(a, n, k, start, bucketsearch_u64_table_entries(k), x);
}

/* Signed keys retain their native order for comparisons. For x >= base,
 * unsigned subtraction gives the exact distance even from INT64_MIN to
 * INT64_MAX. Convert both operands before subtracting to avoid overflow. */
static inline uint64_t bucketsearch_detail_distance(int64_t x, int64_t base) {
    return (uint64_t)x - (uint64_t)base;
}

static inline size_t bucketsearch_i64_table_entries(uint32_t k) {
    return bucketsearch_u64_table_entries(k);
}

/* Build a table for n keys in signed order. a may be NULL only when n == 0.
 * start must be a separate writable array of capacity size_t entries.
 * Returns 0 on success. On error the table is unchanged.
 * -1 invalid pointer, -2 invalid k, -3 short table, -4 excessive n,
 * -5 unsorted keys. */
static inline int bucketsearch_i64_build_checked(const int64_t *a, size_t n,
                                                 uint32_t k, size_t *start,
                                                 size_t capacity) {
    const size_t required = bucketsearch_i64_table_entries(k);
    if (!start || (!a && n)) return -1;
    if (!required) return -2;
    if (capacity < required) return -3;
    if (n > SIZE_MAX / sizeof(*a) || n > (size_t)PTRDIFF_MAX) return -4;

    /* Validate the range before using its endpoints to compute prefixes. */
    for (size_t i = 1; i < n; ++i) {
        if (a[i] < a[i - 1]) return -5;
    }

    /* Relative keys keep a large common prefix from wasting the table. */
    const int64_t base = n ? a[0] : 0;
    const uint64_t span = n ? bucketsearch_detail_distance(a[n - 1], base) : 0;
    const uint32_t width = bucketsearch_detail_width(span);
    size_t next = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint64_t offset = bucketsearch_detail_distance(a[i], base);
        const uint32_t p = bucketsearch_detail_prefix(offset, width, k);
        /* Empty buckets and the first occupied bucket share a boundary. */
        while (next <= p) start[next++] = i;
    }
    while (next < required) start[next++] = n;
    return 0;
}

/* Use the same a, n, k and unmodified table as a successful build.
 * Return the first matching index or -1 on a miss or detected error.
 * capacity is measured in size_t entries, not bytes. */
static inline ptrdiff_t bucketsearch_i64_find_checked(const int64_t *a, size_t n,
                                                      uint32_t k, const size_t *start,
                                                      size_t capacity, int64_t x) {
    const size_t required = bucketsearch_i64_table_entries(k);
    if (!a || !start || !n || !required || capacity < required) return -1;
    if (n > SIZE_MAX / sizeof(*a) || n > (size_t)PTRDIFF_MAX) return -1;

    const int64_t base = a[0], last = a[n - 1];
    if (x < base || x > last) return -1;
    const uint32_t width = bucketsearch_detail_width(bucketsearch_detail_distance(last, base));
    const uint64_t offset = bucketsearch_detail_distance(x, base);
    const uint32_t p = bucketsearch_detail_prefix(offset, width, k);
    size_t lo = start[p];
    const size_t end = start[p + 1];
    if (lo >= end || end > n) return -1;
    if (x < a[lo] || x > a[end - 1]) return -1;

    /* Lower bound in [lo, end) preserves first-match semantics for ties. */
    size_t hi = end;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        if (a[mid] < x) lo = mid + 1;
        else hi = mid;
    }
    return lo < end && a[lo] == x ? (ptrdiff_t)lo : -1;
}

/* Short forms. The caller guarantees bucketsearch_i64_table_entries(k) slots.
 * Prefer the checked functions when the available capacity is known. */
static inline int bucketsearch_i64_build(const int64_t *a, size_t n, uint32_t k,
                                         size_t *start) {
    return bucketsearch_i64_build_checked(a, n, k, start, bucketsearch_i64_table_entries(k));
}

static inline ptrdiff_t bucketsearch_i64_find(const int64_t *a, size_t n, uint32_t k,
                                              const size_t *start, int64_t x) {
    return bucketsearch_i64_find_checked(a, n, k, start, bucketsearch_i64_table_entries(k), x);
}

#endif /* BUCKETSEARCH_BUCKETSEARCH_H */
