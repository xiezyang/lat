# LAT Meson tests

LAT tests are registered with Meson and are configured only when
`--enable-tests` is passed to `configure`.

See [CI validation tiers](../docs/devel/ci-validation.md) for PR coverage,
daily full matrices and the pre-release validation entry point.

## Choose a test suite

- `lat-pr-fast`: deterministic, self-contained regression tests that need no
  network access, elevated privileges, namespaces, or other special host
  setup. These tests must be fast enough to run on every pull request.
- `latx-integration`: tests that depend on kernel features, namespaces,
  external programs, special host setup, or substantially longer execution
  time. These tests are not part of the fast pull-request gate.

Do not add a test-specific GitHub Actions step or target. Register the test in
the appropriate suite; the workflow selects the suite automatically.

## Register a test

Put ordinary unit tests in `tests/unit/meson.build`. Register LATX integration
tests in the closest matching domain below
`tests/integration/registrations/`; adding a test to an existing domain must
not modify `tests/integration/meson.build`. Add a root `subdir()` entry only
when introducing a genuinely new test domain. Keep architecture and feature
conditions in the domain registration file, and do not make tests depend on
registration or execution order.

Each LATX integration registration file appends dictionaries containing
`name`, `runner`, and `args` to `latx_integration_tests`. Specify `timeout`
only when the test needs a value other than 30 seconds. Runner and source paths
are relative to the registration file:

```meson
latx_integration_tests += [{
  'name': 'test-example',
  'runner': find_program('../../test-example.sh'),
  'args': [
    emulators['latx-x86_64'],
    files('../../example.S'),
  ],
  'timeout': 120,
}]
```

The central registrar supplies `protocol: 'exitcode'`,
`suite: 'latx-integration'`, and the default timeout. Do not add
`executable()`, `custom_target()`, `generator()`, or `run_command()` merely to
register a script-driven integration test, because normal product builds must
not build test-only fixtures.

A test that must use target-specific build objects may instead be registered
in the top-level `meson.build`, guarded by `get_option('tests').enabled()`.

For example:

```meson
test_program = executable(
  'test-example',
  files('test-example.c'),
  dependencies: glib,
)

test(
  'example',
  test_program,
  suite: 'lat-pr-fast',
  timeout: 30,
)
```

Use `suite: 'latx-integration'` instead when the test needs special host
facilities.

If the test includes QEMU headers that refer to generated QAPI headers, add
`genh` to the executable sources so Meson records the generator dependency:

```meson
test_program = executable(
  'test-example',
  files('test-example.c') + genh,
)
```

If those headers also include TCG trace helpers, add `tcg_trace_genh` as well.
Tests that include generated Linux-user syscall headers must also add the
target's `syscall_nr_generated` sources.

## Run the suites

Configure the build with `--enable-tests` and reuse the same Meson executable
for both configuration and test execution.  For example, configure with
`--meson=meson`, then run:

```sh
meson test \
  -C build64-tests \
  --suite lat-pr-fast \
  --print-errorlogs
```

Meson build data is version-specific.  Do not configure with a system Meson
and then run tests with the bundled `meson/meson.py`, or vice versa.

To run the integration suite, replace `lat-pr-fast` with
`latx-integration`.

`test-kzt-dlsym` checks raw Guest handles and registered wrapper handles with
KZT off, Guest TLS off, and Guest TLS on. It requires a matching x86-64 Guest
runtime (`LATX_X86_64_SYSROOT`) and compiler (`LATX_X86_64_CC`). A native X11
probe provides an execution sentinel; the test does not need an X server.
Alternatively, set `LATX_DLSYM_GUEST_ARTIFACT_DIR` to verified prebuilt fixtures.
Build them from the tested checkout on an x86-64 Linux host:

