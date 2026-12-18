/*
 * Minimal Zero-Qt-Dependency Pure C-ABI Protocol Codec DLL Example.
 * Build with MSVC (no Qt needed!):
 *   cl /nologo /O2 /LD /I..\..\plugin_c sample_codec.c /Fe:sample_codec.dll
 *
 * Frame format decoded by this sample:
 *   [0x7E][float32 LE ch0][float32 LE ch1][0x7F]  (10 bytes total)
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "embstation_codec_api.h"

typedef struct {
    const emb_scope_sink_vtable_t *sink;
    void *host_ctx;
    uint8_t buf[4096];
    size_t buf_len;
    int schema_sent;
} sample_ctx_t;

static emb_codec_handle_t sample_create(const emb_scope_sink_vtable_t *sink, void *host_ctx)
{
    sample_ctx_t *ctx = (sample_ctx_t *)calloc(1, sizeof(sample_ctx_t));
    if (!ctx) return NULL;
    ctx->sink = sink;
    ctx->host_ctx = host_ctx;
    return ctx;
}

static void sample_reset(emb_codec_handle_t handle)
{
    sample_ctx_t *ctx = (sample_ctx_t *)handle;
    if (!ctx) return;
    ctx->buf_len = 0;
    ctx->schema_sent = 0;
}

static void sample_feed(emb_codec_handle_t handle, const uint8_t *bytes, size_t len, double host_now_sec)
{
    sample_ctx_t *ctx = (sample_ctx_t *)handle;
    if (!ctx || !ctx->sink || !bytes || len == 0) return;

    if (!ctx->schema_sent && ctx->sink->configure_schema_json) {
        ctx->schema_sent = 1;
        ctx->sink->configure_schema_json(
            ctx->host_ctx, 0,
            "{\"name\":\"Native_C_Codec\",\"mode\":\"periodic\",\"ch\":["
            "{\"n\":\"Native_X\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"V\",\"g\":\"Native DLL\"},"
            "{\"n\":\"Native_Y\",\"kind\":\"analog\",\"t\":\"f32\",\"u\":\"A\",\"g\":\"Native DLL\"}]}");
    }

    if (ctx->buf_len + len > sizeof(ctx->buf)) {
        ctx->buf_len = 0;
    }
    if (len <= sizeof(ctx->buf)) {
        memcpy(ctx->buf + ctx->buf_len, bytes, len);
        ctx->buf_len += len;
    }

    size_t pos = 0;
    while (pos + 10 <= ctx->buf_len) {
        if (ctx->buf[pos] != 0x7Eu || ctx->buf[pos + 9] != 0x7Fu) {
            pos++;
            continue;
        }
        float f0 = 0.0f, f1 = 0.0f;
        memcpy(&f0, ctx->buf + pos + 1, 4);
        memcpy(&f1, ctx->buf + pos + 5, 4);

        double ts[1] = { host_now_sec };
        double vals[2] = { (double)f0, (double)f1 };
        ctx->sink->push_batch(ctx->host_ctx, 0, ts, vals, 1, 2);
        pos += 10;
    }

    if (pos > 0) {
        memmove(ctx->buf, ctx->buf + pos, ctx->buf_len - pos);
        ctx->buf_len -= pos;
    }
}

static void sample_destroy(emb_codec_handle_t handle)
{
    free(handle);
}

static const emb_codec_plugin_t kPlugin = {
    {
        "sample.native_c_7e",
        "Sample Native C DLL (7E..7F)",
        "Pure C-ABI DLL example: [7E][f32][f32][7F]",
        EMB_CODEC_API_VERSION
    },
    sample_create,
    sample_reset,
    sample_feed,
    NULL,
    sample_destroy
};

#ifdef _WIN32
__declspec(dllexport)
#endif
const emb_codec_plugin_t *embstation_get_codec_plugin(void)
{
    return &kPlugin;
}
