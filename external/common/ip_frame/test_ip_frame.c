/* Host-side unit test: cc -std=c99 -Wall -Wextra -o t test_ip_frame.c ip_frame.c && ./t */
#include "ip_frame.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
            failures++;                                             \
        }                                                           \
    } while (0)

static ip_frame_decoder_t dec;

/* Feed a buffer; return number of COMPLETE frames, copying the last one out. */
static int feed_all(const uint8_t *buf, size_t n, uint8_t *last, uint16_t *last_len, int *errors)
{
    int frames = 0;
    for (size_t i = 0; i < n; i++) {
        ip_frame_result_t r = ip_frame_feed(&dec, buf[i]);
        if (r == IP_FRAME_COMPLETE) {
            frames++;
            if (last) {
                memcpy(last, dec.payload, dec.length);
                *last_len = dec.length;
            }
        } else if (r != IP_FRAME_NEED_MORE && errors) {
            (*errors)++;
        }
    }
    return frames;
}

int main(void)
{
    uint8_t frame[IP_FRAME_MAX_SIZE * 3];
    uint8_t out[IP_FRAME_MAX_PAYLOAD];
    uint16_t out_len = 0;
    int errors = 0;

    /* CRC check value for "123456789" is 0x29B1 for CCITT-FALSE. */
    CHECK(ip_frame_crc16(IP_FRAME_CRC_INIT, (const uint8_t *)"123456789", 9) == 0x29B1);

    /* Round trip. */
    const uint8_t msg[] = {0x0A, 0x04, 'p', 'i', 'n', 'g'};
    size_t n = ip_frame_encode(msg, sizeof msg, frame, sizeof frame);
    CHECK(n == sizeof msg + IP_FRAME_OVERHEAD);
    ip_frame_decoder_reset(&dec);
    CHECK(feed_all(frame, n, out, &out_len, &errors) == 1);
    CHECK(out_len == sizeof msg && memcmp(out, msg, sizeof msg) == 0);
    CHECK(errors == 0);

    /* Empty payload (a protobuf message with all defaults encodes to 0 bytes). */
    n = ip_frame_encode(NULL, 0, frame, sizeof frame);
    CHECK(n == IP_FRAME_OVERHEAD);
    CHECK(feed_all(frame, n, out, &out_len, NULL) == 1 && out_len == 0);

    /* Leading garbage including a lone 'I' and "II", then a frame. */
    const uint8_t junk[] = {0x00, 'I', 0x13, 'I', 'I'};
    uint8_t buf[sizeof junk + IP_FRAME_MAX_SIZE];
    memcpy(buf, junk, sizeof junk);
    n = ip_frame_encode(msg, sizeof msg, buf + sizeof junk, IP_FRAME_MAX_SIZE);
    /* buf ends "I I" + frame starting "IP": exercises the SOF1 'I' rule. */
    ip_frame_decoder_reset(&dec);
    CHECK(feed_all(buf, sizeof junk + n, out, &out_len, NULL) == 1);

    /* Corrupted payload byte -> CRC error, next good frame still decodes. */
    n = ip_frame_encode(msg, sizeof msg, frame, sizeof frame);
    memcpy(frame + n, frame, n);
    frame[5] ^= 0xFF;
    errors = 0;
    ip_frame_decoder_reset(&dec);
    CHECK(feed_all(frame, 2 * n, out, &out_len, &errors) == 1);
    CHECK(errors == 1);

    /* Oversize length is rejected immediately. */
    const uint8_t big[] = {'I', 'P', 0xFF, 0xFF};
    errors = 0;
    ip_frame_decoder_reset(&dec);
    CHECK(feed_all(big, sizeof big, NULL, NULL, &errors) == 0 && errors == 1);

    /* Max payload round trip; encode refuses one byte more. */
    static uint8_t maxp[IP_FRAME_MAX_PAYLOAD + 1];
    for (size_t i = 0; i < sizeof maxp; i++) maxp[i] = (uint8_t)i;
    n = ip_frame_encode(maxp, IP_FRAME_MAX_PAYLOAD, frame, sizeof frame);
    CHECK(n == IP_FRAME_MAX_SIZE);
    ip_frame_decoder_reset(&dec);
    CHECK(feed_all(frame, n, out, &out_len, NULL) == 1 && out_len == IP_FRAME_MAX_PAYLOAD &&
          memcmp(out, maxp, IP_FRAME_MAX_PAYLOAD) == 0);
    CHECK(ip_frame_encode(maxp, IP_FRAME_MAX_PAYLOAD + 1, frame, sizeof frame) == 0);
    CHECK(ip_frame_encode(msg, sizeof msg, frame, sizeof msg + IP_FRAME_OVERHEAD - 1) == 0);

    /* Byte-at-a-time across two back-to-back frames. */
    n = ip_frame_encode(msg, sizeof msg, frame, sizeof frame);
    size_t n2 = ip_frame_encode(maxp, 100, frame + n, sizeof frame - n);
    ip_frame_decoder_reset(&dec);
    CHECK(feed_all(frame, n + n2, out, &out_len, NULL) == 2 && out_len == 100);

    if (failures == 0) printf("ip_frame: all tests passed\n");
    return failures ? 1 : 0;
}
