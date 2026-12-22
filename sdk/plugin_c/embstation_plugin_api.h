/*
 * EmbStation Pure C-ABI Tool Plugin Backend Interface (Zero Qt Dependency)
 * Compatible with single-file static EmbStation.exe via LoadLibraryW.
 *
 * UI control calls use lightweight UTF-8 JSON (invoke / emit_ui_event),
 * while high-frequency telemetry plotting bypasses QML entirely via host->scope_sink->push_batch(),
 * and BLE GATT transport plugins reuse the host's native BLE stack via host->ble ("ble.client" permission).
 */
#ifndef EMBSTATION_PLUGIN_API_H
#define EMBSTATION_PLUGIN_API_H

#include <stddef.h>
#include <stdint.h>
#include "embstation_codec_api.h"

#define EMB_TOOL_PLUGIN_API_VERSION 2u

#ifdef __cplusplus
extern "C" {
#endif

/* ── v2 Optional Host Capability: BLE GATT Channel ("ble.client" permission) ── */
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
    /* Raw binary bytes received from the subscribed Notify/Indicate characteristic */
    void (*on_notify)(void *user_ctx,
                      const uint8_t *data,
                      uint32_t len);
    /* Fired after a write() submission finishes transmitting all MTU chunks (ok=1) or fails (ok=0) */
    void (*on_write_complete)(void *user_ctx,
                              int ok,
                              const char *error_utf8);
} emb_ble_callbacks_t;

typedef struct {
    void (*set_callbacks)(void *ble_ctx,
                          const emb_ble_callbacks_t *callbacks,
                          void *user_ctx);
    int (*scan_start)(void *ble_ctx);
    void (*scan_stop)(void *ble_ctx);
    /* Connect to a BLE peripheral and open a GATT Write/Notify stream channel.
     * UUIDs accept 16-bit ("FFE0" / "0xFFE0") or full 128-bit strings.
     * If auto_reconnect != 0, the host automatically reconnects and re-subscribes after target reboot/link loss. */
    int (*connect_channel)(void *ble_ctx,
                           const char *mac_utf8,
                           const char *service_uuid_utf8,
                           const char *write_uuid_utf8,
                           const char *notify_uuid_utf8,
                           int auto_reconnect);
    void (*disconnect)(void *ble_ctx);
    /* Transmit payload (automatically chunked to min(MTU-3, 244) and paced by host).
     * with_response: 1 = WriteWithResponse, 0 = WriteWithoutResponse (falls back if unsupported).
     * Returns 0 on queued, negative error code on failure. */
    int (*write)(void *ble_ctx,
                 const uint8_t *data,
                 uint32_t len,
                 int with_response);
    /* Request Windows WinRT preferred connection interval preset:
     * "Default" | "Throughput" | "Balanced" | "Power" */
    int (*request_conn_preset)(void *ble_ctx, const char *preset_utf8);
    /* Snapshot current BLE channel + link parameters + workbench active BLE hint as UTF-8 JSON. */
    int32_t (*get_state_json)(void *ble_ctx, char *out_json, size_t out_cap);
} emb_ble_host_vtable_t;

typedef struct {
    void (*set_status)(void *host_ctx, const char *status_utf8, int is_active);
    void (*emit_ui_event)(void *host_ctx, const char *topic_utf8, const char *payload_json_utf8);
    void (*log_message)(void *host_ctx, uint8_t level, const char *msg_utf8);
    /* Direct zero-serialization sink into EmbStation Wave Scope (nullable if permission not granted) */
    const emb_scope_sink_vtable_t *scope_sink;
    void *scope_sink_ctx;
    /* v2: Host-managed BLE GATT channel capability (nullable unless manifest declares "ble.client") */
    const emb_ble_host_vtable_t *ble;
    void *ble_ctx;
} emb_tool_host_vtable_t;

typedef void *emb_tool_handle_t;

typedef struct {
    uint32_t api_version; /* 1 (v1) or 2 (v2, EMB_TOOL_PLUGIN_API_VERSION) */
    const char *id;       /* Must match manifest.json id */

    emb_tool_handle_t (*create)(const emb_tool_host_vtable_t *host, void *host_ctx);
    void (*on_activated)(emb_tool_handle_t handle);
    void (*on_deactivated)(emb_tool_handle_t handle);

    /* Synchronous RPC from QML backend.invoke(method, argsJson) -> writes UTF-8 JSON into out_json.
     * Return bytes written (>= 0), or negative error code on failure. */
    int32_t (*invoke)(emb_tool_handle_t handle,
                      const char *method_utf8,
                      const char *args_json_utf8,
                      char *out_json,
                      size_t out_cap);

    void (*destroy)(emb_tool_handle_t handle);
} emb_tool_plugin_t;

/* Required DLL export: __declspec(dllexport) const emb_tool_plugin_t* embstation_get_tool_plugin(void); */
typedef const emb_tool_plugin_t *(*emb_get_tool_plugin_fn)(void);

#ifdef __cplusplus
}
#endif

#endif /* EMBSTATION_PLUGIN_API_H */
