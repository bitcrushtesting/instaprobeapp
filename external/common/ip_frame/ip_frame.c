#include "ip_frame.h"

enum {
    ST_SOF0 = 0,
    ST_SOF1,
    ST_LEN_LO,
    ST_LEN_HI,
    ST_PAYLOAD,
    ST_CRC_LO,
    ST_CRC_HI,
};

uint16_t ip_frame_crc16(uint16_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

size_t ip_frame_encode(const uint8_t *payload, size_t payload_len, uint8_t *out, size_t out_cap)
{
    if (payload_len > IP_FRAME_MAX_PAYLOAD || out_cap < payload_len + IP_FRAME_OVERHEAD) {
        return 0;
    }
    if (payload_len > 0 && payload == NULL) {
        return 0;
    }

    out[0] = IP_FRAME_SOF0;
    out[1] = IP_FRAME_SOF1;
    out[2] = (uint8_t)(payload_len & 0xFFu);
    out[3] = (uint8_t)(payload_len >> 8);
    for (size_t i = 0; i < payload_len; i++) {
        out[4 + i] = payload[i];
    }

    uint16_t crc = ip_frame_crc16(IP_FRAME_CRC_INIT, &out[2], payload_len + 2);
    out[4 + payload_len] = (uint8_t)(crc & 0xFFu);
    out[5 + payload_len] = (uint8_t)(crc >> 8);
    return payload_len + IP_FRAME_OVERHEAD;
}

void ip_frame_decoder_reset(ip_frame_decoder_t *dec)
{
    dec->state = ST_SOF0;
    dec->length = 0;
    dec->received = 0;
    dec->crc_rx = 0;
    dec->crc_calc = IP_FRAME_CRC_INIT;
}

static void crc_step(ip_frame_decoder_t *dec, uint8_t byte)
{
    dec->crc_calc = ip_frame_crc16(dec->crc_calc, &byte, 1);
}

ip_frame_result_t ip_frame_feed(ip_frame_decoder_t *dec, uint8_t byte)
{
    switch (dec->state) {
    case ST_SOF0:
        if (byte == IP_FRAME_SOF0) {
            dec->state = ST_SOF1;
        }
        return IP_FRAME_NEED_MORE;

    case ST_SOF1:
        if (byte == IP_FRAME_SOF1) {
            dec->state = ST_LEN_LO;
            dec->crc_calc = IP_FRAME_CRC_INIT;
        } else if (byte != IP_FRAME_SOF0) {
            /* "II" keeps us waiting for 'P'; anything else restarts the hunt. */
            dec->state = ST_SOF0;
        }
        return IP_FRAME_NEED_MORE;

    case ST_LEN_LO:
        dec->length = byte;
        crc_step(dec, byte);
        dec->state = ST_LEN_HI;
        return IP_FRAME_NEED_MORE;

    case ST_LEN_HI:
        dec->length |= (uint16_t)((uint16_t)byte << 8);
        crc_step(dec, byte);
        if (dec->length > IP_FRAME_MAX_PAYLOAD) {
            ip_frame_decoder_reset(dec);
            return IP_FRAME_ERR_LENGTH;
        }
        dec->received = 0;
        dec->state = (dec->length == 0) ? ST_CRC_LO : ST_PAYLOAD;
        return IP_FRAME_NEED_MORE;

    case ST_PAYLOAD:
        dec->payload[dec->received++] = byte;
        crc_step(dec, byte);
        if (dec->received == dec->length) {
            dec->state = ST_CRC_LO;
        }
        return IP_FRAME_NEED_MORE;

    case ST_CRC_LO:
        dec->crc_rx = byte;
        dec->state = ST_CRC_HI;
        return IP_FRAME_NEED_MORE;

    case ST_CRC_HI: {
        dec->crc_rx |= (uint16_t)((uint16_t)byte << 8);
        const int ok = (dec->crc_rx == dec->crc_calc);
        const uint16_t len = dec->length;
        ip_frame_decoder_reset(dec);
        if (!ok) {
            return IP_FRAME_ERR_CRC;
        }
        /* Keep the length visible to the caller; payload[] is untouched by reset. */
        dec->length = len;
        return IP_FRAME_COMPLETE;
    }

    default:
        ip_frame_decoder_reset(dec);
        return IP_FRAME_NEED_MORE;
    }
}
