#include <stdbool.h>
#include <stdint.h>
#include <assert.h>
static unsigned updates, float_updates;
static int synthetic_float(int, int, float, float);
static bool synthetic_padding(uint64_t, int, int, int, int, int);
static bool synthetic_gap(uint64_t, int, int);
unsigned char __src_osax_payload[1], __src_osax_loader[1];
unsigned int __src_osax_payload_len, __src_osax_loader_len;
#include "manifest.m"

static bool synthetic_padding(uint64_t sid, int type, int t, int b, int l, int r)
{
    assert(sid == 77 && type == TYPE_REL && t == -1 && b == 2 && l == 3 && r == 4);
    ++updates;
    return true;
}
static bool synthetic_gap(uint64_t sid, int type, int gap)
{
    assert(sid == 77 && type == TYPE_ABS && gap == 19);
    ++updates;
    return true;
}

static int synthetic_float(int action, int type, float a, float b)
{
    assert(type == TYPE_REL || (action == 2 && type == HANDLE_LEFT));
    assert(a == (action == 3 ? 0.5f : -1.25f) && b == (action == 3 ? 0 : 3));
    ++float_updates;
    return WINDOW_OP_ERROR_SUCCESS;
}

static void command(char *body, bool valid)
{
    struct message_request request = {.body=body};
    message_format_reply(&request);
    assert(!request.failure);
    if (valid) assert(!request.size);
    else assert(request.size && *request.reply == *FAILURE_MESSAGE);
    free(request.reply);
}

static void numbers(void)
{
    command("query\0--displays\0--window\0", false);
    command("query\0--displays\0--space\0", false);
    int fields[4] = {0};
    char mode[6] = "orig";
    assert(!parse_integer_fields("abs:1:2:3:2147483648",mode,sizeof mode,fields,4));
    assert(!strcmp(mode,"orig") && !fields[0] && !fields[1] && !fields[2]);
    assert(parse_integer_fields("rel:-2147483648:+2147483647:0:-0",mode,sizeof mode,fields,4));
    assert(!strcmp(mode,"rel") && fields[0] == INT_MIN && fields[1] == INT_MAX && !fields[2] && !fields[3]);
    const char *bad[] = {"abs:", "abs:1", "abs:1:2:3", "abs:1:-2147483649", "abs:1:2x",
                         "abs:1:2 ", "abs:1:1.0", "abs:1:1e2", "abs:1:nan", "abs::1",
                         "abs:1:99999999999999999999999999", "abcdef:1:1", ":1:1", NULL};
    for (int i=0; i<array_count(bad); ++i) {
        assert(!parse_integer_fields(bad[i],mode,sizeof mode,fields,2));
        assert(fields[0] == INT_MIN && fields[1] == INT_MAX && !strcmp(mode,"rel"));
    }
    assert(!parse_integer_fields("abs:1",mode,sizeof mode,fields,5));
    char *invalid[] = {"nan", "-inf", "Infinity", "1e9999", "-1e-9999", "0.1x", "0x1p+5000"};
    for (int i=0; i<array_count(invalid); ++i) {
        float f;
        assert(!token_is_float((struct token){invalid[i], (int)strlen(invalid[i])}, &f));
    }
    command("config\0external_bar\0main:-7:+2\0", true);
    command("config\0external_bar\0all:5:6junk\0", false);
    command("config\0external_bar\0main:2147483648:0\0", false);
    assert(g_display_manager.mode == EXTERNAL_BAR_MAIN && g_display_manager.top_padding == -7);
    struct message_request read = {.body="config\0external_bar\0"};
    message_format_reply(&read);
    assert(!read.failure && read.size == 10 && !memcmp(read.reply,"main:-7:2\n",10));
    free(read.reply);
    command("space\0--gap\0abs:19\0", true);
    command("space\0--gap\0unknown:1\0", false);
    command("space\0--gap\0rel:2147483648\0", false);
    command("space\0--gap\0abs:1.1\0", false);
    command("space\0--padding\0rel:-1:+2:3:4\0", true);
    command("space\0--padding\0abs:1:2:3:4x\0", false);
    command("space\0--padding\0abs:1:2:3:-2147483649\0", false);
    command("space\0--padding\0unknown:1:2:3:4\0", false);
    command("config\0window_opacity_duration\0" "1.25\0", true);
    command("config\0window_opacity_duration\0nan\0", false);
    command("config\0window_opacity_duration\0-inf\0", false);
    command("config\0window_opacity_duration\0" "1e9999\0", false);
    assert(g_window_manager.window_opacity_duration == 1.25f && updates == 3);
}