```sh
mkdir dlsym-fixtures
cd dlsym-fixtures
cc -O2 /path/to/checkout/tests/integration/kzt-dlsym-guest.c \
    -ldl -pthread -o guest
cc -shared -fPIC -O2 /path/to/checkout/tests/integration/kzt-dlsym-plugin.c \
    -o plugin.so
cc -shared -fPIC -O2 /path/to/checkout/tests/integration/kzt-dlsym-plugin.c \
    -Wl,-soname,libX11.so.6 -o libX11.so.6
sha256sum guest plugin.so libX11.so.6 > artifacts.sha256
(cd /path/to/checkout/tests/integration && \
    sha256sum kzt-dlsym-guest.c kzt-dlsym-plugin.c) > sources.sha256
```

The runner verifies both source and binary hashes before using these fixtures.

`test-kzt-seccomp-attach-*` exercises native-thread attachment after TSYNC or
private filter installation, repeated TSYNC and native-thread exit, divergent
policies, and fork with a live attached thread. It uses a native X11 probe and
does not require an X server. Set `LATX_X86_64_SYSROOT` and `LATX_X86_64_CC` as
above, or supply `LATX_SECCOMP_ATTACH_GUEST_ARTIFACT_DIR` with `guest`, a Guest
`libX11.so.6`, and matching `sources.sha256` / `artifacts.sha256` manifests.
Build `guest` from `kzt-seccomp-attach-guest.c` with `-ldl -pthread` and link it
against the dummy `libX11.so.6` built from `x11-async-bridge-dummy.c`. Both source
basenames must appear in `sources.sha256`. `LATX_X11_INCLUDE` can select X11
headers when they are outside `/usr/include`.

The `test-async-sigill-x86_64` and `test-async-sigill-i386` integration tests
build `tests/integration/async-sigill.S` with Clang/LLD. Alternatively, compile
that source from the tested checkout on an x86 Linux host with
`gcc -nostdlib -static -no-pie` (add `-m32` for i386), name the executables
`async-sigill-x86_64` and `async-sigill-i386`, and set
`LATX_SIGILL_GUEST_DIR` to their directory when running the tests.

The `test-futex-private-leader-exit-i386` integration test waits for the
process leader to exit, then exercises private WAIT and WAIT_BITSET through
both futex syscall ABIs. An unaligned guest CMPXCHG8B triggers the production
page-relocation path; a host preload shim briefly delays restoration of that
tagged page to expose the real kernel EFAULT. Every case must observe the
translator's EAGAIN recovery before the test can pass. This requires a dynamic
translator, a host C compiler, and Clang/LLD for the guest. Alternatively,
compile the same source on an x86 Linux host and supply the resulting fixture:

```sh
gcc -m32 -nostdlib -static -no-pie -O2 -ffreestanding -fno-builtin \
  -fno-pie -fno-stack-protector -Wl,--build-id=none \
  tests/integration/futex-private-leader-exit-i386.c \
  -o futex-private-leader-exit-i386
LATX_FUTEX_LEADER_FIXTURE=/absolute/path/to/futex-private-leader-exit-i386 \
  meson test -C build64-tests --suite latx-integration \
  test-futex-private-leader-exit-i386 --print-errorlogs
```

The `test-x87-signal-mode` integration test builds five static x86-64 guests
with Clang/LLD only when explicitly run. On a target without that compiler,
build the same source on an x86-64 Linux host:

```sh
mkdir -p x87-guests
for case_id in 0 1 2 3 4; do
  gcc -nostdlib -static -no-pie -DCASE=$case_id \
    tests/integration/x87-signal-mode.S \
    -o x87-guests/x87-signal-mode-$case_id
done
```

Copy `x87-guests` to the LoongArch target, then run:

```sh
LATX_X87_SIGNAL_GUEST_DIR=/absolute/path/to/x87-guests \
  meson test -C build64-tests --suite latx-integration \
  test-x87-signal-mode --print-errorlogs
```

The cases cover full x87 stacks of negative NaNs and infinities, a second
signal after an x87 write, MMX restoration, and x87 handler initialization
and rounding restoration. Each runs in hard-float and softfpu=1/2, with
both TB and TU translation. Compile the fixtures from the same checkout
being tested; a supplied directory with a missing executable is a failure.

