#include <stdio.h>
#include <string.h>

#include "core/wav.h"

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

#define BUILDER_SIZE 512

typedef struct {
    uint8_t bytes[BUILDER_SIZE];
    size_t len;
} WavBuilder;

static void put_u16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value & 0xFF);
    p[1] = (uint8_t)((value >> 8) & 0xFF);
}

static void put_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value & 0xFF);
    p[1] = (uint8_t)((value >> 8) & 0xFF);
    p[2] = (uint8_t)((value >> 16) & 0xFF);
    p[3] = (uint8_t)((value >> 24) & 0xFF);
}

static void wb_init(WavBuilder *b)
{
    memset(b, 0, sizeof(*b));
}

static void wb_append(WavBuilder *b, const void *data, size_t length)
{
    memcpy(b->bytes + b->len, data, length);
    b->len += length;
}

static void wb_u32(WavBuilder *b, uint32_t value)
{
    put_u32(b->bytes + b->len, value);
    b->len += 4;
}

static void wb_riff(WavBuilder *b)
{
    wb_append(b, "RIFF", 4);
    wb_u32(b, 0);
    wb_append(b, "WAVE", 4);
}

static void wb_chunk_header(WavBuilder *b, const char *id, uint32_t size)
{
    wb_append(b, id, 4);
    wb_u32(b, size);
}

static void wb_chunk(WavBuilder *b, const char *id, const void *payload, uint32_t size)
{
    wb_chunk_header(b, id, size);
    if (size > 0) {
        wb_append(b, payload, size);
    }
    if ((size & 1u) != 0) {
        uint8_t pad = 0;
        wb_append(b, &pad, 1);
    }
}

static void wb_fmt_fields(WavBuilder *b, uint16_t tag, uint16_t channels,
                          uint32_t rate, uint16_t bits)
{
    uint8_t fmt[16];
    uint16_t block_align = (uint16_t)(channels * (bits / 8));

    put_u16(fmt + 0, tag);
    put_u16(fmt + 2, channels);
    put_u32(fmt + 4, rate);
    put_u32(fmt + 8, rate * block_align);
    put_u16(fmt + 12, block_align);
    put_u16(fmt + 14, bits);
    wb_append(b, fmt, sizeof(fmt));
}

static void wb_fmt(WavBuilder *b, uint16_t tag, uint16_t channels, uint32_t rate,
                   uint16_t bits)
{
    wb_chunk_header(b, "fmt ", 16);
    wb_fmt_fields(b, tag, channels, rate, bits);
}

static void wb_data_header(WavBuilder *b, uint32_t size)
{
    wb_chunk_header(b, "data", size);
}

static void make_canonical(WavBuilder *b, uint32_t data_bytes)
{
    wb_init(b);
    wb_riff(b);
    wb_fmt(b, 1, 2, 44100, 16);
    wb_data_header(b, data_bytes);
}

static void make_unsupported(WavBuilder *b, uint16_t tag, uint16_t channels,
                             uint32_t rate, uint16_t bits)
{
    wb_init(b);
    wb_riff(b);
    wb_fmt(b, tag, channels, rate, bits);
    wb_data_header(b, 400);
}

static void test_canonical_header(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    size_t data_start;

    make_canonical(&b, 176400);
    CHECK(b.len == 44);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == 44);
    CHECK(info.data_bytes == 176400);

    data_start = b.len;
    wb_append(&b, "payload-bytes", 13);
    info.data_offset = 0;
    info.data_bytes = 0;
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == data_start);
    CHECK(info.data_bytes == 176400);
}

static void test_data_payload_may_extend_past_buffer(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t payload[64];

    memset(payload, 0x5A, sizeof(payload));
    make_canonical(&b, 352800);
    wb_append(&b, payload, sizeof(payload));
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == 44);
    CHECK(info.data_bytes == 352800);
}

static void test_extra_chunks_before_and_after_fmt(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t list_payload[12];

    memset(list_payload, 'L', sizeof(list_payload));
    wb_init(&b);
    wb_riff(&b);
    wb_chunk(&b, "LIST", list_payload, sizeof(list_payload));
    wb_chunk(&b, "JUNK", "junk", 4);
    wb_fmt(&b, 1, 2, 44100, 16);
    wb_chunk(&b, "LIST", list_payload, sizeof(list_payload));
    wb_data_header(&b, 1000);

    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == (uint32_t)b.len);
    CHECK(info.data_bytes == 1000);
}