static void compounds(void)
{
    command("window\0--move\0rel:-1.25:3\0", true);
    command("window\0--resize\0left:-1.25:3\0", true);
    command("window\0--ratio\0rel:5e-1\0", true);
    command("window\0--move\0rel:1e-9999:3\0", false);
    command("window\0--resize\0left:-1.25:1e-9999\0", false);
    command("window\0--ratio\0rel:-1e-9999\0", false);
    command("window\0--ratio\0rel:0.5extra\0", false);
    command("window\0--resize\0left:2:nan\0", false);
    command("window\0--move\0abs:1:2:3\0", false);
    command("window\0--move\0rel:inf:1\0", false);
    assert(float_updates == 3);
    char valid[] = "app=Test\0opacity=1\0";
    char invalid[] = "app=Test\0opacity=1e-9999\0";
    for (int i=0; i<2; ++i) {
        char *p = i ? invalid : valid;
        struct token first = get_token(&p);
        struct rule rule = {0};
        assert(parse_rule(NULL, &p, &rule, first) == !i);
        if (!i) assert(rule.effects.opacity == 1.0f);
        rule_destroy(&rule);
    }
}

static void encoding(void)
{
    assert(!ts_string_escape("ASCII é雪😀") && !ts_json_failed);
    assert(!strcmp(ts_json_text(NULL), ""));
    assert(!strcmp(ts_json_text("\x01\b\f\n\r\t\x1f"), "\\u0001\\b\\f\\n\\r\\t\\u001f"));
    assert(!ts_string_escape("\xc2\x80\xdf\xbf\xe0\xa0\x80\xed\x9f\xbf\xf0\x90\x80\x80\xf4\x8f\xbf\xbf"));
    assert(!ts_json_failed);
    const char *bad[] = {"\x80", "\xc0\x80", "\xc2", "\xe0\x80\x80", "\xed\xa0\x80", "\xe1\x80",
                         "\xf0\x80\x80\x80", "\xf1\x80\x80", "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xff"};
    struct rule rule = {0};
    buf_push(g_window_manager.rules, rule);
    for (int i=0; i<array_count(bad); ++i) {
        // Exact heap allocation lets ASan catch reads past a truncated scalar.
        char *bytes = strdup(bad[i]);
        g_window_manager.rules[0].label = bytes;
        struct message_request request = {.body="rule\0--list\0"};
        message_format_reply(&request);
        assert(request.failure && ts_json_failed);
        free(request.reply);
        free(bytes);
    }
    ts_reset();
    ts_alloc_unaligned(g_temp_storage.size - 6);
    g_window_manager.rules[0].label = "\x01";
    struct message_request shortfall = {.body="rule\0--list\0"};
    message_format_reply(&shortfall);
    assert(shortfall.failure && g_temp_storage.used == g_temp_storage.size - 6);
    free(shortfall.reply);
    ts_reset();
    ts_alloc_unaligned(g_temp_storage.size - 7);
    struct message_request exact = {.body="rule\0--list\0"};
    message_format_reply(&exact);
    assert(!exact.failure && !ts_json_failed && g_temp_storage.used == g_temp_storage.size);
    free(exact.reply);
    buf_free(g_window_manager.rules);
    g_window_manager.rules = NULL;
    ts_reset();
    char *large = malloc(IPC_REQUEST_LIMIT + 1);
    memset(large, 1, IPC_REQUEST_LIMIT);
    large[IPC_REQUEST_LIMIT] = 0;
    const char *escaped = ts_json_text(large);
    assert(strlen(escaped) == 6 * IPC_REQUEST_LIMIT && !ts_json_failed);
    free(large);
    ts_reset();
}

