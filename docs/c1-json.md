# C1 B05 command numbers and JSON text

The December 1 decision ledger links [LCS 531e40bbd](https://github.com/LCS-Dev-Ergos/Yabai/commit/531e40bbd8bd583d68cb3b1e0a776758ca33f784) for numeric guards and [6fdd2e1c8](https://github.com/LCS-Dev-Ergos/Yabai/commit/6fdd2e1c8b0a084a43c11b4b444ca253ad11e75d) for label and scratchpad serialization. Local candidate commits `ce18fa617` and `8cefeb45d` already cover scalar and grid guards, persisted type checks and the label call sites. The December 12 ledger calls for further parser and error-path coverage. This pass preserves local property names, valid command syntax and signed relative deltas.

## Findings and corrections

- The integer conversions for `external_bar`, `--padding` and `--gap` accepted trailing text and lacked a checked conversion to `int`. The shared parser checks each signed decimal, the number of fields, separators and final terminator before publishing any output. The Space handlers require a recognized mode. An omitted external bar value still queries the setting. An explicitly malformed value now produces an error.
- The previous move, resize, ratio and rule opacity conversions checked finiteness but accepted underflow as zero. On Darwin, `1e-9999` yielded zero and ERANGE. Before the fix the `rel:1e-9999:3` case reached the synthetic move adapter and failed its argument assertion. Each conversion now checks its own range error with the same finite conversion used for scalar tokens. The test expects no mutation for malformed values.
- The local geometry follow-up `611c9b7a` checks relative padding and gap addition and widens padding sums. Those calculations are separate from validating each input field. Command failures account for either an unmanaged Space or an out-of-range result.
- Window role and subrole now use the same escape helper as labels. The helper validates UTF-8 scalar boundaries and preserves valid non-ASCII bytes. It emits the prior short escapes and lowercase six-byte escapes for other low controls, with checked size arithmetic and no formatting write past the four hex digits. A malformed byte sequence or insufficient scratch capacity marks the whole owner reply unavailable. The next command resets that status. Unchanged strings still use their original storage.

## Offline checks

`tests/test_c1_json.py` compiles the native command paths with ASan and UBSan. The fixture replaces Space and window operations with in-memory adapters and uses the real command parser, rule parser and reply formatter. Python decodes the production display, Space, window, rule and signal output as UTF-8 JSON and compares the fields with every nonzero low control, quotes, slash, backslash and multibyte characters. NUL terminates an IPC token.

The corpus checks all 65,025 nonzero two-byte combinations and 8,192 deterministic samples up to 32 bytes against a lossless Core Foundation decode and re-encode. Checking creation alone was insufficient because Core Foundation accepted some malformed input with substitution. Exact-size heap strings cover truncated multibyte reads. Scratch controls cover an exact fit, one byte short, recovery on the next command and worst-case expansion of a 1 MiB input.

The fixture covers parser boundaries and serialization. It does not qualify the general temporary allocator, all CF string conversions, nonfinite OS frame observations, persistence fuzzing or live service behavior. Finite conversion alone does not establish useful geometry for an extreme but representable value.
