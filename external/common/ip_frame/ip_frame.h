/*
 * ip_frame - byte-stream framing for the instaprobe host <-> controller link.
 *
 * Shared verbatim by the host application (instaprobeapp repository) and the controller
 * firmware (instaprobe_main). Plain C99, no allocation, no dependencies.
 *
 * Wire format (all multi-byte fields little-endian):
 *
 *   +------+------+---------+---------+-----------------+---------+---------+
 *   | 0x49 | 0x50 | len_lo  | len_hi  | payload[len]    | crc_lo  | crc_hi  |
 *   +------+------+---------+---------+-----------------+---------+---------+
 *     'I'    'P'    payload length      protobuf bytes    CRC-16/CCITT-FALSE
 *                   (0..IP_FRAME_MAX_PAYLOAD)             over len_lo..payload
 *
 * The decoder resynchronises after any corrupt or oversize frame by hunting
 * for the next 'I''P' start-of-frame sequence.
 */
#ifndef IP_FRAME_H
#define IP_FRAME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IP_FRAME_SOF0 0x49u /* 'I' */
#define IP_FRAME_SOF1 0x50u /* 'P' */

/* Largest payload either side will send or accept. */
#define IP_FRAME_MAX_PAYLOAD 512u

/* SOF(2) + length(2) + CRC(2) */
#define IP_FRAME_OVERHEAD 6u
#define IP_FRAME_MAX_SIZE (IP_FRAME_MAX_PAYLOAD + IP_FRAME_OVERHEAD)

/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no xorout. */
uint16_t ip_frame_crc16(uint16_t crc, const uint8_t *data, size_t len);
#define IP_FRAME_CRC_INIT 0xFFFFu

/*
 * Wrap `payload` into a frame written to `out`.
 * Returns the number of bytes written, or 0 if `payload_len` exceeds
 * IP_FRAME_MAX_PAYLOAD or `out_cap` is too small.
 */
size_t ip_frame_encode(const uint8_t *payload, size_t payload_len, uint8_t *out, size_t out_cap);

typedef enum {
    IP_FRAME_NEED_MORE = 0, /* byte consumed, no complete frame yet */
    IP_FRAME_COMPLETE,      /* a valid frame is available in the decoder */
    IP_FRAME_ERR_CRC,       /* frame dropped: CRC mismatch */
    IP_FRAME_ERR_LENGTH,    /* frame dropped: length > IP_FRAME_MAX_PAYLOAD */
} ip_frame_result_t;

typedef struct {
    uint8_t state;
    uint16_t length;
    uint16_t received;
    uint16_t crc_rx;
    uint16_t crc_calc;
    uint8_t payload[IP_FRAME_MAX_PAYLOAD];
} ip_frame_decoder_t;

void ip_frame_decoder_reset(ip_frame_decoder_t *dec);

/*
 * Feed one received byte. On IP_FRAME_COMPLETE the payload is available via
 * dec->payload / dec->length until the next call to ip_frame_feed().
 */
ip_frame_result_t ip_frame_feed(ip_frame_decoder_t *dec, uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif /* IP_FRAME_H */
