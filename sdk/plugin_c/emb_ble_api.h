/*
 * EmbStation Host Capability Interface: BLE GATT Client ("emb.ble" v1)
 * Required manifest permission: "ble.client"
 */
#ifndef EMB_BLE_API_H
#define EMB_BLE_API_H

#include <stddef.h>
#include <stdint.h>

#define EMB_BLE_INTERFACE_NAME "emb.ble"
#define EMB_BLE_API_VERSION    1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*on_scan_device)(void *user_ctx,
                           const char *mac_utf8,
                           const char *name_utf8,
                           int rssi,
                           const char *adv_json_utf8);
    /* state_utf8: "Disconnected" | "Connecting" | "Discovering" | "Ready" | "Reconnecting" | "Error" */
    void (*on_state_changed)(void *user_ctx,
                             const char *state_utf8,
                             int mtu,
                             const char *link_json_utf8);
    void (*on_notify)(void *user_ctx,
                      const uint8_t *data,
                      uint32_t len);
    void (*on_write_complete)(void *user_ctx,
                              int ok,
                              const char *err_utf8);
} emb_ble_callbacks_v1_t;

typedef struct {
    uint32_t version;
    uint32_t struct_size;

    void (*set_callbacks)(void *ble_ctx,
                          const emb_ble_callbacks_v1_t *callbacks,
                          void *user_ctx);
    int  (*scan_start)(void *ble_ctx);
    void (*scan_stop)(void *ble_ctx);
    int  (*connect_channel)(void *ble_ctx,
                            const char *mac_utf8,
                            const char *service_uuid_utf8,
                            const char *write_uuid_utf8,
                            const char *notify_uuid_utf8,
                            int auto_reconnect);
    void (*disconnect)(void *ble_ctx);
    int  (*write)(void *ble_ctx,
                  const uint8_t *data,
                  uint32_t len,
                  int with_response);
    /* preset_utf8: "Default" | "Throughput" | "Balanced" | "Power" */
    int  (*request_conn_preset)(void *ble_ctx, const char *preset_utf8);
    int32_t (*get_state_json)(void *ble_ctx, char *out_json, size_t out_cap);
} emb_ble_v1_t;

#ifdef __cplusplus
}
#endif

#endif /* EMB_BLE_API_H */