static void test_odd_chunk_padding(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    wb_init(&b);
    wb_riff(&b);
    wb_chunk(&b, "JUNK", "abc", 3);
    wb_fmt(&b, 1, 2, 44100, 16);
    wb_chunk(&b, "LIST", "12345", 5);
    wb_data_header(&b, 900);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == (uint32_t)b.len);
    CHECK(info.data_bytes == 900);
}

static void test_fmt_after_data(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t data[4] = {1, 2, 3, 4};

    wb_init(&b);
    wb_riff(&b);
    wb_chunk(&b, "data", data, sizeof(data));
    wb_fmt(&b, 1, 2, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == 20);
    CHECK(info.data_bytes == 4);
}

static void test_odd_data_chunk_before_fmt(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t data[5] = {1, 2, 3, 4, 5};

    wb_init(&b);
    wb_riff(&b);
    wb_chunk(&b, "data", data, sizeof(data));
    wb_fmt(&b, 1, 2, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == 20);
    CHECK(info.data_bytes == 5);
}

static void test_fmt_extra_bytes(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t extra[2] = {0, 0};

    wb_init(&b);
    wb_riff(&b);
    wb_chunk_header(&b, "fmt ", 18);
    wb_fmt_fields(&b, 1, 2, 44100, 16);
    wb_append(&b, extra, sizeof(extra));
    wb_data_header(&b, 512);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.data_offset == (uint32_t)b.len);
    CHECK(info.data_bytes == 512);
}

static void test_not_riff_or_not_wave(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_canonical(&b, 400);
    b.bytes[3] = 'X';
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_FORMAT);

    make_canonical(&b, 400);
    b.bytes[8] = 'A';
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_FORMAT);
}

static void test_short_and_truncated_headers(void)
{
    WavBuilder b;
    WavInfo info = {7, 7};

    make_canonical(&b, 400);
    CHECK(wav_parse(b.bytes, 0, &info) == WAV_ERR_TRUNCATED);
    CHECK(wav_parse(b.bytes, 3, &info) == WAV_ERR_TRUNCATED);
    CHECK(wav_parse(b.bytes, 4, &info) == WAV_ERR_TRUNCATED);
    CHECK(wav_parse(b.bytes, 8, &info) == WAV_ERR_TRUNCATED);
    CHECK(wav_parse(b.bytes, 11, &info) == WAV_ERR_TRUNCATED);
    CHECK(info.data_offset == 7);
    CHECK(info.data_bytes == 7);

    b.bytes[0] = 'X';
    b.bytes[1] = 'Y';
    b.bytes[2] = 'Z';
    CHECK(wav_parse(b.bytes, 3, &info) == WAV_ERR_FORMAT);
    make_canonical(&b, 400);
    b.bytes[8] = 'X';
    b.bytes[9] = 'Y';
    b.bytes[10] = 'Z';
    CHECK(wav_parse(b.bytes, 11, &info) == WAV_ERR_FORMAT);
}

static void test_missing_chunks(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t data[8] = {0};

    make_canonical(&b, 400);
    CHECK(wav_parse(b.bytes, 36, &info) == WAV_ERR_FORMAT);

    wb_init(&b);
    wb_riff(&b);
    wb_chunk(&b, "data", data, sizeof(data));
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_FORMAT);
}

static void test_zero_length_data(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_canonical(&b, 0);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_FORMAT);
}

static void test_truncated_chunk_header(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_canonical(&b, 400);
    CHECK(wav_parse(b.bytes, 40, &info) == WAV_ERR_TRUNCATED);
    CHECK(wav_parse(b.bytes, 37, &info) == WAV_ERR_TRUNCATED);
}

static void test_truncated_fmt_payload(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    wb_init(&b);
    wb_riff(&b);
    wb_fmt(&b, 1, 2, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len - 6, &info) == WAV_ERR_TRUNCATED);
    CHECK(wav_parse(b.bytes, b.len - 1, &info) == WAV_ERR_TRUNCATED);
    wb_data_header(&b, 400);

    wb_init(&b);
    wb_riff(&b);
    wb_chunk_header(&b, "fmt ", 30);
    wb_fmt_fields(&b, 1, 2, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_TRUNCATED);
}

