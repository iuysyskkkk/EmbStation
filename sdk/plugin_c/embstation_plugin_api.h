/*
 * EmbStation Pure C-ABI Tool Plugin Backend Interface (Zero Qt Dependency)
 * Compatible with single-file static EmbStation.exe via LoadLibraryW.
 *
 * UI control calls use lightweight UTF-8 JSON (invoke / emit_ui_event),
 * while host-managed hardware/transport capabilities are injected via
 * permission-gated C vtables so plugins stay thin and driver-free:
 *   - "scope.sink"    -> host->scope_sink  (high-frequency Wave Scope batch sink)
 *   - "ble.client"    -> host->ble         (WinRT BLE scan + GATT channel + link presets)
 *   - "serial.client" -> host->serial      (COM port enum + async UART I/O + DTR/RTS)
 *   - "jlink.client"  -> host->jlink       (shared JLinkSessionHub RTT Up/Down channel)
 *   - "ssh.client"    -> host->ssh         (Windows ConPTY OpenSSH + SFTP client)
 */
#ifndef EMBSTATION_PLUGIN_API_H
#define EMBSTATION_PLUGIN_API_H

#include <stddef.h>
#include <stdint.h>
#include "embstation_codec_api.h"

#define EMB_TOOL_PLUGIN_API_VERSION 3u

#ifdef __cplusplus
extern "C" {
#endif

/* ── Optional Host Capability: BLE GATT Channel ("ble.client" permission) ── */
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
    /* Called after a full write() payload (possibly multi-chunk) finishes or fails */
    void (*on_write_complete)(void *user_ctx,
                              int ok,
                              const char *err_utf8);
} emb_ble_callbacks_t;

typedef struct {
    void (*set_callbacks)(void *ble_ctx,
                          const emb_ble_callbacks_t *callbacks,
                          void *user_ctx);
    int  (*scan_start)(void *ble_ctx);
    void (*scan_stop)(void *ble_ctx);
    /* Connect to target MAC, discover service_uuid, resolve write_uuid & notify_uuid, enable CCCD.
     * UUIDs accept 16-bit ("FFE0" / "0xFFE0") or full 128-bit strings.
     * auto_reconnect != 0 automatically retries on link loss (e.g. Bootloader reboot during OTA). */
    int  (*connect_channel)(void *ble_ctx,
                            const char *mac_utf8,
                            const char *service_uuid_utf8,
                            const char *write_uuid_utf8,
                            const char *notify_uuid_utf8,
                            int auto_reconnect);
    void (*disconnect)(void *ble_ctx);
    /* Automatically splits payload into min(MTU-3, 244)-byte chunks and paces writes. */
    int  (*write)(void *ble_ctx,
                  const uint8_t *data,
                  uint32_t len,
                  int with_response);
    /* preset_utf8: "Default" | "Throughput" | "Balanced" | "Power" */
    int  (*request_conn_preset)(void *ble_ctx, const char *preset_utf8);
    /* Writes compact JSON snapshot of current BLE state, MTU, interval, PHY, and workbench hint. */
    int32_t (*get_state_json)(void *ble_ctx, char *out_json, size_t out_cap);
} emb_ble_host_vtable_t;

/* ── Optional Host Capability: Serial / UART ("serial.client" permission) ── */
typedef struct {
    /* state_utf8: "Closed" | "Open" | "Error" */
    void (*on_state_changed)(void *user_ctx,
                             const char *state_utf8,
                             const char *info_json_utf8);
    void (*on_rx)(void *user_ctx,
                  const uint8_t *data,
                  uint32_t len);
    void (*on_error)(void *user_ctx,
                     const char *err_utf8);
} emb_serial_callbacks_t;

typedef struct {
    void (*set_callbacks)(void *serial_ctx,
                          const emb_serial_callbacks_t *callbacks,
                          void *user_ctx);
    /* Writes JSON array of available serial ports: [{portName, description, manufacturer, vid, pid}] */
    int32_t (*list_ports_json)(void *serial_ctx, char *out_json, size_t out_cap);
    /* parity: 0=None, 1=Even, 2=Odd; stop_bits: 1|2; flow_control: 0=None, 1=RTS/CTS, 2=XON/XOFF */
    int  (*open)(void *serial_ctx,
                 const char *port_name_utf8,
                 int baud_rate,
                 int data_bits,
                 int parity,
                 int stop_bits,
                 int flow_control);
    void (*close)(void *serial_ctx);
    int  (*write)(void *serial_ctx, const uint8_t *data, uint32_t len);
    /* dtr / rts: -1 = unchanged, 0 = low, 1 = high */
    int  (*set_dtr_rts)(void *serial_ctx, int dtr, int rts);
    int32_t (*get_state_json)(void *serial_ctx, char *out_json, size_t out_cap);
} emb_serial_host_vtable_t;

/* ── Optional Host Capability: Shared J-Link RTT ("jlink.client" permission) ── */
typedef struct {
    void (*on_state_changed)(void *user_ctx,
                             int connected,
                             const char *info_json_utf8);
    void (*on_rx)(void *user_ctx,
                  const uint8_t *data,
                  uint32_t len);
    void (*on_info)(void *user_ctx, const char *msg_utf8);
    void (*on_error)(void *user_ctx, const char *err_utf8);
} emb_jlink_callbacks_t;

