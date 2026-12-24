# Fuzz targets

One [libFuzzer](https://llvm.org/docs/LibFuzzer.html) target for each place
where octets from outside enter the stack:

| Target | Input |
|---|---|
| `fuzz_tp1_frame` | TP1 frames, standard and extended |
| `fuzz_tpuart` | What a TP-UART2 chip sends over the UART |
| `fuzz_cemi` | cEMI frames |
| `fuzz_netip_codec` | KNXnet/IP packets, each decoder alone |
| `fuzz_netip_server` | A KNX IP device: datagrams and TCP streams to its discovery, Device Management and secure session servers |
| `fuzz_tunneling_server` | An interface's tunnelling server |
| `fuzz_device` | A whole commissioned product on the bus: group communication, transport layer, management, restarts |
| `fuzz_dpt` | Datapoint values |
| `fuzz_flash_log` | Flash contents found at start-up, then saves, erases and remounts |
| `fuzz_ets_import` | `.knxprod` files (host tools) |

## The corpus is part of the test suite

`fuzz/corpus/<target>` holds a small set of inputs that together reach what
fuzzing has reached so far. Every ordinary test build compiles the targets with
`replay_main.cpp` instead of libFuzzer and runs them over it, with any
compiler and under every sanitizer CI uses:

```bash
ctest --test-dir build -L fuzz-corpus --output-on-failure
```

Files named `found-…` are inputs that once failed. They stay.

## Fuzzing

Needs Clang with its compiler-rt; `tools/docker/Dockerfile.ci` has both.

```bash
cmake -S . -B build_fuzz -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DKNX_BUILD_FUZZERS=ON -DBUILD_TESTS=OFF \
    -DCMAKE_C_COMPILER=clang-19 -DCMAKE_CXX_COMPILER=clang++-19
cmake --build build_fuzz
scripts/ci/run_fuzzers.sh build_fuzz 60              # all, 60 s each
scripts/ci/run_fuzzers.sh build_fuzz 600 fuzz_device # one, longer
```

CI does this for a minute per target on every change and for 15 minutes per
target once a week. The library is built with AddressSanitizer and
UndefinedBehaviorSanitizer, so a target needs no assertion to find a memory
error. `FUZZ_CHECK` states what else must hold, such as that a decoded frame
encodes back to the same octets.

## When it finds something

The input is in `build_fuzz/fuzz-findings`, or in the `fuzz-findings` artefact
of the CI run.

1. Repeat it: `build_fuzz/<target> <file>`. Shorten it:
   `build_fuzz/<target> -minimize_crash=1 -runs=100000 <file>`.
2. If it can be reached from the bus or the network in a release, treat it as a
   vulnerability ([SECURITY.md](../SECURITY.md)) until the fix is out.
3. Fix the stack, and write a unit test that says what was wrong.
4. Add the input as `fuzz/corpus/<target>/found-<what>`.

## Adding a target

Write `fuzz/fuzz_<name>.cpp` with `LLVMFuzzerTestOneInput`, register it with
`knx_add_fuzz_target` in `CMakeLists.txt`, and commit a first corpus. A new
decoder of received or stored octets needs a target or a place in one. A target
must be deterministic and must not keep state between inputs;
`fuzz_support.hpp` has a platform with one thread and a clock the target moves.

To take what a long run found into the corpus, keep the smallest set that
reaches as much:

```bash
build_fuzz/<target> -set_cover_merge=1 -use_counters=0 \
    <new directory> fuzz/corpus/<target> build_fuzz/fuzz-corpus/<target>
```
