# Hardware Stack State Reads

With `SOFTFPU=2`, nonzero `FLOAT80` and `STACK=1`, consecutive selected
inline x87 instructions retain the status word in LBT SCR2 and the control
word in SCR3. SCR0/SCR1 remain reserved for return prediction. Entry loads
both adjacent words together. Control/environment changes, state observers,
MMX, other instructions and translated-block exits end the cached run; a
helper epilogue reloads the copy because helpers can change the words and
scratch registers.

The cache never delays an architectural write. A changed status word is
written to `env` immediately, and unchanged words are not stored again.
Exact operations with no sticky hardware flags or pending D skip the merge.
This keeps the existing fault and signal recovery state authoritative without
adding dirty-state metadata. x87 values and TOP retain their existing hardware
register mapping. Push/pop still store the affected valid/empty tag byte;
FFREE likewise writes just its selected byte instead of reading and rewriting
all eight tags.

The existing unmasked-D decision is preserved. D describes a denormal input,
not stack depth; invalid operations, divide by zero, overflow, underflow and
precision are distinct exceptions. This optimization is not a claim that all
unmasked exceptions, stack faults, signals or save/restore paths implement full
x87 architectural behavior.

`test-x87-state-cache-{x86_64,i386}` covers consecutive arithmetic, each of the
six sticky exception flags, comparisons, rounding-control changes, helper
returns and FFREE/FFREEP at wrapped TOP indices. `LATX_TEST_FLOAT80=0xffff`
selects the experimental hardware matrix when using a compatible model;
without that override the runner uses helpers with STACK=0 and FAST=0.
