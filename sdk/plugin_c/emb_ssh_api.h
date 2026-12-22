/*
 * EmbStation Host Capability Interface: SSH / SFTP ("emb.ssh" v1)
 * Required manifest permission: "ssh.client"
 */
#ifndef EMB_SSH_API_H
#define EMB_SSH_API_H

#include <stddef.h>
#include <stdint.h>

#define EMB_SSH_INTERFACE_NAME "emb.ssh"
#define EMB_SSH_API_VERSION    1u

#ifdef __cplusplus
extern "C" {
#endif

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
} emb_ssh_callbacks_v1_t;

typedef struct {
    uint32_t version;
    uint32_t struct_size;

    void (*set_callbacks)(void *ssh_ctx,
                          const emb_ssh_callbacks_v1_t *callbacks,
                          void *user_ctx);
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
} emb_ssh_v1_t;

#ifdef __cplusplus
}
#endif

#endif /* EMB_SSH_API_H */
