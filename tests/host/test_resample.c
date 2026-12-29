#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/resample.h"

static int tests_run;
static int failures;
static const char *current_test;

static void fail_check(const char *expr, int line)
{
    printf("FAIL [%s] line %d: %s\n", current_test, line, expr);
    failures++;
}

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            fail_check(#cond, __LINE__); \
        } \
    } while (0)

static void run_test(const char *name, void (*fn)(void))
{
    current_test = name;
    tests_run++;
    fn();
}

static uint32_t resample_all(PcmResampler *r, const int16_t *in, uint32_t in_frames,
                             int16_t *out, uint32_t out_capacity)
{
    uint32_t total = 0;
    uint32_t offset = 0;
    uint32_t chunk = 100;

    while (offset < in_frames) {
        uint32_t n = in_frames - offset;
        uint32_t pulled;

        if (n > chunk) {
            n = chunk;
        }
        CHECK(pcm_resampler_push(r, in + offset * 2, n) == 0);
        offset += n;
        do {
            pulled = pcm_resampler_pull(r, out + total * 2,
                                        out_capacity - total);
            total += pulled;
        } while (pulled > 0);
    }
    pcm_resampler_finish(r);
    for (;;) {
        uint32_t pulled = pcm_resampler_pull(r, out + total * 2,
                                             out_capacity - total);
        if (pulled == 0) {
            break;
        }
        total += pulled;
        if (total >= out_capacity) {
            break;
        }
    }
    return total;
}

static void test_passthrough(void)
{
    static int16_t in[1000 * 2];
    static int16_t out[1000 * 2];
    PcmResampler r;
    uint32_t i;

    for (i = 0; i < 1000; i++) {
        in[i * 2] = (int16_t)(i * 31 - 15000);
        in[i * 2 + 1] = (int16_t)(-i * 17 + 12000);
    }
    CHECK(pcm_resampler_init(&r, 48000, 48000) == 0);
    CHECK(r.passthrough);
    CHECK(resample_all(&r, in, 1000, out, 1000) == 1000);
    CHECK(memcmp(in, out, sizeof(in)) == 0);
}

static void test_44k_to_48k_length_and_constant(void)
{
    static int16_t in[44100 * 2];
    static int16_t out[48010 * 2];
    PcmResampler r;
    uint32_t total;
    uint32_t i;

    for (i = 0; i < 44100; i++) {
        in[i * 2] = 12345;
        in[i * 2 + 1] = -23456;
    }
    CHECK(pcm_resampler_init(&r, 44100, 48000) == 0);
    CHECK(pcm_resampler_init(NULL, 44100, 48000) == -1);
    CHECK(pcm_resampler_init(&r, 0, 48000) == -1);
    CHECK(pcm_resampler_init(&r, 44100, 48000) == 0);
    total = resample_all(&r, in, 44100, out, 48010);
    CHECK(total == 48000);
    for (i = 0; i < total; i++) {
        if (out[i * 2] != 12345 || out[i * 2 + 1] != -23456) {
            break;
        }
    }
    CHECK(i == total);
}

static void test_8k_to_48k_sine(void)
{
    static int16_t in[800 * 2];
    static int16_t out[5000 * 2];
    PcmResampler r;
    uint32_t total;
    uint32_t i;

    for (i = 0; i < 800; i++) {
        float v = sinf(2.0f * 3.14159265f * 440.0f * (float)i / 8000.0f);
        int16_t s = (int16_t)(v * 12000.0f);
        in[i * 2] = s;
        in[i * 2 + 1] = s;
    }
    CHECK(pcm_resampler_init(&r, 8000, 48000) == 0);
    total = resample_all(&r, in, 800, out, 5000);
    CHECK(total == 4800);
    for (i = 0; i < total; i++) {
        CHECK(out[i * 2] >= -12500 && out[i * 2] <= 12500);
        CHECK(out[i * 2] == out[i * 2 + 1]);
    }
}

static void test_small_chunks_and_push_limits(void)
{
    static int16_t in[100 * 2];
    static int16_t out[300 * 2];
    PcmResampler r;
    uint32_t i;
    uint32_t total = 0;
    uint32_t pulled;

    for (i = 0; i < 100; i++) {
        in[i * 2] = (int16_t)i;
        in[i * 2 + 1] = (int16_t)-i;
    }
    CHECK(pcm_resampler_init(&r, 24000, 48000) == 0);
    for (i = 0; i < 100; i++) {
        CHECK(pcm_resampler_push(&r, in + i * 2, 1) == 0);
        while ((pulled = pcm_resampler_pull(&r, out, 200)) > 0) {
            total += pulled;
        }
    }
    pcm_resampler_finish(&r);
    CHECK(pcm_resampler_push(&r, in, 1) == -1);
    while ((pulled = pcm_resampler_pull(&r, out, 200)) > 0) {
        total += pulled;
    }
    CHECK(total == 200);
}

int main(void)
{
    run_test("passthrough", test_passthrough);
    run_test("44k_to_48k", test_44k_to_48k_length_and_constant);
    run_test("8k_to_48k_sine", test_8k_to_48k_sine);
    run_test("small_chunks", test_small_chunks_and_push_limits);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures ? 1 : 0;
}
