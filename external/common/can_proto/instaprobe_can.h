/*
 * instaprobe_can.h - CAN protocol between the main controller and the gantry
 * controllers. Shared by instaprobe_gantry (firmware), instaprobe_main and the
 * host (which drives it through the main board's can.send / can.recv).
 *
 * Bus: 500 kbit/s, standard 11-bit identifiers, little-endian payloads.
 *
 * Identifier layout:  id = (function << 4) | node
 *   node 0      = broadcast (commands) / unassigned (gantry -> main)
 *   node 1..15  = assigned gantry node id
 *
 * Addressing: gantries have no address straps. Each one announces itself with
 * HELLO (node 0, UID hash) until the main controller sends ASSIGN with that
 * hash and a node id. The main board powers the gantry outputs one by one, so
 * it can map connector -> UID -> node. The id is kept in RAM only.
 *
 * Safety: a moving gantry decelerates to a stop and sets FLAG_TIMEOUT if it
 * hears nothing from the main controller for IPCAN_TIMEOUT_MS.
 */
#ifndef INSTAPROBE_CAN_H
#define INSTAPROBE_CAN_H

#include <stdint.h>

#define IPCAN_BITRATE        500000u
#define IPCAN_TIMEOUT_MS     1000u
#define IPCAN_PROTOCOL       1u

/* ---- Nodes ---------------------------------------------------------------
 * The main controller assigns node ids (ASSIGN) after discovery:
 *   1..4   gantry for head 0..3   (connector TOP_1, TOP_2, BOT_1, BOT_2)
 *   5..8   probe head for head 0..3 (chained behind its gantry, powered with it)
 *   9      measurement / lighting board (on the main board's extension port)
 * Every device announces its type in HELLO byte 7. */
#define IPCAN_NODE_GANTRY(head)  ((uint8_t)(1u + (head)))
#define IPCAN_NODE_PROBE(head)   ((uint8_t)(5u + (head)))
#define IPCAN_NODE_MEASURE       9u   /* first measurement board */
/* Up to two measurement (reference) boards: board 0 = node 9 serves gantries
 * 1+2 (heads 0, 1), board 1 = node 10 serves gantries 3+4 (heads 2, 3). The
 * board index comes from its BOARD_SEL DIP switch (SW1-1) and is sent in HELLO byte 7
 * (position nibble, like the gantry DIP switch). */
#define IPCAN_MAX_MEAS           2u
#define IPCAN_NODE_MEAS(board)   ((uint8_t)(9u + (board)))
#define IPCAN_MEAS_BOARD_OF(head) ((uint8_t)((head) / 2u))
#define IPCAN_MAX_HEADS          4u

enum {
    IPCAN_DEV_GANTRY  = 1,
    IPCAN_DEV_PROBE   = 2,
    IPCAN_DEV_MEASURE = 3,
};

/* Gantry position from its 2-way DIP switch (SW1):
 *   bit 0: front (0) / back (1)     bit 1: top (0) / bottom (1)
 * = head index 0..3 = TOP_1 (top front), TOP_2 (top back),
 *   BOT_1 (bottom front), BOT_2 (bottom back). */
#define IPCAN_POS_NONE 0xFFu
#define IPCAN_HELLO_INFO(type, pos) \
    ((uint8_t)(((type) & 0x0Fu) | ((pos) == IPCAN_POS_NONE ? 0u : (((pos) + 1u) & 0x0Fu) << 4)))
#define IPCAN_HELLO_TYPE(b) ((uint8_t)((b) & 0x0Fu))
#define IPCAN_HELLO_POS(b)  ((uint8_t)(((b) >> 4) ? (((b) >> 4) - 1u) : IPCAN_POS_NONE))

#define IPCAN_ID(func, node) ((uint16_t)(((func) << 4) | ((node) & 0x0Fu)))
#define IPCAN_FUNC(id)       ((uint8_t)(((id) >> 4) & 0x7Fu))
#define IPCAN_NODE(id)       ((uint8_t)((id) & 0x0Fu))

