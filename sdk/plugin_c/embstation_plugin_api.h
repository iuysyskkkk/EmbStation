/*
 * EmbStation Pure C-ABI Tool Plugin Backend Interface (Zero Qt Dependency)
 * Compatible with single-file static EmbStation.exe via LoadLibraryW.
 *
 * UI control calls use lightweight UTF-8 JSON (invoke / emit_ui_event),
 * while high-frequency telemetry plotting bypasses QML entirely via host->scope_sink->push_batch().
 */
#ifndef EMBSTATION_PLUGIN_API_H
#define EMBSTATION_PLUGIN_API_H

#include <stddef.h>
#include <stdint.h>
#include "embstation_codec_api.h"

#define EMB_TOOL_PLUGIN_API_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void (*set_status)(void *host_ctx, const char *status_utf8, int is_active);
    void (*emit_ui_event)(void *host_ctx, const char *topic_utf8, const char *payload_json_utf8);
    void (*log_message)(void *host_ctx, uint8_t level, const char *msg_utf8);
    /* Direct zero-serialization sink into EmbStation Wave Scope (nullable if permission not granted) */
    const emb_scope_sink_vtable_t *scope_sink;
    void *scope_sink_ctx;
} emb_tool_host_vtable_t;

typedef void *emb_tool_handle_t;

typedef struct {
    uint32_t api_version; /* Must equal EMB_TOOL_PLUGIN_API_VERSION */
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
