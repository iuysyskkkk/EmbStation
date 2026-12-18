/*
 * EmbPlot Unified Telemetry Protocol — Header-Only C99 Firmware SDK
 * Zero dynamic allocation (no malloc), suitable for STM32 / ESP32 / RISC-V / DSP MCUs.
 *
 * Frame layout (Little-Endian, 8-byte natural-aligned header):
 *   [0xAA][0x55][type:u8][flags:u8][seq:u16][len:u16][payload:len][crc16_modbus:0/2B]
 *
 * Usage:
 *   static void my_uart_write(const uint8_t *data, size_t len, void *user) { ... }
 *   ep_ctx_t ep;
 *   ep_init(&ep, my_uart_write, NULL, 1); // with_crc = 1
 *   ep_send_schema(&ep, 0, "{\"name\":\"FOC\",\"fs\":10000,\"ch\":[{\"n\":\"Id\",\"t\":\"f32\",\"g\":\"Cur\"}]}");
 *   float vals[2] = { id, iq };
 *   ep_send_uniform_f32(&ep, 0, vals, 2, 1, 1, micros(), 0);
 */
#ifndef EMBPLOT_H
#define EMBPLOT_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EP_MAGIC0           0xAAu
#define EP_MAGIC1           0x55u
#define EP_HEADER_SIZE      8u

/* Message Types */
#define EP_MSG_SYNC         0x00u
#define EP_MSG_DATA_UNIFORM 0x01u
#define EP_MSG_DATA_MIXED   0x02u
#define EP_MSG_SCHEMA       0x03u
#define EP_MSG_MARKER       0x04u
#define EP_MSG_CMD          0x05u
#define EP_MSG_ACK          0x06u

/* Flags */
#define EP_FLAG_HAS_CRC       0x01u
#define EP_FLAG_HAS_TS        0x02u
#define EP_FLAG_TS_64B        0x04u
#define EP_FLAG_PER_SAMPLE_TS 0x08u

/* Data Types */
#define EP_DTYPE_I8         0x00u
#define EP_DTYPE_U8         0x01u
#define EP_DTYPE_I16        0x02u
#define EP_DTYPE_U16        0x03u
#define EP_DTYPE_I32        0x04u
#define EP_DTYPE_U32        0x05u
#define EP_DTYPE_F32        0x06u
#define EP_DTYPE_F64        0x07u

/* Marker Levels */
#define EP_LEVEL_INFO       0x00u
#define EP_LEVEL_WARN       0x01u
#define EP_LEVEL_FAULT      0x02u

typedef void (*ep_write_fn)(const uint8_t *data, size_t len, void *user);

typedef struct {
    ep_write_fn write_cb;
    void       *user;
    uint16_t    seq;
    uint8_t     with_crc;
} ep_ctx_t;

static inline void ep_init(ep_ctx_t *ctx, ep_write_fn write_cb, void *user, uint8_t with_crc)
{
    ctx->write_cb = write_cb;
    ctx->user     = user;
    ctx->seq      = 0u;
    ctx->with_crc = with_crc ? 1u : 0u;
}

static inline void ep_put_u16_le(uint8_t *dst, uint16_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static inline void ep_put_u32_le(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline uint16_t ep_crc16_modbus_update(uint16_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x0001u)
                crc = (uint16_t)((crc >> 1) ^ 0xA001u);
            else
                crc = (uint16_t)(crc >> 1);
        }
    }
    return crc;
}

static inline void ep_send_frame_parts(ep_ctx_t *ctx,
                                       uint8_t msg_type,
                                       uint8_t flags,
                                       const uint8_t *p1, size_t l1,
                                       const uint8_t *p2, size_t l2)
{
    if (!ctx || !ctx->write_cb)
        return;

    const uint16_t total_len = (uint16_t)(l1 + l2);
    if (ctx->with_crc)
        flags |= EP_FLAG_HAS_CRC;

    uint8_t hdr[EP_HEADER_SIZE];
    hdr[0] = EP_MAGIC0;
    hdr[1] = EP_MAGIC1;
    hdr[2] = msg_type;
    hdr[3] = flags;
    ep_put_u16_le(hdr + 4, ctx->seq++);
    ep_put_u16_le(hdr + 6, total_len);

    ctx->write_cb(hdr, EP_HEADER_SIZE, ctx->user);
    if (p1 && l1 > 0u)
        ctx->write_cb(p1, l1, ctx->user);
    if (p2 && l2 > 0u)
        ctx->write_cb(p2, l2, ctx->user);

    if (flags & EP_FLAG_HAS_CRC) {
        uint16_t crc = 0xFFFFu;
        crc = ep_crc16_modbus_update(crc, hdr, EP_HEADER_SIZE);
        if (p1 && l1 > 0u)
            crc = ep_crc16_modbus_update(crc, p1, l1);
        if (p2 && l2 > 0u)
            crc = ep_crc16_modbus_update(crc, p2, l2);
        uint8_t tail[2];
        ep_put_u16_le(tail, crc);
        ctx->write_cb(tail, 2u, ctx->user);
    }
}

