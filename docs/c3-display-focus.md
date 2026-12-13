# C3 M07 display focus

This follows [the Space precedence change](c3-focus.md) in f26dcd57.
The applicable reference is performave/yabai-plus
[0910c6097f50f26cb605eeb3c18ee857a707a30a](https://github.com/performave/yabai-plus/commit/0910c6097f50f26cb605eeb3c18ee857a707a30a).
The prior display path raised the first registered window even if it was a
sticky overlay. That can activate a different Space belonging to the overlay's
application.

The display path now retains WindowServer rank and filters against owner
eligibility, application visibility, minimized and sticky flags, live window
identity and exact observed membership. A tracked eligible floating window
on a single destination Space remains eligible. The direction and rank policy
for other window commands is unchanged. The display and visible Space must
agree before the inventory and the Space must remain visible before acting.

An incomplete inventory or exhausted budget fails without a raise or warp.
A missing membership observation can be bypassed for a later positively
observed target. It cannot justify treating the destination as empty. The
owner stops after 64 synchronous membership probes per request, so an
eligible window below that many unresolved or excluded candidates may be
unreachable. Debug output distinguishes the budget and observation failures.
A disappearing display UUID is safe to skip.

With no eligible target and a complete observation, the existing cursor and
menu-bar path still avoids a desktop click. Success requires the menu-bar
display, active Space and visible Space to agree. A window raise still reports
submission and requires asynchronous confirmation. No new Finder activation,
AX-only policy, focus timer or same-display fallback was introduced.

## Verification

The portable ASan and UBSan fixture compiles the production display functions
with simulated inventory, membership, cursor and activation adapters. It
checks rank, single and multiple membership, sticky, hidden, minimized,
ineligible, removed and untracked entries, wrong and changing destinations,
Mission Control, failed observations, probe exhaustion, menu-bar disagreement,
empty fallback and UUID loss. The targeted run of test_c3_display_focus.py,
test_qualify_interactive.py and test_c3_mission_control.py passed 40 tests.
A separate combined run passed the display adapter and exposed an in-progress
S04 gesture settlement assertion in test_c3_focus.py. S04 is tracked by its
owner separately.

No real desktop or daemon operations ran. Q3 remains open for Arc PiP,
actual key and menu-bar focus, windowless displays, reconnect races, and
SA and gesture settlement on the exact candidate. This is development
evidence only.