typedef struct {
    void (*set_callbacks)(void *jlink_ctx,
                          const emb_jlink_callbacks_t *callbacks,
                          void *user_ctx);
    /* Shares EmbStation's JLinkSessionHub (coexists with Serial/RTT, Wave Scope, and Ozone). */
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
} emb_jlink_host_vtable_t;

/* ── Optional Host Capability: SSH / SFTP ("ssh.client" permission) ── */
typedef struct {
    /* state_utf8: "Disconnected" | "Connecting" | "Authenticating" | "Connected" | "Error" */
    void (*on_state_changed)(void *user_ctx,
                             const char *state_utf8,
                             const char *info_json_utf8);
    void (*on_rx)(void *user_ctx,
                  const uint8_t *data,
                  uint32_t len);
    /* SFTP event JSON: {event:"connected"|"entries"|"transfer"|"error", ...} */
    void (*on_sftp_event)(void *user_ctx,
                          const char *event_json_utf8);
} emb_ssh_callbacks_t;

typedef struct {
    void (*set_callbacks)(void *ssh_ctx,
                          const emb_ssh_callbacks_t *callbacks,
                          void *user_ctx);
    /* params_json_utf8: {"host":"...","port":22,"username":"root","password":"...","privateKeyPath":""} */
    int  (*connect_ssh)(void *ssh_ctx, const char *params_json_utf8);
    void (*disconnect_ssh)(void *ssh_ctx);
    int  (*send_ssh)(void *ssh_ctx, const uint8_t *data, uint32_t len);
    int  (*connect_sftp)(void *ssh_ctx, const char *params_json_utf8);
    void (*disconnect_sftp)(void *ssh_ctx);
    int  (*sftp_list)(void *ssh_ctx, const char *remote_path_utf8);
    int  (*sftp_upload)(void *ssh_ctx, const char *local_path_utf8);
    int  (*sftp_download)(void *ssh_ctx,
                          const char *remote_name_utf8,
                          int is_dir,
                          const char *local_dest_dir_utf8);
    int32_t (*get_state_json)(void *ssh_ctx, char *out_json, size_t out_cap);
} emb_ssh_host_vtable_t;

/* Host-provided callbacks invoked by the plugin DLL (thread-safe: host marshals to UI thread). */
typedef struct {
    /* Update the plugin's sidebar status subtitle and green active indicator dot */
    void (*set_status)(void *host_ctx, const char *status_utf8, int is_active);

    /* Push an asynchronous JSON event to the plugin's QML page (backend.eventReceived(topic, payload)) */
    void (*emit_ui_event)(void *host_ctx, const char *topic_utf8, const char *payload_json_utf8);

    /* level: 0 = info, 1 = warning, 2 = error */
    void (*log_message)(void *host_ctx, uint8_t level, const char *msg_utf8);

    /* Optional high-frequency Wave Scope sink (non-NULL iff plugin declares "scope.sink" permission) */
    const emb_scope_sink_vtable_t *scope_sink;
    void *scope_sink_ctx;

    /* Optional host BLE GATT client (non-NULL iff plugin declares "ble.client" permission) */
    const emb_ble_host_vtable_t *ble;
    void *ble_ctx;

    /* Optional host Serial/UART client (non-NULL iff plugin declares "serial.client" permission) */
    const emb_serial_host_vtable_t *serial;
    void *serial_ctx;

    /* Optional host shared J-Link RTT client (non-NULL iff plugin declares "jlink.client" permission) */
    const emb_jlink_host_vtable_t *jlink;
    void *jlink_ctx;

    /* Optional host SSH / SFTP client (non-NULL iff plugin declares "ssh.client" permission) */
    const emb_ssh_host_vtable_t *ssh;
    void *ssh_ctx;
} emb_tool_host_vtable_t;

typedef void *emb_tool_handle_t;

typedef struct {
    uint32_t api_version; /* Must be EMB_TOOL_PLUGIN_API_VERSION */
    const char *id;       /* Must match manifest.json "id" */

    emb_tool_handle_t (*create)(const emb_tool_host_vtable_t *host, void *host_ctx);
    void (*on_activated)(emb_tool_handle_t handle);
    void (*on_deactivated)(emb_tool_handle_t handle);

    /* Synchronous JSON RPC called from QML via backend.invoke(method, argsJson).
     * Returns number of UTF-8 bytes written (excluding NUL), or negative on error. */
    int32_t (*invoke)(emb_tool_handle_t handle,
                      const char *method_utf8,
                      const char *args_json_utf8,
                      char *out_json,
                      size_t out_cap);

    void (*destroy)(emb_tool_handle_t handle);
} emb_tool_plugin_t;

/* DLL entry point exported as: extern "C" __declspec(dllexport) const emb_tool_plugin_t *embstation_get_tool_plugin(void); */
typedef const emb_tool_plugin_t *(*emb_get_tool_plugin_fn)(void);

#ifdef __cplusplus
}
#endif

#endif /* EMBSTATION_PLUGIN_API_H */
