/*
 * EmbStation Host Capability Interface: Wave Scope Sink ("emb.scope" v1)
 * Required manifest permission: "scope.sink"
 */
#ifndef EMB_SCOPE_API_H
#define EMB_SCOPE_API_H

#include <stddef.h>
#include <stdint.h>

#define EMB_SCOPE_INTERFACE_NAME "emb.scope"
#define EMB_SCOPE_API_VERSION    1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t version;
    uint32_t struct_size;

    void (*configure_schema_json)(void *scope_ctx, uint8_t stream_id, const char *json_utf8);
    void (*push_batch)(void *scope_ctx,
                       uint8_t stream_id,
                       const double *timestamps_sec,
                       const double *values_row_major,
                       uint32_t frame_count,
                       uint16_t channel_count);
    void (*push_marker)(void *scope_ctx, double timestamp_sec, uint8_t level, const char *label_utf8);
    void (*report_error)(void *scope_ctx, uint32_t crc_errors, uint32_t dropped_frames);
} emb_scope_v1_t;

#ifdef __cplusplus
}
#endif

#endif /* EMB_SCOPE_API_H */
