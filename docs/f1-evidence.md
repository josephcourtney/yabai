# F1 recovery evidence and affected views

An AX observation preserves whether minimized and fullscreen were each returned as a typed Boolean. Ordinary admission keeps the previous optional defaults. Float recovery leaves the window alone when either value is unknown. An application that never exposes both values may remain automatically floated indefinitely. A positive minimized or fullscreen reading also excludes recovery.

The owner requires one exact Space at submission and independently checks the same singleton at result acceptance. This excludes sticky membership without a display fallback or a second sticky query. The result checks identity, intent, scope and management eligibility before modifying the window. F1's candidate and policy guards cover the usual management checks, including nonempty frame, role, normal level and mobility. Calling the general management predicate again after changing float state would reread Space membership during writes.

F1 passes the verified Space directly to the shared admission insertion path even if the original admission was a launch. A visible invalid view is updated before insertion. A visible dirty or invalid view gets a whole-view flush after mapping, a clean view gets a node flush, and a newly hidden view stays dirty. A failed mapping removes the inserted node and restores float intent with an insertion failure reason.

## Offline controls

The ASan/UBSan fixture in `tests/test_f1_evidence.py` exercises the production collector, owner candidate and result logic, scope helper and shared insertion path with synthetic AX attribute values and fake Space, membership, layer, insertion and flush operations. It checks each Boolean separately for unsupported, no value, null success, wrong type and true. Other cases cover clean, dirty, invalid, newly hidden, changed or missing Space, wrong owner, floating layout, an existing node and rejected mapping. Each accepted scope uses one membership read. The fake identity is a self AX reference used only as a retained token. No live desktop query, placement or daemon was needed.

`just test-float-policy` passed optimized and sanitized. With `PYTHONPATH=scripts` the F1 evidence, float qualification, K2 admission and disabled recovery, P0 layout effect, Zen reconciliation and registration Python suites passed 92 tests together. Live AX availability, race timing and physical frame outcomes remain unverified.
