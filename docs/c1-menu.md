# C1 menu notification lifetime and ordering

B07 comes from [Christian-SC26 82a3bd199](https://github.com/Christian-SC26/yabai/commit/82a3bd199b54861765dc37f8e7e7b74ae02728c8). The relevant change tracks open menus per app and clears only that contribution on termination. Its callback reads a mutable application context and sends a PID. Local ownership already retains the observer during transit, verifies process serial number before termination, and gates mouse motion on the aggregate without overwriting the user's focus-follows-mouse setting. Those protections remain in place.

## Reproduced failures and correction

The original local implementation passed the delayed-callback and termination control. Two new native cases failed before the fix.

- Menu notifications are optional. A successful open registration and unsupported close registration still admitted the app. One open then suppressed focus-follows-mouse for the remaining app lifetime. The owner now requires both registration bits and an attached observer before counting either event. An app without paired support remains admitted and cannot participate in menu suppression.
- A close callback returning an invalid-element error from the PID lookup silently lost the close. Both callbacks now enqueue only the retained observer. The owner matches that exact object in the live application table and releases it even on rejection. This costs one local application scan per menu event. No menu element access, application pointer in callback context or remote owner lookup is required.

The owner still counts nested opens, ignores unmatched closes at zero and clears the terminating app's outstanding count before removal. A retained observer prevents address reuse while an old event is queued. No timeout or inferred close has been added. An extra open indistinguishable from a nested menu, a lost close despite successful registration, or genuinely reversed notifications from AX can still leave suppression active until termination. An unmatched close between nested menus cannot be disambiguated by this count alone.

## Offline evidence

Run `python -m pytest -q tests/test_c1_menu.py tests/test_p0_observer_lifecycle.py tests/test_k2_admission.py` on macOS. The focused run passed 14 tests including five native cases. The ASan/UBSan fixture uses local CF objects, the production FIFO, hashtable, AX callback, registration loop, disposal, termination through detachment and menu handlers. AX calls, detachment and signal emission are substitutes. It stops before unrelated window and Space cleanup.

The controls cover a missing close subscription, an invalid closing element, already-registered status, detached observers, two applications with nested menus, excess closes, termination with menus open, callbacks drained after disposal and same-PID replacement, stale termination and retain balance. No real subscriptions, menus, mouse events or desktop operations were exercised. Native AX event ordering, actual pointer motion and behavior under app-specific notification loss remain pending live qualification.