// Independent platform decoder for every two-byte pair and reproducible
// longer sequences. A literal zero terminates an IPC token.
static void utf8_corpus(void)
{
    uint32_t seed = 0x6a09e667;
    for (unsigned i=0; i<255*255 + 8192; ++i) {
        unsigned char bytes[33];
        unsigned n = 2;
        if (i < 255*255) {
            bytes[0] = 1 + i/255;
            bytes[1] = 1 + i%255;
        } else {
            n = 1 + i%32;
            for (unsigned j=0; j<n; ++j) {
                seed = seed*1664525u + 1013904223u;
                bytes[j] = 1 + (seed >> 8)%255;
            }
        }
        bytes[n] = 0;
        CFStringRef reference = CFStringCreateWithBytes(NULL, bytes, n, kCFStringEncodingUTF8, false);
        ts_json_failed = false;
        const char *escaped = ts_json_text((char *)bytes);
        // CF can accept malformed bytes by substitution (e.g. 01 a9).
        // Only a lossless UTF-8 round trip is evidence of valid input.
        char roundtrip[128];
        bool valid = reference && CFStringGetCString(reference, roundtrip, sizeof roundtrip, kCFStringEncodingUTF8)
            && !strcmp(roundtrip, (char *)bytes);
        if (valid != !ts_json_failed) {
            fprintf(stderr, "case %u, ref=%d, error=%d, bytes",i, !!reference, ts_json_failed);
            for (unsigned k=0;k<n;++k) fprintf(stderr," %02x",bytes[k]);
            fprintf(stderr, "\n");
            abort();
        }
        if (reference) {
            assert(strlen(escaped) <= 6*n);
            CFRelease(reference);
        }
        ts_reset();
    }
    ts_json_failed = false;
}

static void serialize(void)
{
    char text[64];
    for (int i=1; i<32; ++i) text[i-1] = (char)i;
    strcpy(text+31, "\"\\/é雪😀");
    CFStringRef role = CFStringCreateWithCString(NULL,text,kCFStringEncodingUTF8);
    struct display_label display = {.did=8, .label=text};
    struct space_label space = {.sid=9, .label=text};
    buf_push(g_display_manager.labels, display);
    buf_push(g_space_manager.labels, space);
    struct view view = {.sid=9};
    struct window win = {.role=role, .subrole=role, .scratchpad=text};
    struct rule rule = {.label=text, .app=text, .title=text, .role=text, .subrole=text, .effects.scratchpad=text};
    struct signal signal = {.label=text, .app=text, .title=text, .command=text};
    putchar('[');
    display_serialize(stdout, 8, DISPLAY_PROPERTY_LABEL);
    putchar(',');
    view_serialize(stdout, &view, SPACE_PROPERTY_LABEL);
    putchar(',');
    window_serialize(stdout,&win,WINDOW_PROPERTY_ROLE|WINDOW_PROPERTY_SUBROLE|WINDOW_PROPERTY_SCRATCHPAD);
    putchar(',');
    rule_serialize(stdout,&rule,0);
    putchar(',');
    event_signal_serialize(stdout,&signal,SIGNAL_APPLICATION_LAUNCHED,0);
    putchar(']');
    assert(!ts_json_failed);
    CFRelease(role);
    buf_free(g_display_manager.labels);
    buf_free(g_space_manager.labels);
}

int main(void)
{
    assert(ts_init(MEGABYTES(8)));
    numbers();
    compounds();
    encoding();
    utf8_corpus();
    serialize();
}
