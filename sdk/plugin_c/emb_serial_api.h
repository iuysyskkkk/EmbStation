/*
 * EmbStation Host Capability Interface: Serial / UART ("emb.serial" v1)
 * Required manifest permission: "serial.client"
 */
#ifndef EMB_SERIAL_API_H
#define EMB_SERIAL_API_H

#include <stddef.h>
#include <stdint.h>

#define EMB_SERIAL_INTERFACE_NAME "emb.serial"
#define EMB_SERIAL_API_VERSION    1u

#ifdef __cplusplus
extern "C" {
#endif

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
} emb_serial_callbacks_v1_t;

typedef struct {
    uint32_t version;
    uint32_t struct_size;

    void (*set_callbacks)(void *serial_ctx,
                          const emb_serial_callbacks_v1_t *callbacks,
                          void *user_ctx);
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
} emb_serial_v1_t;

#ifdef __cplusplus
}
#endif

#endif /* EMB_SERIAL_API_H */