The `test-signal-return-bridge` integration test covers RET, POP/JMP and
stack-memory JMP signal returns with nested handlers and distinct restorers.
Its CALL probe checks that JRRA stack actually ran. On a build without that
optimization, the signal-return controls still run, but the test reports
`SKIP` (77), not a bridge regression pass. Use an O2/O3 build with LSFPU for
the bridge regression.

If the target has no Clang/LLD, compile the guests from the same checkout on
an x86-64 Linux host:

```sh
mkdir -p signal-return-guests
gcc -nostdlib -static -no-pie -DPROBE_JRRA=1 \
  tests/integration/signal-return-bridge.S \
  -o signal-return-guests/signal-return-bridge-probe
for style in 0 1 2; do
  gcc -nostdlib -static -no-pie -DRETURN_STYLE=$style \
    tests/integration/signal-return-bridge.S \
    -o signal-return-guests/signal-return-bridge-$style
done
```

Copy that directory to the LoongArch target and run:

```sh
LATX_SIGNAL_RETURN_GUEST_DIR=/absolute/path/to/signal-return-guests \
  meson test -C build64-tests --suite latx-integration \
  test-signal-return-bridge --print-errorlogs
```

Before submitting a new test target, verify both of these:

1. A normal product build without `--enable-tests` does not build the test.
2. A build configured with `--enable-tests` builds and runs the selected suite.

## RCU fork queue regression

`test-rcu-fork-queue` runs on POSIX hosts with `--enable-tests`, including
non-KZT and non-LATX configurations. It covers empty forks, callbacks that
queue another callback, and forks with concurrently published callbacks still
queued. A blocking callback pauses the consumer outside the grace-period lock,
so the ordinary atfork lock path can proceed. The blocker itself has already
been dequeued and is outside the queue-preservation contract.

LATX/KZT configurations also register `test-rcu-fork-queue-held-reader`, which
holds a reader across fork and covers lazy and deferred child startup. This
scenario depends on KZT's atfork path not waiting for the parent's grace period.
Both cases check each callback marked published after `call_rcu1()` returns:
after the child drains, every published callback in its snapshot must have run
exactly once. A publisher remains active during the forks, and the parent still
checks all 512 callbacks. Child drains run one at a time and the test is
scheduled before other suite entries because QEMU user-mode can strand a
post-fork worker startup when several emulated threaded-fork workloads compete;
this scheduling does not relax the per-callback assertions.

Run the common case explicitly (the binary is not part of the default build):

```sh
meson test -C build64-tests test-rcu-fork-queue --print-errorlogs
```

With LATX/KZT enabled, also run:

```sh
meson test -C build64-tests test-rcu-fork-queue-held-reader --print-errorlogs
```

## SMC shared-backing fallback regression

`test-latx-smc-fallback` exercises the production shared-shadow allocator,
`page_unprotect()`, SMC profiling, TB invalidation/unwind, store interpreter and
signal dispatch branch with real Linux mappings. Page metadata, the TB index
and CPU state are modelled. It injects
`memfd_create`, `ftruncate` and shadow `mmap` failures while a disjoint TB remains,
then checks that the current store completes by retrying after whole-host-page
invalidation. It also checks current-TB exit, guest-page boundaries, and both
orders of partial shared-backing success across host pages, in debug and NDEBUG
configurations. Modes 2/3/6/7 and counts 253/254/255 cover the store-helper
retranslation threshold. Assertions require guest-state restoration and the
next single-instruction TB, as well as the signal-handler exit; returning 2
without unwinding cannot pass. AOT-enabled builds check the SMC page-state
marking on both host pages without claiming AOT artifact execution.
The metadata geometry includes equal host/guest page sizes and,
on larger-page hosts, multiple guest pages per host page. This seam is separate
from full guest execution and real-application acceptance.

```sh
meson test -C build64-tests test-latx-smc-shmm test-latx-smc-fallback --print-errorlogs
```

### Cairo and FreeType callback preparation errors

