# NexusReservations bulk owner lookup benchmark

Measured on 2026-12-06 against the linear scan from `27e1663`. All four modes ran in the same standalone executable built from the same source. The three indexed modes share a preallocated hash index. They differ in how they compare IDs and generations within each bucket.

## Results

Median latency in microseconds per `BeginTick` call. Percentages report latency reduction versus the linear scan using `100 × (linear − candidate) / linear`. Positive values are faster.

| Active slots | Invalidated owners | Linear scan (µs) | Indexed scalar (µs) | AVX2 (µs) | AVX-512 (µs) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2,048 | 8 | 5.60 | 16.70 (-198.21%) | 16.60 (-196.43%) | 7.50 (-33.93%) |
| 2,048 | 32 | 14.70 | 11.30 (+23.13%) | 12.00 (+18.37%) | 10.40 (+29.25%) |
| 2,048 | 128 | 50.70 | 9.80 (+80.67%) | 11.60 (+77.12%) | 9.40 (+81.46%) |
| 2,048 | 1,024 | 330.30 | 13.30 (+95.97%) | 17.00 (+94.85%) | 12.60 (+96.19%) |
| 8,192 | 4,096 | 5173.50 | 137.00 (+97.35%) | 103.30 (+98.00%) | 64.50 (+98.75%) |

| Active slots | Invalidated owners | Linear P95 (µs) | Indexed scalar P95 (µs) | AVX2 P95 (µs) | AVX-512 P95 (µs) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2,048 | 8 | 11.20 | 22.30 | 21.80 | 13.50 |
| 2,048 | 32 | 26.20 | 27.50 | 18.20 | 11.80 |
| 2,048 | 128 | 94.70 | 25.30 | 20.10 | 16.00 |
| 2,048 | 1,024 | 555.50 | 36.70 | 32.50 | 22.00 |
| 8,192 | 4,096 | 5802.40 | 178.90 | 153.60 | 105.90 |

- The 1,024-owner case fell from **330.30 µs** to **12.60 µs** with AVX-512. Indexed scalar already reduced it to **13.30 µs**.
- For 4,096 owners, AVX-512 took **64.50 µs**, compared with **137.00 µs** for indexed scalar and **103.30 µs** for AVX2.
- The scan won for eight owners. Automatic mode uses it for lists under 32 entries, tables under 32 slots, empty lists, and lists larger than the provisioned stable slot count. Otherwise it selects AVX-512, AVX2, or indexed scalar according to CPU and OS support.
- Provisioned index scratch costs an additional **53,248 bytes** for 2,048 slots or **212,992 bytes** for 8,192 slots. No indexed backend allocates during invalidation or audit.

## Method

- AMD Ryzen 9 9950X3D, Windows 11 build 26300. Clang 23.1.3, C++20, `-O3 -DNDEBUG`, warnings as errors, and lld. Threads were scheduled by the OS.
- Seven trials rotated the order of the four modes. Each process warmed up each case and measured 31 samples. Table values are medians of the process medians and process P95 values.
- Each timed tick starts with one lease per resource and invalidates exactly the listed owners. Timing includes owner validation, index construction, slot removal, and expiry maintenance. Provisioning and claiming occur outside the timed interval. Each sample checks that the exact expected number of leases was invalidated and no lease expired during the sample.
- All nine Unreal reservation tests passed. The owner parity test checks exact IDs and generations, duplicate owners, small lists, oversized fallback, and complementary audit behavior. The standalone allocation probe measured zero allocations in bulk invalidation and audit for all supported indexed modes.

[Raw CSV with 140 workload rows](Benchmarks/NexusReservationsOwnerLookup-2026-12-06.csv)

## Reproduce

Use the standalone build flags and runtime source discovery from the [reservation benchmark guide](NexusReservations-Benchmark.md#build-and-run-when-authorized). Substitute `Tests/Standalone/ReservationOwnerLookupBenchmark.cpp` for the harness sources. Run the resulting executable separately with `linear`, `indexed_scalar`, `avx2`, and `avx512`. Explicit SIMD modes require CPU and OS support. Rotate the order between runs and retain each CSV.
