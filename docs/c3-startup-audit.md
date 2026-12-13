# C3 startup management audit

Reviewed at `f085db2b685b73fcc00efefc113eaffc941998d7`. The review below describes that revision. Regression controls use synthetic config data and fake desktop adapters. No config was executed and no real daemon, service, display or window was exercised.

## Decision and original sources

[R04](upstream-integration-decisions-2026-12-01.md) and [C3](../PLAN.md) call for verifying disabled startup management without transient tiling and porting only missing behavior. The [manual](../doc/yabai.asciidoc) promises early detection of a literal command. Computed and conditional settings may take effect later.

- Inspected the local Git object for [performave 817edb0](https://github.com/performave/yabai-plus/commit/817edb0ce7dd52ce8788c5f3fb479d163aaf9f10). It added a line scanner, applied the result after manager initialization and before importing windows, and separately allowed explicit tiling to bypass global management and floating gates. Local `f243a9904b89f6a7dbae812aadef781f59167127` already introduced early management bootstrap. The local [toggle](../src/message.c) keeps an explicit managed override through rebuilds. Copying the upstream active-Space helper would lose those local semantics.
- Read the original [Christian-SC26 82a3bd199 patch](https://github.com/Christian-SC26/yabai/commit/82a3bd199b54861765dc37f8e7e7b74ae02728c8.patch). Its R04 hunk queries existing windows after launch enumeration for inactive-Space restoration. It does not change the startup setting. Local [application_admit](../src/event_loop.c) uses prepared or fallback enumeration. [K2](k2-disabled.md) tracks unresolved startup inventory. A newly launched app restoring only background windows is a separate coverage question. Do not add an unconditional second synchronous scan to fix startup policy.

## Where a transient tile becomes possible

1. [main](../src/yabai.c) initializes management on, applies the optional early result, creates Spaces and imports existing windows. It activates the event owner before forking the configuration shell. [space_manager_begin](../src/space_manager.c) starts with floating views. Ordinary initial enumeration registers windows without calling the refresh placement branch.
2. [Registration](../src/window_manager.c) records the global exclusion for eligible visible ordinary windows when management is off. The management predicate independently blocks ordinary placement when off. The float recovery pump also requires management on. These gates protect an unambiguous literal off even when the shell requests BSP first.
3. [Layout commands](../src/message.c) can switch a view to BSP or stack, which immediately validates its windows. With management on, a visible eligible, movable, standard, nonempty ordinary window with confirmed membership can enter the tree and managed map. The visible dirty root then flushes. A later management-off command untile operation does not establish that no resize occurred.

The previous [bootstrap scanner](../src/misc/helpers.h) searched for the tokens `config manage on|off` anywhere in each line and retained the last match. It did not check which command produced those tokens. For example, consider this **synthetic input only**.

```sh
yabai -m config layout bsp
yabai -m config manage off
echo config manage on
```

The previous scanner ended on. The shell's last line prints text. The layout command can therefore tile ordinary existing windows before the real off command. A final-state query can miss this failure. Conversely, `echo config manage off` alone can suppress expected startup placement. A trailing semicolon attached to `off` also prevents recognition, and a 4096-byte read buffer can split one physical line into multiple independent scans. These are source-derived predictions.

## Implemented change and compatibility

The bootstrap location and default are unchanged. [The scanner](../src/misc/helpers.h) now recognizes a complete standalone invocation of `yabai -m config manage on|off`. An absolute or relative literal executable path ending in `/yabai` can use ASCII letters, digits and `/._+-`. Horizontal whitespace, a final semicolon, a token-boundary comment, CRLF and a final line without newline are accepted. The last recognized setting wins. Lines with embedded NUL or more than 4095 bytes before the newline are skipped in full. A read error does not publish partial results.

This intentionally stops treating unrelated commands, wrappers, quoted words, expansions, pipelines, extra arguments and compound command lines as early settings. A config using such forms can still change management when the asynchronous shell runs and could permit a temporary tile. Recognition is line-local. A standalone-looking line inside a multiline function, conditional, quote or here-document may still be mistaken for a direct invocation. General shell evaluation is outside this fix. Existing path lookup and file I/O behavior remain, including no deadline on stalled filesystem reads.

## Offline evidence

[Python controls](../tests/test_c3_startup.py) check bootstrap ordering and pass temporary input files to the production scanner. [The native fixture](../tests/native/c3_startup.m) calls registration, layout validation, insertion, management toggle and rebuild code directly with fake inventory, display geometry, membership, AX observer, layer and frame adapters. It records actual calls to the tree insertion and managed mapping functions and intercepts layer and frame requests before desktop effects.

For BSP and stack, both command orders and a delayed admission had zero ordinary placements, mapping calls, layer changes or frame requests, including after rebuild. Matched on and explicit managed-flag controls inserted and wrote once per layout pass. Forcing the wrong initial setting led to one frame request and then an empty tree after off, demonstrating the final-state blind spot. This tests the override flag, without exercising the CLI toggle or rule parser.

The startup suite passed 38 tests. Together with K2 admission, K2 disabled recovery and F1 evidence the run passed 61 tests. The native startup replay uses ASan and UBSan. Test inputs never enter a shell.

Live acceptance remains open under the [isolated-session guidance](operator-session-2026-12-13.md) and [hybrid qualification](pr2-5-qualification.md). Require observation from before launch through config completion and settling, with continuous frame-write evidence and independent geometry. Do not run a global toggle on an ordinary desktop.