static void test_truncated_unknown_and_data_chunks(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t junk[4] = {0};

    wb_init(&b);
    wb_riff(&b);
    wb_chunk_header(&b, "JUNK", 10);
    wb_append(&b, junk, sizeof(junk));
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_TRUNCATED);

    wb_init(&b);
    wb_riff(&b);
    wb_data_header(&b, 100);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_TRUNCATED);
}

static void test_malformed_fmt_chunk(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};
    uint8_t short_fmt[15] = {0};

    wb_init(&b);
    wb_riff(&b);
    wb_chunk(&b, "fmt ", short_fmt, sizeof(short_fmt));
    wb_data_header(&b, 400);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_FORMAT);
}

static void test_unsupported_format_tag(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_unsupported(&b, 3, 2, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
    make_unsupported(&b, 2, 2, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
}

static void test_unsupported_channels(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_unsupported(&b, 1, 1, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
    make_unsupported(&b, 1, 6, 44100, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
}

static void test_supported_sample_rates(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_canonical(&b, 400);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.sample_rate == 44100);
    CHECK(info.data_bytes == 400);

    wb_init(&b);
    wb_riff(&b);
    wb_fmt(&b, 1, 2, 48000, 16);
    wb_data_header(&b, 400);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_OK);
    CHECK(info.sample_rate == 48000);
    CHECK(info.data_offset == 44);
    CHECK(info.data_bytes == 400);
}

static void test_unsupported_sample_rate(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_unsupported(&b, 1, 2, 22050, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
    make_unsupported(&b, 1, 2, 8000, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
    make_unsupported(&b, 1, 2, 96000, 16);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
}

static void test_unsupported_bits(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_unsupported(&b, 1, 2, 44100, 8);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
    make_unsupported(&b, 1, 2, 44100, 24);
    CHECK(wav_parse(b.bytes, b.len, &info) == WAV_ERR_UNSUPPORTED);
}

static void test_null_arguments(void)
{
    WavBuilder b;
    WavInfo info = {0, 0, 0};

    make_canonical(&b, 400);
    CHECK(wav_parse(NULL, b.len, &info) == WAV_ERR_FORMAT);
    CHECK(wav_parse(NULL, 0, &info) == WAV_ERR_FORMAT);
    CHECK(wav_parse(b.bytes, b.len, NULL) == WAV_ERR_FORMAT);
}

int main(void)
{
    run_test("canonical_header", test_canonical_header);
    run_test("data_payload_may_extend_past_buffer",
             test_data_payload_may_extend_past_buffer);
    run_test("extra_chunks_before_and_after_fmt",
             test_extra_chunks_before_and_after_fmt);
    run_test("odd_chunk_padding", test_odd_chunk_padding);
    run_test("fmt_after_data", test_fmt_after_data);
    run_test("odd_data_chunk_before_fmt", test_odd_data_chunk_before_fmt);
    run_test("fmt_extra_bytes", test_fmt_extra_bytes);
    run_test("not_riff_or_not_wave", test_not_riff_or_not_wave);
    run_test("short_and_truncated_headers", test_short_and_truncated_headers);
    run_test("missing_chunks", test_missing_chunks);
    run_test("zero_length_data", test_zero_length_data);
    run_test("truncated_chunk_header", test_truncated_chunk_header);
    run_test("truncated_fmt_payload", test_truncated_fmt_payload);
    run_test("truncated_unknown_and_data_chunks",
             test_truncated_unknown_and_data_chunks);
    run_test("malformed_fmt_chunk", test_malformed_fmt_chunk);
    run_test("unsupported_format_tag", test_unsupported_format_tag);
    run_test("unsupported_channels", test_unsupported_channels);
    run_test("supported_sample_rates", test_supported_sample_rates);
    run_test("unsupported_sample_rate", test_unsupported_sample_rate);
    run_test("unsupported_bits", test_unsupported_bits);
    run_test("null_arguments", test_null_arguments);

    printf("%d tests run, %d failures\n", tests_run, failures);
    return failures == 0 ? 0 : 1;
}
