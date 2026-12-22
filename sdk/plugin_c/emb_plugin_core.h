/*
 * EmbStation Plugin Core C-ABI (Zero Qt Dependency)
 *
 * Design:
 *   - Core ABI stays minimal and stable (version 1).
 *   - Optional host capabilities (BLE, Serial, J-Link RTT, SSH/SFTP, Wave Scope)
 *     live in independent headers with independent version numbers, obtained at
 *     runtime via host->query_interface(host_ctx, name, version, &iface_ctx).
 */
#ifndef EMB_PLUGIN_CORE_H
#define EMB_PLUGIN_CORE_H

#include <stddef.h>
#include <stdint.h>

#define EMB_PLUGIN_CORE_API_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t struct_size;

    /* Update the plugin's sidebar status subtitle and green active indicator dot */
    void (*set_status)(void *host_ctx, const char *status_utf8, int is_active);

    /* Push an asynchronous JSON event to the plugin's QML page (backend.eventReceived(topic, payload)) */
    void (*emit_ui_event)(void *host_ctx, const char *topic_utf8, const char *payload_json_utf8);

    /* level: 0 = info, 1 = warning, 2 = error */
    void (*log_message)(void *host_ctx, uint8_t level, const char *msg_utf8);

    /* Dynamically query a permission-gated host capability interface by name & version.
     * Examples: "emb.ble", "emb.serial", "emb.jlink", "emb.ssh", "emb.scope".
     * Returns NULL if permission is not declared in manifest.json or version is unsupported. */
    const void *(*query_interface)(void *host_ctx,
                                   const char *interface_name,
                                   uint32_t version,
                                   void **out_iface_ctx);
} emb_tool_host_vtable_t;

typedef void *emb_tool_handle_t;

typedef struct {
    uint32_t api_version; /* Must be EMB_PLUGIN_CORE_API_VERSION */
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

/* DLL entry point exported as:
 *   extern "C" __declspec(dllexport) const emb_tool_plugin_t *embstation_get_tool_plugin(void); */
typedef const emb_tool_plugin_t *(*emb_get_tool_plugin_fn)(void);

#ifdef __cplusplus
}
#endif

#endif /* EMB_PLUGIN_CORE_H */