`test-kzt-callback-result-*` requires LoongArch, a debug-symbol emulator build, GDB, native Cairo/FreeType, and
`LATX_CAIRO_CALLBACK_ARTIFACT_DIR`. The fixture directory contains `guest` and
`freetype-guest`, built from the corresponding `kzt-*-callback-result-guest.c`
files, `sources.sha256`, and `artifacts.sha256`. It also contains `guest-lib/`
with matching Guest Cairo/FreeType and their dependencies, including the font
preflight libraries (FreeType, Fontconfig and Xft). Provide the matching runtime
through `LATX_X86_64_SYSROOT`, or `runtime/` inside the fixture directory.

Build the Guest programs with `-O2 -Wall -Wextra -Werror`, linking respectively
`-l:libcairo.so.2` and `-l:libfreetype.so.6`. `sources.sha256` lists both source
basenames; `artifacts.sha256` lists every binary/runtime file relative to the
fixture directory. The runner compiles the native thread probe on demand.
GDB verifies actual wrapper/callback entry and injects one attach or refresh
failure without product fault-injection hooks. Normal zero returns, Guest errors,
nested callbacks, and TLS-disabled existing contexts are checked separately.

## Experimental 6600 indirect-jump HASH

`test-6600-hash-{i386,x86_64}` alternates 10,000 times through two indirect
jump targets with independently verified, identical mode-1 cache indices.
The shared index exceeds 4095, guarding against a 12-bit truncation.
Both targets must run on every iteration; the final sum detects stale hits
and incorrect collision handling. The test needs NASM, LLD, nm and Python 3.
It explicitly disables software floating point and its fast paths and uses
no floating-point or vector instructions.

The default run keeps `LATX_HASH=0`, so ordinary LoongArch hosts can run it.
On a host implementing the experimental HASH instruction, set
`LATX_TEST_6600_HASH=1` to run with HASH disabled and enabled. An emulator wrapper may be used
as the first argument to `test-6600-hash.sh`; for experimental QEMU use
`-cpu la464,bt-6600=on`. This QEMU property also changes LSX semantics and
must be tested separately from HASH-only real-hardware support.

`test-latx-6600-hash` in `lat-pr-fast` compiles the actual software index,
lookup emitter and signal-unlink functions with small mocks. It checks
32/64-bit indices, all 65,536 cache slots, identical enabled/disabled lookup
addresses, instruction encoding, fast-cache entry scaling,
and the emitted hit-instruction position for standard, fast and masked
fast-cache builds. It also checks option parsing and that HASH preserves the
selected AOT mode.

## Experimental LSX automatic upper-half clearing

`test-latx-lsx-auto-clear` in `lat-pr-fast` compiles the actual clear emitters
and option handler with a small vector-state model. It checks cancellation
after an already-zeroed write, LSX and LASX emission for deferred clears and
VZEROUPPER, unmapped temporaries, and option validation. It also checks that
the VPAES round preserves the decision across x87 state restoration, and that
VPBLENDD still requests a clear when its selected source aliases the result
and the register write is skipped.

`test-lsx-auto-clear-{x86_64,i386}` uses the common AVX regression runner
for JIT and cold/hot AOT with a verified load marker. It checks all 256 bits
after LSX and LASX-based XMM operations, legacy SSE writes and VZEROUPPER.
It also checks VEX moves that skip the physical write when registers alias.
It explicitly disables software floating point and its fast paths.
The runtime fixture is skipped unless `LATX_LSX_AUTO_CLEAR=1`; it requires
hardware with automatic upper-half clearing or a matching experimental
emulator wrapper. No hardware model is automatically enabled by the LATX option.


## LASX-to-LSX narrowing

`test-lsx-narrow-{x86_64,i386}` checks fixed AVX instruction cases in JIT and
cold/hot AOT using the common runner and verified cache-load markers.
It hashes every bit of each 256-bit result, including XMM operations' zeroed
YMM upper halves. Reference hashes were obtained independently from native
32-bit and 64-bit x86 execution; assembling `lsx-narrow.asm` with `-DRECORD=1`
prints the ten little-endian 32-bit reference hashes. Exit codes 1 through 10
identify the failing instruction group.

