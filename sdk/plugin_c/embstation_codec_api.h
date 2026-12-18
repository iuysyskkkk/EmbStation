/*
 * EmbStation Pure C-ABI Protocol Codec Plugin Interface (Zero Qt Dependency)
 * Compatible with both dynamic and single-file static EmbStation.exe via LoadLibraryW.
 */
#ifndef EMBSTATION_CODEC_API_H
#define EMBSTATION_CODEC_API_H

#include <stddef.h>
#include <stdint.h>

#define EMB_CODEC_API_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *id;            /* Unique codec ID, e.g. "acme.can_motor_v2" */
    const char *display_name;  /* Display name in Wave Scope protocol selector */
    const char *summary;       /* One-line protocol description */
    uint32_t    api_version;   /* Must equal EMB_CODEC_API_VERSION */
} emb_codec_info_t;

typedef struct {
    void (*configure_schema_json)(void *host_ctx, uint8_t stream_id, const char *json_utf8);
    void (*push_batch)(void *host_ctx,
                       uint8_t stream_id,
                       const double *timestamps_sec,
                       const double *values_row_major,
                       uint32_t frame_count,
                       uint16_t channel_count);
    void (*push_marker)(void *host_ctx, double timestamp_sec, uint8_t level, const char *label_utf8);
    void (*report_error)(void *host_ctx, uint32_t crc_errors, uint32_t dropped_frames);
} emb_scope_sink_vtable_t;

typedef void *emb_codec_handle_t;

typedef struct {
    emb_codec_info_t info;
    emb_codec_handle_t (*create)(const emb_scope_sink_vtable_t *sink, void *host_ctx);
    void (*reset)(emb_codec_handle_t handle);
    void (*feed)(emb_codec_handle_t handle, const uint8_t *bytes, size_t len, double host_now_sec);
    int32_t (*encode_command)(emb_codec_handle_t handle, uint16_t cmd_id,
                              double value, uint8_t *out_buf, size_t out_cap);
    void (*destroy)(emb_codec_handle_t handle);
} emb_codec_plugin_t;

/* Required DLL export: __declspec(dllexport) const emb_codec_plugin_t* embstation_get_codec_plugin(void); */
typedef const emb_codec_plugin_t *(*emb_get_codec_plugin_fn)(void);

#ifdef __cplusplus
}
#endif

#endif /* EMBSTATION_CODEC_API_H */