/* ---- Functions ---------------------------------------------------------- */
enum {
    /* device -> main, node 0 while unassigned:
     *   [0..3] uid_hash (u32), [4] protocol, [5] fw_major, [6] fw_minor,
     *   [7] low nibble: device type (IPCAN_DEV_*; a 7-byte HELLO is a gantry),
     *       high nibble: configured position + 1 (0 = none), see
     *       IPCAN_HELLO_INFO(). Gantries read it from their DIP switch. */
    IPCAN_HELLO   = 0x01,
    /* main -> broadcast:
     *   [0..3] uid_hash (u32), [4] node id 1..15 */
    IPCAN_ASSIGN  = 0x02,
    /* main -> node (or 0 = all): [0] opcode, [1..7] arguments (see below) */
    IPCAN_CMD     = 0x03,
    /* gantry -> main, one frame per axis, every 100 ms while moving, 1 s idle,
     * and after every command:
     *   [0] axis, [1] flags (IPCAN_FLAG_*), [2..5] position (i32 steps),
     *   [6..7] speed (u16 steps/s) */
    IPCAN_STATUS  = 0x04,
    /* gantry -> main, reply to every CMD: [0] opcode, [1] result (IPCAN_RES_*) */
    IPCAN_ACK     = 0x05,
    /* measurement node -> main, after IPCAN_OP_MEASURE was ACKed OK:
     *   [0] IPCAN_MEAS_*, [1] unit (IPCAN_UNIT_*), [2..5] mantissa (i32),
     *   [6] decimal exponent (i8): value = mantissa * 10^exponent */
    IPCAN_MEAS_RESULT = 0x06,
    /* probe -> main: [0..7] 1..8 bytes received on the extension UART */
    IPCAN_UART_RX = 0x07,

    /* ---- Bootloader (firmware update), always node 0 ----
     * A gantry in its bootloader has no node id; the host picks one with
     * BL_OP_SELECT(uid_hash). Only the selected bootloader answers. */
    /* bootloader -> host, every 500 ms until selected:
     *   [0..3] uid_hash, [4] bootloader version, [5] 1 = valid application */
    IPCAN_BL_HELLO = 0x08,
    /* host -> bootloader: [0] BL_OP_*, [1..7] arguments */
    IPCAN_BL_CMD   = 0x09,
    /* host -> bootloader: [0..1] byte offset in the 1 KB block buffer (u16),
     * [2..7] 1..6 data bytes */
    IPCAN_BL_DATA  = 0x0A,
    /* bootloader -> host: [0] BL_OP_*, [1] result (IPCAN_BL_RES_*), [2..7] info */
    IPCAN_BL_ACK   = 0x0B,
};

/* ---- Bootloader commands (IPCAN_BL_CMD byte 0) ---------------------------
 * Update sequence:
 *   [app: CMD BOOTLOADER, or power-cycle and catch the 300 ms window]
 *   SELECT(uid) -> ERASE -> for each 1 KB block: DATA frames, WRITE(block, crc)
 *   -> FINISH(size, crc) -> BOOT
 * Blocks are padded with 0xFF. WRITE erases and programs one flash page and
 * reads it back before acknowledging; the host waits for every ACK. */
enum {
    IPCAN_BL_OP_SELECT = 0x01, /* [1..4] uid_hash; ACK [2] bl ver, [3] app valid */
    IPCAN_BL_OP_ERASE  = 0x02, /* invalidate the application (record page) */
    IPCAN_BL_OP_WRITE  = 0x03, /* [1..2] block (u16), [3..6] CRC32 of the 1 KB block */
    IPCAN_BL_OP_FINISH = 0x04, /* [1..3] image size (u24), [4..7] CRC32 of the image:
                                  verifies the flash and commits the record */
    IPCAN_BL_OP_BOOT   = 0x05, /* start the application (ACK first) */
};

enum {
    IPCAN_BL_RES_OK      = 0,
    IPCAN_BL_RES_BAD_ARG = 1,
    IPCAN_BL_RES_CRC     = 2,  /* block or image CRC mismatch */
    IPCAN_BL_RES_FLASH   = 3,  /* erase/program/verify failed */
    IPCAN_BL_RES_INVALID = 4,  /* no valid application to boot */
};

#define IPCAN_BL_BLOCK_SIZE 1024u
#define IPCAN_BL_DATA_BYTES 6u

/* Application side: CMD opcode that reboots into the bootloader. */
#define IPCAN_OP_BOOTLOADER 0x0Cu
/* Gantry and probe: stop every axis at once (no ramp) but stay enabled and
 * holding position; no latched flag (host `stop`). */
#define IPCAN_OP_HALT       0x0Du
/* All node types, broadcast (node 0) from the main controller: forget the
 * node id, stop and disable any motion, switch outputs off and announce
 * again with HELLO (re-discovery without power-cycling). No ACK. */
#define IPCAN_OP_UNASSIGN   0x0Eu

