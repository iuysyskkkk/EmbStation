/*
 * EmbStation Host Capability Interface: Shared J-Link RTT ("emb.jlink" v1)
 * Required manifest permission: "jlink.client"
 */
#ifndef EMB_JLINK_API_H
#define EMB_JLINK_API_H

#include <stddef.h>
#include <stdint.h>

#define EMB_JLINK_INTERFACE_NAME "emb.jlink"
#define EMB_JLINK_API_VERSION    1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_state_changed)(void *user_ctx,
                             int connected,
                             const char *info_json_utf8);
    void (*on_rx)(void *user_ctx,
                  const uint8_t *data,
                  uint32_t len);
    void (*on_info)(void *user_ctx, const char *msg_utf8);
    void (*on_error)(void *user_ctx, const char *err_utf8);
} emb_jlink_callbacks_v1_t;

typedef struct {
    uint32_t version;
    uint32_t struct_size;

    void (*set_callbacks)(void *jlink_ctx,
                          const emb_jlink_callbacks_v1_t *callbacks,
                          void *user_ctx);
    int  (*open_rtt)(void *jlink_ctx,
                     const char *device_utf8,
                     const char *iface_utf8,
                     int speed_khz,
                     int up_channel,
                     int down_channel,
                     const char *rtt_addr_utf8);
    void (*close)(void *jlink_ctx);
    int  (*write_rtt)(void *jlink_ctx, const uint8_t *data, uint32_t len);
    int32_t (*get_state_json)(void *jlink_ctx, char *out_json, size_t out_cap);
} emb_jlink_v1_t;

#ifdef __cplusplus
}
#endif

#endif /* EMB_JLINK_API_H */