Coverage includes source/destination aliases, memory operands, all 32 floating
comparison predicates, scalar merges, conversions, duplicate/broadcast,
integer comparisons, FMA operand orders, gather, legacy SSE preservation and
full-width copies. Reciprocal approximation tests use infinity, whose exact
zero result allows checking the merge without requiring identical approximation
bits across host instruction sets. Software floating point and its fast paths
are explicitly disabled. Run with `LATX_LSX_AUTO_CLEAR=1` only on matching
hardware or through a matching experimental emulator.

`test-latx-lsx-auto-clear` also compiles the actual VADDPD translator to verify
that XMM arithmetic emits LSX and skips a separate clear only when enabled;
YMM arithmetic stays LASX and does not request any upper-half clearing.

For bounded model runs, assemble with -DCASE_GROUP=N (1 through 10) to run
one instruction group. Group 10 retains VMPSADBW and has a pre-existing timeout
in the experimental model; the other groups cover the narrowed paths.

## Experimental x86addi flag instructions

`test-x86addi-x86_64` and `test-x86addi-i386` require the 6600 signed-byte
ADD flag instructions. Set `LATX_TEST_X86ADDI=1` on a supporting runtime.
`LATX_TEST_LA_RUNNER` can supply an outer LoongArch QEMU command, including
its CPU model and sysroot arguments. The tests explicitly disable softfpu
and softfpu_fast, and check both ADD results and all six arithmetic flags.
Without the opt-in setting they skip to avoid executing unsupported opcodes.

Bits `0x10000` and `0x20000` of `LATX_FLOAT80` enable `x86addi.w` and
`x86addi.d`, respectively. Set `LATX_FLOAT80=0x30000` or
`-latx-float80 0x30000` to enable both. Neither bit enables x87 operations
and both are clear by default. For each width the matching bit controls ADD
flag instruction selection and omission of the immediate-register load.
The bits do not change the AOT enablement setting. Existing AOT machine code is not
rewritten by translation switches; use caches generated with the intended
instruction support. The x86addi integration tests cover the default, neither
bit, either bit alone, both bits, and command-line overrides.

`test-shared-mmap-optin-i386` checks that the previously disabled misaligned
`MAP_SHARED` shadow path is enabled only by `LATX_I386_SHARED_MMAP_SHADOW=1`
(or `-latx-i386-shared-mmap-shadow 1`). Its default remains zero. The option is
absent from x86_64, whose existing mapping policy is unchanged. Both guest
fixtures cover fresh fragment metadata, descriptor zero, shadow code fetch and
fork sharing. The x86_64 misaligned cases reserve the guest VMA first, matching
a separate existing fresh-VMA limitation; they do not claim support for fresh,
unreserved x86_64 misaligned mappings.

The runner uses Clang/LLD, or `LATX_SHARED_MMAP_OPTIN_FIXTURE_DIR` containing
`shared-mmap-optin-i386`, `shared-mmap-optin-x86_64`, and `source.sha256` with
the hash of `tests/integration/shared-mmap-optin.c`. On an x86 Linux host, build
with `gcc -m32` or `gcc -m64`, plus `-O2 -fomit-frame-pointer -fno-pie
-fno-stack-protector -ffreestanding -fno-builtin -nostdlib -static -no-pie`.

The shared-mapping fixture also uses i386 `mmap2` to cover a starting offset
of 4 GiB, page-by-page offset advancement across 4 GiB, and updating an
existing shadow at a large offset. The low file contents must remain intact.
On i386, read-only and invalid descriptors must return `EACCES` and `EBADF`;
the old guest mapping remains usable and a later mapping at the same address
must succeed. The new checked error path is restricted to the i386 opt-in
entry; it does not change the x86_64 mapping policy or legacy error paths.

`test-i386-shared-mmap-failure` exercises the production checked mapping
function with native Linux mappings and modeled guest metadata. In debug and
`NDEBUG` builds it injects failure at each of eight backing allocations and
a protection failure after the first host VMA has changed. It verifies that
staged mappings are released, old contents and ordinary/SMC permissions are
restored, and a subsequent attempt can reuse the address. This is a failure
injection test of the mapping function, not a multithreaded guest stress test.