/* Send UTF-8 JSON Schema for a stream (periodic or event, analog/logic/state) */
static inline void ep_send_schema(ep_ctx_t *ctx, uint8_t stream_id, const char *utf8_json)
{
    if (!utf8_json)
        return;
    const size_t jlen = strlen(utf8_json);
    uint8_t sub[4];
    sub[0] = stream_id;
    sub[1] = 0u;
    ep_put_u16_le(sub + 2, (uint16_t)jlen);
    ep_send_frame_parts(ctx, EP_MSG_SCHEMA, 0u, sub, 4u, (const uint8_t *)utf8_json, jlen);
}

/* Send periodic uniform float32 samples (single sample or batch of sample_count samples) */
static inline void ep_send_uniform_f32(ep_ctx_t *ctx,
                                       uint8_t stream_id,
                                       const float *values_row_major,
                                       uint8_t ch_count,
                                       uint8_t sample_count,
                                       uint8_t has_ts,
                                       uint32_t t0_us,
                                       uint32_t dt_us)
{
    uint8_t sub[12];
    size_t sub_len = 4u;
    sub[0] = stream_id;
    sub[1] = EP_DTYPE_F32;
    sub[2] = ch_count;
    sub[3] = sample_count;

    uint8_t flags = 0u;
    if (has_ts) {
        flags |= EP_FLAG_HAS_TS;
        ep_put_u32_le(sub + sub_len, t0_us);
        sub_len += 4u;
        if (sample_count > 1u) {
            ep_put_u32_le(sub + sub_len, dt_us);
            sub_len += 4u;
        }
    }

    const size_t data_bytes = (size_t)ch_count * (size_t)sample_count * sizeof(float);
    ep_send_frame_parts(ctx, EP_MSG_DATA_UNIFORM, flags, sub, sub_len, (const uint8_t *)values_row_major, data_bytes);
}

/* Send periodic uniform int16 samples */
static inline void ep_send_uniform_i16(ep_ctx_t *ctx,
                                       uint8_t stream_id,
                                       const int16_t *values_row_major,
                                       uint8_t ch_count,
                                       uint8_t sample_count,
                                       uint8_t has_ts,
                                       uint32_t t0_us,
                                       uint32_t dt_us)
{
    uint8_t sub[12];
    size_t sub_len = 4u;
    sub[0] = stream_id;
    sub[1] = EP_DTYPE_I16;
    sub[2] = ch_count;
    sub[3] = sample_count;

    uint8_t flags = 0u;
    if (has_ts) {
        flags |= EP_FLAG_HAS_TS;
        ep_put_u32_le(sub + sub_len, t0_us);
        sub_len += 4u;
        if (sample_count > 1u) {
            ep_put_u32_le(sub + sub_len, dt_us);
            sub_len += 4u;
        }
    }

    const size_t data_bytes = (size_t)ch_count * (size_t)sample_count * sizeof(int16_t);
    ep_send_frame_parts(ctx, EP_MSG_DATA_UNIFORM, flags, sub, sub_len, (const uint8_t *)values_row_major, data_bytes);
}

/* Send a single event-driven packed struct (ideal for GPIO logic bitfields + FSM state on edge change) */
static inline void ep_send_mixed_event_single(ep_ctx_t *ctx,
                                              uint8_t stream_id,
                                              uint32_t ts_us,
                                              const void *record,
                                              uint16_t record_size)
{
    uint8_t sub[8];
    sub[0] = stream_id;
    sub[1] = 1u;
    ep_put_u16_le(sub + 2, record_size);
    ep_put_u32_le(sub + 4, ts_us);
    ep_send_frame_parts(ctx, EP_MSG_DATA_MIXED, EP_FLAG_HAS_TS | EP_FLAG_PER_SAMPLE_TS,
                        sub, 8u, (const uint8_t *)record, record_size);
}

/* Send a timeline event marker (vertical line + label on all plots) */
static inline void ep_send_marker(ep_ctx_t *ctx, uint32_t ts_us, uint8_t level, const char *label_utf8)
{
    const size_t tlen = label_utf8 ? strlen(label_utf8) : 0u;
    uint8_t sub[7];
    ep_put_u32_le(sub, ts_us);
    sub[4] = level;
    ep_put_u16_le(sub + 5, (uint16_t)tlen);
    ep_send_frame_parts(ctx, EP_MSG_MARKER, EP_FLAG_HAS_TS, sub, 7u, (const uint8_t *)label_utf8, tlen);
}

#ifdef __cplusplus
}
#endif

#endif /* EMBPLOT_H */
