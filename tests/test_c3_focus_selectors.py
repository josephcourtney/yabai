"""Exercise the production Space selectors using synthetic CF display snapshots."""
from pathlib import Path
import subprocess
import sys

import pytest


@pytest.mark.skipif(sys.platform != "darwin", reason="requires CoreFoundation")
def test_space_selectors(tmp_path):
    source = (Path(__file__).resolve().parents[1] / "src/space_manager.c").read_text()
    display = (Path(__file__).resolve().parents[1] / "src/display.c").read_text()
    number = display[display.index("static uint64_t space_manager_space_ref_id("):
                     display.index("static uint64_t *display_spaces_matching_uuid(")]
    start = source.index("struct space_positions\n")
    end = source.index("uint64_t space_manager_active_space(void)", start)
    unit = tmp_path / "selectors.m"
    unit.write_text("""
#import <Foundation/Foundation.h>
#include <assert.h>

static NSArray *snapshot;
static int g_connection;
static _Thread_local bool diag_owner;
static bool mission_control_space_known(uint64_t sid)
{
    assert(diag_owner);
    return sid == 7;
}
static CFArrayRef SLSCopyManagedDisplaySpaces(int cid)
{
    assert(cid == 0);
    return snapshot ? CFRetain((CFArrayRef)snapshot) : NULL;
}
static uint32_t display_manager_cursor_display_id(void) { abort(); }
static uint64_t display_space_id(uint32_t did) { (void)did; abort(); }
""" + number + source[start:end] + """
int main(void)
{
    @autoreleasepool {
        assert(!space_manager_first_space() && !space_manager_last_space());
        snapshot = @[];
        assert(!space_manager_first_space() && !space_manager_last_space());
        uint64_t big = UINT64_C(0x100000007);
        snapshot = @[@{@"Spaces": @[@{@"ManagedSpaceID": @(big), @"id64": @2},
                                    @{@"id64": @7}]},
                     @{@"Spaces": @[@{@"ManagedSpaceID": @3}]}];
        assert(space_manager_first_space() == big && space_manager_last_space() == 3);
        assert(space_manager_mission_control_index(7) == 2);
        assert(space_manager_mission_control_space(2) == 7);
        assert(!space_manager_mission_control_space(4));
        assert(!space_manager_prev_space(big) && !space_manager_next_space(3));
        assert(space_manager_prev_space(7) == big && space_manager_next_space(big) == 7);
        assert(space_manager_next_space(7) == 3 && space_manager_prev_space(3) == 7);
        assert(!space_manager_prev_space(2) && !space_manager_next_space(2));
        assert(!space_manager_prev_space(0) && !space_manager_next_space(0));
        struct space_positions pair = space_manager_positions(big, 7, 0);
        assert(pair.index == 1 && pair.destination == 2 && pair.display == pair.destination_display);
        pair = space_manager_positions(3, big, 0);
        assert(pair.index == 3 && pair.destination == 1 && pair.display != pair.destination_display);
        diag_owner = true;
        assert(space_manager_next_space(big) == 3 && space_manager_prev_space(3) == big);
        assert(!space_manager_mission_control_index(7) && space_manager_mission_control_space(2) == 3);
        diag_owner = false;
        for (id bad in @[@{}, @"oops", @{@"id64": @(-1)}, @{@"id64": @0},
                         @{@"id64": @7}, @{@"id64": @1.5}, @{@"ManagedSpaceID": @"2", @"id64": @2}]) {
            snapshot = @[@{@"Spaces": @[@{@"id64": @7}, bad, @{@"id64": @3}]}];
            assert(!space_manager_next_space(7) && !space_manager_prev_space(7));
            assert(!space_manager_mission_control_index(7));
        }
        for (id bad in @[@{}, @"oops", @{@"Spaces": @7}]) {
            snapshot = @[bad];
            assert(!space_manager_first_space() && !space_manager_last_space());
        }
    }
}
""")
    binary = tmp_path / "selectors"
    subprocess.run(["clang", "-Wall", "-Wextra", "-Werror", "-framework", "Foundation",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    str(unit), "-o", str(binary)], check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