/* ---- Probe head (nodes 5..8, hardware/instaprobe_probe) --------------------
 * Two TMC2208 axes (UART address = axis):
 *   axis 0 = Z: SG-107 optical home sensor at the top. Z = 0 is up, positive
 *            is down. Moved only with PROBE (up / contact depth).
 *   axis 1 = R: rotation of the tilted needle, home input J5 (switch to GND,
 *            active low). Moved with MOVE_ABS / MOVE_REL / STOP.
 * Accepts ENABLE (axis mask), HOME (axis 0/1), SET_SPEED (axis 0/1),
 * MOVE_ABS / MOVE_REL / STOP (axis 1), SET_POS (axis 1), DRIVER ([7] axis
 * mask, 0 or missing = both), ESTOP, HALT, STATUS, CLEAR, BOOTLOADER, LIGHT,
 * plus: */
#define IPCAN_OP_PROBE       0x10u  /* [1] 1 = down (to the contact depth), 0 = up (position 0) */
#define IPCAN_OP_PROBE_DEPTH 0x11u  /* [1..4] contact depth in steps below home (i32 > 0) */
#define IPCAN_OP_DOUT        0x12u  /* [1] duty 0..100 % on the open-drain output (J7 pin 5), 0 = off */
#define IPCAN_OP_UART_CFG    0x13u  /* [1..4] baud (u32, 1200..1000000), 0 = off; 8N1 on J7 */
#define IPCAN_OP_UART_TX     0x14u  /* [1..7] 1..7 bytes to send on the extension UART */
/* Probe STATUS frames (one each):
 *   Z: [0] IPCAN_PROBE_STATUS_AXIS, [1] flags (IPCAN_FLAG_*), [2..5] Z position
 *      (i32 steps, 0 = up), [6] IPCAN_PROBE_*, [7] light duty %
 *   R: [0] IPCAN_PROBE_ROT_STATUS_AXIS, [1] flags, [2..5] R position (i32 steps),
 *      [6] DOUT duty %, [7] bit0 = extension UART on */
#define IPCAN_PROBE_STATUS_AXIS     0x10u
#define IPCAN_PROBE_ROT_STATUS_AXIS 0x11u
enum {
    IPCAN_PROBE_UP     = 0,
    IPCAN_PROBE_DOWN   = 1,
    IPCAN_PROBE_MOVING = 2,
    IPCAN_PROBE_UNKNOWN = 3,  /* not homed yet */
};

/* ---- Measurement / reference board (node 9, hardware/instaprobe_reference) --
 * A relay matrix puts any two of five contacts (probe needle of gantry 1..4,
 * fixture reference) on bus A / bus B. The buses go either to the STM32
 * front end (resistance, diode, voltage) or to the METER HI/LO banana jacks.
 * Contacts: 0..3 = head (gantry 1..4), IPCAN_CONTACT_REF = that board's own
 * fixture reference contact. A board accepts only its two gantries
 * (IPCAN_MEAS_BOARD_OF(head) == board) and REF; others get RES_BAD_ARG. */
#define IPCAN_OP_MEASURE 0x20u  /* [1] IPCAN_MODE_*, [2] contact a (bus A / HI),
                                   [3] contact b (bus B / LO, grounded for the
                                   internal front end); ACK, then one
                                   IPCAN_MEAS_RESULT within 4 s. Ends any route. */
#define IPCAN_OP_LIGHT   0x21u  /* probe head: [1] light duty 0..100 % (measurement board: RES_UNKNOWN) */
#define IPCAN_OP_ROUTE   0x22u  /* [1] contact a -> METER HI, [2] contact b -> METER LO;
                                   a = IPCAN_ROUTE_NONE releases the jacks. The route
                                   stays until released, a MEASURE, or a restart.
                                   RES_BUSY while a measurement runs. */
#define IPCAN_ROUTE_NONE  0xFFu
#define IPCAN_CONTACT_REF 0x0Fu
/* Like every assigned node, the measurement board sends STATUS at least once
 * a second (the main board drops nodes that stay silent for 3 s):
 *   [0] IPCAN_MEASURE_STATUS_AXIS, [1] reserved (0, was the light mask),
 *   [2] 1 = measurement in progress,
 *   [3] contact routed to METER HI, [4] to METER LO (IPCAN_ROUTE_NONE = none) */
