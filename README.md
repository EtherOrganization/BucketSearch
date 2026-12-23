# BucketSearch

BucketSearch finds the **first occurrence** of a `uint64_t` in a sorted array.
Copy [`bucketsearch.h`](include/bucketsearch/bucketsearch.h) into a C99 or
C++11 project. There is no separate library to build or link.

## When to use it

Use BucketSearch for **many exact lookups on the same sorted array**, especially
when keys have irregular gaps but are spread across the numeric range.
Build the table once and share it across readers while the data stays unchanged.

- **Game assets and archives.** Sort asset IDs alongside file offsets. Use the
  returned index to locate a texture, sound or model in the archive.
- **Telemetry and replay logs.** Find the first event at an exact timestamp,
  then scan forward while the timestamps match.
- **Catalog lookups.** Match incoming product or device IDs against a fixed
  catalog. Use each matching row index to read the other columns.

For one million irregular IDs and one million lookups, BucketSearch took
**20.11 ms including the table build**, versus **95.19 ms** for binary search.
With only 10,000 lookups, binary search finished first. The [batch results](#choosing-k)
show how the choice changes with the number of lookups per build.

## Try it

Save this as `example.c` beside the header. Compile with
`cc -std=c99 -O3 example.c -o example` and run `./example`.

```c
#include "bucketsearch.h"

int main(void) {
    const uint64_t ticks[] = {100, 101, 102, 103, 103, 107};
    const size_t n = sizeof ticks / sizeof ticks[0];
    enum { k = 2, entries = (1 << k) + 1 };
    size_t start[entries];

    if (bucketsearch_u64_build_checked(ticks, n, k, start, entries) != 0)
        return 1;

    ptrdiff_t first = bucketsearch_u64_find_checked(ticks, n, k, start, entries, 103);
    ptrdiff_t missing = bucketsearch_u64_find_checked(ticks, n, k, start, entries, 105);
    return first == 3 && missing == -1 ? 0 : 1;
}
```

### How the lookup works

Subtracting the first tick gives offsets `0, 1, 2, 3, 3, 7`. The largest
offset needs three bits. With `k = 2`, the leading two bits of each three-bit
offset select one of four buckets. The table stores five boundaries,
`{0, 2, 5, 5, 6}`. The last one is the array length.

| Prefix | Ticks | Index range |
| --- | --- | --- |
| 00 | 100, 101 | `[0, 2)` |
| 01 | 102, 103, 103 | `[2, 5)` |
| 10 | Empty | `[5, 5)` |
| 11 | 107 | `[5, 6)` |

Tick 103 has offset 3, or `011` in binary. A lower-bound search in bucket
`01` finds the first match at index 3. Tick 105 lands in the empty bucket.
Using offsets keeps the same buckets when all timestamps shift by the same amount.

## Choosing k

`k` is the number of prefix bits, from 1 to 24. For a million well-spread
keys, **start with `k = 16`** for a table of about 512 KiB. Try **`k = 19`**
if you have about 4 MiB available and expect a million lookups per build.

The benchmark timed **one build plus the lookups** for every supported
`k` and compared the lowest median with binary search. Each batch used
sorted keys with random gaps, 50% hits and misses one unit from a stored key.
Bold times mark the faster choice in each row.

| Keys | Lookups per build | Fastest tested k | Table | BucketSearch | Binary search |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 1 million | 10,000 | 14 | 128 KiB | 0.97 ms | **0.95 ms** |
| 1 million | 100,000 | 16 | 512 KiB | **3.28 ms** | 9.48 ms |
| 1 million | 1 million | 19 | 4 MiB | **20.11 ms** | 95.19 ms |
| 10 million | 10,000 | 15 | 256 KiB | 7.39 ms | **2.10 ms** |
| 10 million | 100,000 | 17 | 1 MiB | **15.74 ms** | 18.75 ms |
| 10 million | 1 million | 19 | 4 MiB | **88.14 ms** | 185.93 ms |

Table sizes are rounded. The exact cost is (2ᵏ + 1) × `sizeof(size_t)`
bytes, including one end offset. On a 64-bit system with 8-byte entries,
`k = 24` costs 128 MiB plus 8 bytes. A larger table takes longer to fill
and may increase cache misses. Tune with your actual keys and queries.

## When another approach wins

- **Few queries or frequent changes.** Binary search needs no table. Use
  lower bound directly for insertion positions or the start of a time range.
- **Fixed spacing.** If keys follow a known arithmetic sequence, check
  divisibility and bounds directly. At a step of 1,024 this took 2.50 ns
  per query versus 22.96 ns for BucketSearch.
- **Distant clusters or outliers.** Check the largest difference between
  consecutive table entries. One extreme key put 999,999 of a million IDs
  in a single bucket. Binary search and a hash map both won in this case.

## Lookup benchmarks

These times isolate **lookup only** after each index was built. Each row
uses one million keys, `k = 16`, 50% hits and random queries. Misses fall
one unit from a sampled key inside the stored range. Lower is faster.

| Synthetic data | BucketSearch | Binary search | Hash map |
| --- | ---: | ---: | ---: |
| IDs with random gaps | **24.04 ns** | 94.03 ns | 31.61 ns |
| Even keys across the 64-bit range | **24.20 ns** | 94.71 ns | 33.29 ns |
| Random gaps shifted to timestamp scale | **24.53 ns** | 96.36 ns | 33.40 ns |
| Runs of 32 equal IDs | 13.22 ns | 95.97 ns | **6.76 ns** |
| Two widely separated clusters | 101.41 ns | 98.28 ns | **35.84 ns** |
| One extreme high value | 106.60 ns | 95.43 ns | **32.61 ns** |

In a separate comparison with 500,000 queries and misses spread across
the full key range, the random-gap case took 27.66 ns for BucketSearch,
33.28 ns for the hash map, 65.86 ns for interpolation, 94.94 ns for binary
search and 122.52 ns for C `bsearch`. A different query mix changes the result.

### What the tests covered

- **Correctness.** Both APIs matched the reference on 7,981,604 queries
  each. A linear scan checked 1,522,340 queries. `std::lower_bound` checked
  another 6,459,264, including one million queries from eight readers
  sharing an immutable table. The stress suite checked 2,785 configurations
  and 54,388,435 table boundaries.
- **Edge cases.** Tests covered empty arrays, duplicates, all 64 key widths,
  all 24 prefix sizes, unsorted input, short buffers, invalid offsets and
  repeated builds. GCC x64 and MSVC x86 and x64 passed. The MSVC x64
  AddressSanitizer run reported no errors.
- **Performance.** The extended suite used 73 configurations with 200,000
  queries per run. It varied array size, key distribution, query order,
  hit rates from 0% to 100% and random seeds. Fifty cases used misses next
  to stored keys. Another 23 spread misses across the numeric range.
  Each method checked its answers before timing.

Timings are medians of seven rounds on Windows x64, AMD Ryzen 7 9700X,
GCC 16.2 (`-std=c++11 -O3 -DNDEBUG`). The tests varied method order and
excluded sorting, input generation and storage allocation for the bucket
table. The batch test recorded elapsed time after 10,000, 100,000 and
one million queries in each run. Binary search used `std::lower_bound`.
The hash map stored the first index for each key in a `std::unordered_map`.
Results depend on hardware, compiler and workload.

## API and migration

- Supply nondecreasing keys and a separate writable table. For a runtime
  `k`, call `bucketsearch_u64_table_entries(k)` before allocating. Zero
  means the size is unsupported. Use heap storage for large tables.
  Both checked calls take capacity in **entries**.
- `bucketsearch_u64_build_checked` returns zero on success and leaves the
  table untouched on failure. Errors are `-1` for a missing pointer, `-2`
  for an unsupported prefix size, `-3` for a short table, `-4` for excessive
  length and `-5` for unsorted keys. Empty arrays may use a null key pointer.
- `bucketsearch_u64_find_checked` returns the first matching index or `-1`
  for a miss or detected error. Keep the keys, length, prefix size and table
  unchanged between lookups. Rebuild after any change and synchronize
  updates with readers.
- Building takes O(n + 2ᵏ) time. Lookup selects a bucket in constant time
  and runs a binary search within it. Worst-case lookup time is O(log n).
- When upgrading, include `bucketsearch.h`, remove `bucket_search_u64.c`
  from the build and **rebuild old tables**. Older tables used raw keys.
  The original `bucketsearch_u64_build` and `bucketsearch_u64_find`
  signatures remain available. Callers must ensure sufficient capacity
  because those functions have no capacity argument.

## License

[MIT License](LICENSE) © 2026 Matija Perovic. The full license is also in
[`bucketsearch.h`](include/bucketsearch/bucketsearch.h).
