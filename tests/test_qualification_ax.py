"""Exercise the candidate entry path with synthetic AX calls and no daemon."""
from pathlib import Path
import subprocess


def test_accessibility_entry(tmp_path):
    source = (Path(__file__).resolve().parents[1] / "src/yabai.c").read_text()
    start = source.index("static bool startup_accessibility")
    end = source.index('    if(argc>3 && string_equals(argv[1],"--ipc-profile")', start)
    harness = tmp_path / "entry.c"
    harness.write_text("""
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define string_equals(a,b) (strcmp((a),(b))==0)
static int checks, prompts;
static bool trusted;
static bool AXIsProcessTrusted(void) { ++checks; return trusted; }
static bool ax_privilege(void) { ++prompts; return trusted; }
""" + source[start:end].replace("int main(", "int fixture(") + """
    return 42;
}
int main(void) {
    char *args[] = {"yabai","--qualification-ax-check","extra",NULL};
    assert(fixture(1,args)==42);
    assert(fixture(3,args)==EXIT_FAILURE && !checks && !prompts);
    assert(fixture(2,args)==EXIT_FAILURE && checks==1 && !prompts);
    trusted = true;
    assert(fixture(2,args)==EXIT_SUCCESS && checks==2 && !prompts);
    setenv("YABAI_QUAL_NO_PROMPT","1",1);
    assert(startup_accessibility() && checks==3 && !prompts);
    trusted = false;
    assert(!startup_accessibility() && checks==4 && !prompts);
    setenv("YABAI_QUAL_NO_PROMPT","0",1);
    assert(!startup_accessibility() && prompts==1);
    unsetenv("YABAI_QUAL_NO_PROMPT");
    assert(!startup_accessibility() && prompts==2 && checks==4);
}
""")
    binary = tmp_path / "entry"
    subprocess.run(["cc", "-Wall", "-Werror", str(harness), "-o", str(binary)], check=True)
    assert subprocess.check_output([binary], text=True) == "unavailable\ntrusted\n"
