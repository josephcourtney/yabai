"""Capture the production key-window records without posting an OS event."""
from pathlib import Path
import subprocess


def test_key_window_records(tmp_path):
    source = (Path(__file__).resolve().parents[1] / "src/window_manager.c").read_text()
    start = source.index("static void window_manager_make_key_window(")
    end = source.index("\n}", start) + 2
    unit = tmp_path / "key.c"
    unit.write_text("""
#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef struct { uint32_t high, low; } ProcessSerialNumber;
static ProcessSerialNumber target = {1, 2};
static uint8_t g_event_bytes[0xf8], captured[2][0xf8];
static unsigned count;

static void SLPSPostEventRecordTo(ProcessSerialNumber *psn, uint8_t *bytes)
{
    assert(psn == &target && count < 2);
    memcpy(captured[count++], bytes, sizeof(g_event_bytes));
}
""" + source[start:end] + """
int main(void)
{
    for (uint32_t wid = 0xfedcba98; wid > 0xfedcba96; --wid) {
        count = 0;
        memset(g_event_bytes, 0xff, sizeof(g_event_bytes));
        window_manager_make_key_window(&target, wid);
        assert(count == 2);
        uint8_t expected[0xf8] = { [4] = 0xf8, [0x3a] = 0x10 };
        const uint8_t coordinate[] = {0x80, 0x84, 0x2e, 0xc1};
        for (unsigned i = 0; i < 4; ++i)
            memcpy(expected + 0x14 + 8*i, coordinate, 4);
        memcpy(expected + 0x3c, &wid, 4);
        for (unsigned i = 0; i < count; ++i) {
            expected[8] = i + 1;
            assert(memcmp(captured[i], expected, sizeof(expected)) == 0);
        }
    }
}
""")
    binary = tmp_path / "key"
    subprocess.run(["clang", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    str(unit), "-o", str(binary)], check=True, timeout=60)
    subprocess.run([binary], check=True, timeout=15)