#define IPCAN_MEASURE_STATUS_AXIS 0x20u
enum {
    IPCAN_MODE_RES   = 0,   /* resistance, ohm */
    IPCAN_MODE_VOLT  = 1,   /* voltage a - b, V */
    IPCAN_MODE_DIODE = 2,   /* diode forward voltage, V (a = anode) */
};
enum {
    IPCAN_MEAS_OK        = 0,
    IPCAN_MEAS_OVERRANGE = 1,  /* open / OL */
    IPCAN_MEAS_ERROR     = 2,  /* bad contacts or internal fault */
    IPCAN_MEAS_POWERED   = 3,  /* res/diode refused: voltage across the contacts */
};
enum {
    IPCAN_UNIT_OHM  = 0,
    IPCAN_UNIT_VOLT = 1,
};
#define IPCAN_MEASURE_TIMEOUT_MS 4000u

/* ---- Command opcodes (IPCAN_CMD byte 0) ---------------------------------- */
enum {
    /* [1] axis mask, [2] 1 = enable driver, 0 = disable */
    IPCAN_OP_ENABLE    = 0x01,
    /* [1] axis, [2..5] relative steps (i32) */
    IPCAN_OP_MOVE_REL  = 0x02,
    /* [1] axis, [2..5] absolute position (i32) */
    IPCAN_OP_MOVE_ABS  = 0x03,
    /* [1] axis mask: decelerate to a stop */
    IPCAN_OP_STOP      = 0x04,
    /* stop immediately and disable both drivers */
    IPCAN_OP_ESTOP     = 0x05,
    /* [1] axis, [2..3] max speed (u16 steps/s), [4..5] accel (u16 steps/s^2) */
    IPCAN_OP_SET_SPEED = 0x06,
    /* [1] axis, [2..5] new current position (i32); only while stopped */
    IPCAN_OP_SET_POS   = 0x07,
    /* [1..2] run current (u16 mA RMS), [3..4] hold current (u16 mA RMS),
     * [5] microstep code: 0=256 1=128 2=64 3=32 4=16 5=8 6=4 7=2 8=full,
     * [6] 1 = spreadCycle, 0 = stealthChop. Applies to both drivers.
     * Currents above the board limit are rejected (RES_BAD_ARG). */
    IPCAN_OP_DRIVER    = 0x08,
    /* request STATUS frames now */
    IPCAN_OP_STATUS    = 0x09,
    /* clear FLAG_TIMEOUT / FLAG_ESTOP */
    IPCAN_OP_CLEAR     = 0x0A,
    /* [1] axis, [2..3] homing speed (u16 steps/s), [4] switch polarity:
     * 0 = active low (switch to GND), 1 = active high (optical sensor).
     * Moves towards negative positions until the home switch triggers, then
     * sets position 0 and FLAG_HOMED. The switch sits at the negative end
     * of travel; it also stops any negative move outside homing. */
    IPCAN_OP_HOME      = 0x0B,
};

/* Axes */
enum {
    IPCAN_AXIS_GANTRY   = 0,  /* U4, J5 */
    IPCAN_AXIS_CARRIAGE = 1,  /* U5, J6 */
    IPCAN_AXIS_COUNT    = 2,
};

/* STATUS flags */
#define IPCAN_FLAG_ENABLED   0x01u
#define IPCAN_FLAG_MOVING    0x02u
#define IPCAN_FLAG_ESTOP     0x04u  /* latched by OP_ESTOP */
#define IPCAN_FLAG_TIMEOUT   0x08u  /* latched by the CAN watchdog */
#define IPCAN_FLAG_HOMED     0x10u  /* position is referenced to the home switch */
#define IPCAN_FLAG_AT_HOME   0x20u  /* home switch currently active */
#define IPCAN_FLAG_HOMING    0x40u  /* homing move in progress */
#define IPCAN_FLAG_DRIVER_FAULT 0x80u /* stepper driver reported a fault (latched with ESTOP until CLEAR) */

/* ACK results */
enum {
    IPCAN_RES_OK       = 0,
    IPCAN_RES_BAD_ARG  = 1,
    IPCAN_RES_BUSY     = 2,  /* axis moving */
    IPCAN_RES_DISABLED = 3,  /* driver disabled or a latched flag is set */
    IPCAN_RES_UNKNOWN  = 4,  /* unknown opcode */
};

/* Little-endian helpers */
static inline void ipcan_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static inline void ipcan_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static inline uint16_t ipcan_get_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}
static inline uint32_t ipcan_get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

#endif /* INSTAPROBE_CAN_H */
