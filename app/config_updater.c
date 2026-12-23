// Copyright (c) 2024, Weston Blieden
// SPDX-License-Identifier: BSD-3-Clause

/**
 * ACAP parameter bridge for the WireGuard userspace VPN: mirrors the ACAP
 * parameters to CONFIG_FILE and supervises wireguard-userspace, fully restarting
 * it on any change (debounced 300 ms) so its ports are cleanly released.
 */

#include <axsdk/axparameter.h>
#include <errno.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#include "param_lines.h"

#define APP_NAME "wireguardconfig"
#define CONFIG_FILE "/usr/local/packages/wireguardconfig/config.txt"
#define PUBLIC_KEY_FILE "/usr/local/packages/wireguardconfig/public_key"
#define WG_BINARY "/usr/local/packages/wireguardconfig/lib/wireguard-userspace"
/* Localhost port for the settings fallback HTTP server. Must be unique per ACAP:
 * several of these VPN apps can run on the same device at once, and a shared
 * port would make one app's reverseProxy hit another app's server. Registry:
 * Tailscale 2201, ZeroTier 2202, WireGuard 2203, OpenVPN 2204. */
#define HTTP_PORT 2203

/* Owner-only from creation; fchmod also tightens a file left by an older build. */
static FILE *fopen_private(const char *path, const char *mode) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0)
        return NULL;
    if (fchmod(fd, 0600) < 0) {
        int saved_errno = errno;
        close(fd);
        errno = saved_errno;
        return NULL;
    }
    FILE *f = fdopen(fd, mode);
    if (!f)
        close(fd);
    return f;
}

static pid_t wg_pid = -1;
static guint reload_timer_id = 0;

/* ── cached config (updated in-place from callback value args) ─────────────── */

static char *cfg_private_key = NULL;
static char *cfg_listen_port = NULL;
static char *cfg_endpoint = NULL;
static char *cfg_peer_pub_key = NULL;
static char *cfg_preshared_key = NULL;
static char *cfg_allowed_ips = NULL;
static char *cfg_client_ip = NULL;
static char *cfg_http_proxy_port = NULL;
static char *cfg_socks5_port = NULL;
static char *cfg_forward_ports = NULL;
static char *cfg_mtu = NULL;
static char *cfg_local_forwards = NULL;

static void cache_set(char **field, const char *value) {
    if (!value)
        return;
    free(*field);
    *field = strdup(value);
}

static const char *cache_get(char **field, const char *fallback) {
    return (*field && **field) ? *field : fallback;
}

/* In-place upgrades don't always register new manifest params (param.cgi then
 * rejects the whole save); ax_parameter_add fails harmlessly if it exists. */
static void ensure_param(AXParameter *handle, const char *name, const char *def, const char *type) {
    GError *err = NULL;
    if (!ax_parameter_add(handle, name, def, type, &err)) {
        if (err)
            g_error_free(err);
        err = NULL;
        gchar *value = NULL;
        if (!ax_parameter_get(handle, name, &value, &err)) {
            syslog(LOG_WARNING, "setting %s is missing: %s", name, err ? err->message : "unknown");
            if (err)
                g_error_free(err);
        }
        g_free(value);
    }
}

/* ── child process management ─────────────────────────────────────────────── */

static void stop_proxy(void) {
    if (wg_pid <= 0)
        return;

    /* The child leads its own process group; signal the whole group so
     * helper processes never orphan. */
    kill(-wg_pid, SIGTERM);
    kill(wg_pid, SIGTERM);

    /* Poll for up to 3 s so we never block the glib main loop forever. */
    for (int i = 0; i < 30; i++) {
        int status;
        if (waitpid(wg_pid, &status, WNOHANG) == wg_pid) {
            kill(-wg_pid, SIGKILL);
            wg_pid = -1;
            return;
        }
        usleep(100000);
    }

    syslog(LOG_WARNING, "wireguard-userspace did not exit in 3 s, sending SIGKILL");
    kill(-wg_pid, SIGKILL);
    kill(wg_pid, SIGKILL);
    waitpid(wg_pid, NULL, 0);
    wg_pid = -1;
}

static void start_proxy(void) {
    stop_proxy();
    pid_t pid = fork();
    if (pid < 0) {
        syslog(LOG_ERR, "fork failed: %s", strerror(errno));
        return;
    }
    if (pid == 0) {
        setpgid(0, 0);
        execl(WG_BINARY, "wireguard-userspace", CONFIG_FILE, NULL);
        syslog(LOG_ERR, "execl %s failed: %s", WG_BINARY, strerror(errno));
        _exit(1);
    }
    setpgid(pid, pid); /* race-free: also set from the parent */
    wg_pid = pid;
    syslog(LOG_INFO, "wireguard-userspace started (pid %d)", wg_pid);
}

/* ── watchdog ─────────────────────────────────────────────────────────────── */

static gboolean watchdog_cb(gpointer G_GNUC_UNUSED data) {
    if (wg_pid > 0) {
        int status;
        pid_t ret = waitpid(wg_pid, &status, WNOHANG);
        if (ret == wg_pid) {
            syslog(LOG_WARNING, "wireguard-userspace exited (status %d), restarting", WEXITSTATUS(status));
            wg_pid = -1;
            start_proxy();
        }
    }
    return G_SOURCE_CONTINUE;
}

/* ── config file ──────────────────────────────────────────────────────────── */

/* Safe to call any time outside an axparameter callback. */
static void load_config_cache(AXParameter *handle) {
    GError *error = NULL;
    gchar *val = NULL;

    // clang-format off
#define LOAD(name, field) \
    val = NULL; error = NULL; \
    if (ax_parameter_get(handle, name, &val, &error)) { \
        free(field); field = val ? strdup(val) : strdup(""); \
        g_free(val); val = NULL; \
    } else { \
        syslog(LOG_WARNING, "ax_parameter_get %s failed: %s", name, \
               error ? error->message : "unknown"); \
        if (error) { g_error_free(error); error = NULL; } \
    }

    LOAD("PrivateKey",         cfg_private_key)
    LOAD("ListenPort",         cfg_listen_port)
    LOAD("Endpoint",           cfg_endpoint)
    LOAD("PeerPublicKey",      cfg_peer_pub_key)
    LOAD("PresharedKey",       cfg_preshared_key)
    LOAD("AllowedIPs",         cfg_allowed_ips)
    LOAD("ClientIP",           cfg_client_ip)
    LOAD("HTTPProxyPort",      cfg_http_proxy_port)
    LOAD("OutboundSOCKS5Port", cfg_socks5_port)
    LOAD("ForwardPorts",       cfg_forward_ports)
    LOAD("MTU",                cfg_mtu)
    LOAD("LocalForwards",      cfg_local_forwards)
#undef LOAD
    // clang-format on
}

static void write_config_file(void) {
    FILE *f = fopen_private(CONFIG_FILE, "w");
    if (!f) {
        syslog(LOG_ERR, "cannot open config file: %s", strerror(errno));
        return;
    }
    // clang-format off
    fprintf(f, "private_key=%s\n",         cache_get(&cfg_private_key,  ""));
    fprintf(f, "listen_port=%s\n",         cache_get(&cfg_listen_port,  "51820"));
    fprintf(f, "endpoint=%s\n",            cache_get(&cfg_endpoint,     ""));
    fprintf(f, "peer_public_key=%s\n",     cache_get(&cfg_peer_pub_key, ""));
    fprintf(f, "preshared_key=%s\n",       cache_get(&cfg_preshared_key, ""));
    fprintf(f, "allowed_ips=%s\n",         cache_get(&cfg_allowed_ips,  "0.0.0.0/0"));
    fprintf(f, "client_ip=%s\n",           cache_get(&cfg_client_ip,    "10.0.0.2/24"));
    fprintf(f, "http_proxy_port=%s\n",     cache_get(&cfg_http_proxy_port, "8080"));
    fprintf(f, "outbound_socks5_port=%s\n",cache_get(&cfg_socks5_port,  "1080"));
    fprintf(f, "forward_ports=%s\n",       cache_get(&cfg_forward_ports, "80,443,554"));
    fprintf(f, "mtu=%s\n",                 cache_get(&cfg_mtu,          "1420"));
    fprintf(f, "local_forwards=%s\n",      cache_get(&cfg_local_forwards, ""));
    // clang-format on
    fclose(f);
    syslog(LOG_INFO, "config updated (endpoint=%s)", cache_get(&cfg_endpoint, "(empty)"));
}

/* ── ACAP parameter callback ──────────────────────────────────────────────── */

static AXParameter *g_ax_handle = NULL;

static gboolean debounced_restart(gpointer G_GNUC_UNUSED data) {
    reload_timer_id = 0;

    /* The parameter write has completed by now, so re-read the authoritative values. */
    if (g_ax_handle) {
        load_config_cache(g_ax_handle);
    }

    write_config_file();
    syslog(LOG_INFO, "restarting wireguard-userspace with new config");
    stop_proxy();
    start_proxy();
    return G_SOURCE_REMOVE;
}

/* Secrets are never logged or returned by the settings API. */
static bool is_secret_param(const char *name) {
    return strcmp(name, "PrivateKey") == 0 || strcmp(name, "PresharedKey") == 0;
}

static void parameter_changed(const gchar *name, const gchar *value, gpointer G_GNUC_UNUSED handle_void_ptr) {
    /* Match on the last component only: the prefix casing varies by firmware. */
    const char *dot = strrchr(name, '.');
    const char *short_name = dot ? dot + 1 : name;

    /* axparameter fires this for every param on any save, so a secret here would be logged on each save. */
    const char *shown = value ? value : "(null)";
    if (value && is_secret_param(short_name))
        shown = *value ? "(set)" : "(empty)";
    syslog(LOG_INFO, "parameter changed: %s value=%s (raw name: %s)", short_name, shown, name);

    // clang-format off
    if      (strcmp(short_name, "PrivateKey")         == 0) cache_set(&cfg_private_key,      value);
    else if (strcmp(short_name, "ListenPort")         == 0) cache_set(&cfg_listen_port,      value);
    else if (strcmp(short_name, "Endpoint")           == 0) cache_set(&cfg_endpoint,         value);
    else if (strcmp(short_name, "PeerPublicKey")      == 0) cache_set(&cfg_peer_pub_key,     value);
    else if (strcmp(short_name, "PresharedKey")       == 0) cache_set(&cfg_preshared_key,    value);
    else if (strcmp(short_name, "AllowedIPs")         == 0) cache_set(&cfg_allowed_ips,      value);
    else if (strcmp(short_name, "ClientIP")           == 0) cache_set(&cfg_client_ip,        value);
    else if (strcmp(short_name, "HTTPProxyPort")      == 0) cache_set(&cfg_http_proxy_port,  value);
    else if (strcmp(short_name, "OutboundSOCKS5Port") == 0) cache_set(&cfg_socks5_port,      value);
    else if (strcmp(short_name, "ForwardPorts")       == 0) cache_set(&cfg_forward_ports,    value);
    else if (strcmp(short_name, "MTU")                == 0) cache_set(&cfg_mtu,             value);
    else if (strcmp(short_name, "LocalForwards")      == 0) cache_set(&cfg_local_forwards,  value);
    else syslog(LOG_WARNING, "unknown parameter: %s (raw: %s)", short_name, name);
    // clang-format on

    /* A save fires one callback per parameter; restart once, 300 ms after the last. */
    if (reload_timer_id)
        g_source_remove(reload_timer_id);
    reload_timer_id = g_timeout_add(300, debounced_restart, NULL);
}

/* ── settings fallback HTTP server (127.0.0.1:HTTP_PORT) ─────────────────────
 * GET/POST /api/settings for devices without /axis-cgi/param.cgi (e.g. NVRs). */

static const char *http_param_names[] = {
    "PrivateKey",
    "ListenPort",
    "Endpoint",
    "PeerPublicKey",
    "PresharedKey",
    "AllowedIPs",
    "ClientIP",
    "HTTPProxyPort",
    "OutboundSOCKS5Port",
    "ForwardPorts",
    "MTU",
    "LocalForwards"};

/* The setting's own constant name, NULL when there is no such setting. */
static const char *http_param_name(const char *name) {
    for (size_t i = 0; i < G_N_ELEMENTS(http_param_names); i++)
        if (strcmp(name, http_param_names[i]) == 0)
            return http_param_names[i];
    return NULL;
}

static void http_cache_set_by_name(const char *name, const char *value) {
    if (strcmp(name, "PrivateKey") == 0)
        cache_set(&cfg_private_key, value);
    else if (strcmp(name, "ListenPort") == 0)
        cache_set(&cfg_listen_port, value);
    else if (strcmp(name, "Endpoint") == 0)
        cache_set(&cfg_endpoint, value);
    else if (strcmp(name, "PeerPublicKey") == 0)
        cache_set(&cfg_peer_pub_key, value);
    else if (strcmp(name, "PresharedKey") == 0)
        cache_set(&cfg_preshared_key, value);
    else if (strcmp(name, "AllowedIPs") == 0)
        cache_set(&cfg_allowed_ips, value);
    else if (strcmp(name, "ClientIP") == 0)
        cache_set(&cfg_client_ip, value);
    else if (strcmp(name, "HTTPProxyPort") == 0)
        cache_set(&cfg_http_proxy_port, value);
    else if (strcmp(name, "OutboundSOCKS5Port") == 0)
        cache_set(&cfg_socks5_port, value);
    else if (strcmp(name, "ForwardPorts") == 0)
        cache_set(&cfg_forward_ports, value);
    else if (strcmp(name, "MTU") == 0)
        cache_set(&cfg_mtu, value);
    else if (strcmp(name, "LocalForwards") == 0)
        cache_set(&cfg_local_forwards, value);
}

static void http_json_append_escaped(GString *out, const char *s) {
    for (const char *p = s; *p; p++) {
        switch (*p) {
        case '"':
            g_string_append(out, "\\\"");
            break;
        case '\\':
            g_string_append(out, "\\\\");
            break;
        case '\n':
            g_string_append(out, "\\n");
            break;
        case '\r':
            g_string_append(out, "\\r");
            break;
        case '\t':
            g_string_append(out, "\\t");
            break;
        default:
            if ((unsigned char)*p < 0x20)
                g_string_append_printf(out, "\\u%04x", (unsigned char)*p);
            else
                g_string_append_c(out, *p);
        }
    }
}

static gchar *http_build_settings_json(void) {
    GString *out = g_string_new("{");
    for (size_t i = 0; i < G_N_ELEMENTS(http_param_names); i++) {
        gchar *val = NULL;
        GError *err = NULL;
        if (!g_ax_handle || !ax_parameter_get(g_ax_handle, http_param_names[i], &val, &err)) {
            if (err)
                g_error_free(err);
            val = g_strdup("");
        }
        if (i)
            g_string_append_c(out, ',');
        /* Secrets never leave the camera: report whether one is set, and for the
         * private key the public key wireguard-userspace derived from it. */
        if (is_secret_param(http_param_names[i])) {
            g_string_append_printf(
                out,
                "\"%s\":\"\",\"%sSet\":%s",
                http_param_names[i],
                http_param_names[i],
                (val && *val) ? "true" : "false");
            g_free(val);
            continue;
        }
        g_string_append_printf(out, "\"%s\":\"", http_param_names[i]);
        http_json_append_escaped(out, val ? val : "");
        g_string_append_c(out, '"');
        g_free(val);
    }
    gchar *pub = NULL;
    if (g_file_get_contents(PUBLIC_KEY_FILE, &pub, NULL, NULL))
        g_strstrip(pub);
    g_string_append(out, ",\"PublicKey\":\"");
    http_json_append_escaped(out, pub ? pub : "");
    g_string_append_c(out, '"');
    g_free(pub);
    g_string_append_c(out, '}');
    /* Copy out and fully free: g_string_free(out, FALSE) is inlined by newer glib
     * headers into g_string_free_and_steal(), absent on older runtimes. */
    gchar *json_result = g_strdup(out->str);
    g_string_free(out, TRUE);
    return json_result;
}

static gchar *http_url_decode(const char *s, size_t len) {
    GString *out = g_string_new(NULL);
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (c == '+') {
            g_string_append_c(out, ' ');
        } else if (c == '%' && i + 2 < len && g_ascii_isxdigit(s[i + 1]) && g_ascii_isxdigit(s[i + 2])) {
            int hi = g_ascii_xdigit_value(s[i + 1]);
            int lo = g_ascii_xdigit_value(s[i + 2]);
            g_string_append_c(out, (char)((hi << 4) | lo));
            i += 2;
        } else {
            g_string_append_c(out, c);
        }
    }
    gchar *decoded = g_strdup(out->str);
    g_string_free(out, TRUE);
    return decoded;
}

/* Standard base64 of 32 bytes: 43 characters and one "=". */
static gboolean is_wg_key(const char *text) {
    return strlen(text) == 44 && text[43] == '=' &&
           strspn(text, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/") == 43;
}

/* Apply a urlencoded body of Name=value pairs. Returns the number applied.
 * With check_only nothing is saved. *bad is set to the last parameter that is
 * invalid or could not be saved. */
static int http_apply_settings(const char *body, size_t len, gboolean check_only, const char **bad) {
    int applied = 0;
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || body[i] == '&') {
            size_t seg_len = i - start;
            if (seg_len > 0) {
                const char *seg = body + start;
                const char *eq = memchr(seg, '=', seg_len);
                if (eq) {
                    size_t nlen = (size_t)(eq - seg);
                    gchar *name = g_strndup(seg, nlen);
                    gchar *value = http_url_decode(eq + 1, seg_len - nlen - 1);
                    gchar *clean = param_lines_clean(value);
                    if (clean) {
                        g_free(value);
                        value = clean;
                    }
                    if (check_only) {
                        if (strcmp(name, "PresharedKey") == 0 && *value && !is_wg_key(value))
                            *bad = "PresharedKey";
                    } else if (http_param_name(name) && g_ax_handle) {
                        GError *err = NULL;
                        if (ax_parameter_set(g_ax_handle, name, value, TRUE, &err)) {
                            http_cache_set_by_name(name, value);
                            applied++;
                        } else {
                            syslog(LOG_WARNING, "http set %s failed: %s", name, err ? err->message : "unknown");
                            if (err)
                                g_error_free(err);
                            *bad = http_param_name(name);
                        }
                    }
                    g_free(name);
                    g_free(value);
                }
            }
            start = i + 1;
        }
    }
    return applied;
}

static size_t http_content_length(const char *hdr, size_t hlen) {
    const char *key = "content-length:";
    size_t klen = strlen(key);
    for (size_t i = 0; i + klen <= hlen; i++) {
        if (g_ascii_strncasecmp(hdr + i, key, klen) == 0) {
            i += klen;
            while (i < hlen && (hdr[i] == ' ' || hdr[i] == '\t'))
                i++;
            return (size_t)strtoul(hdr + i, NULL, 10);
        }
    }
    return 0;
}

/* Required on every POST. HTML forms cannot set custom headers, and a
 * cross-origin fetch that does needs a CORS preflight, which the camera's web
 * server rejects, so other sites cannot change settings with an admin's
 * session. */
#define ACTION_HEADER "X-WireGuard-Action"

static gboolean has_action_header(const char *headers, gsize length) {
    gchar *lower = g_ascii_strdown(headers, (gssize)length);
    gchar *wanted = g_ascii_strdown("\r\n" ACTION_HEADER ":", -1);
    gboolean found = strstr(lower, wanted) != NULL;
    g_free(wanted);
    g_free(lower);
    return found;
}

static void http_send(GOutputStream *out, const char *status, const char *ctype, const char *body) {
    gchar *resp = g_strdup_printf(
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
        "Connection: close\r\n\r\n%s",
        status,
        ctype,
        strlen(body),
        body);
    g_output_stream_write_all(out, resp, strlen(resp), NULL, NULL, NULL);
    g_free(resp);
}

static gboolean http_on_incoming(
    GSocketService *service G_GNUC_UNUSED,
    GSocketConnection *connection,
    GObject *source G_GNUC_UNUSED,
    gpointer user_data G_GNUC_UNUSED) {
    GInputStream *in = g_io_stream_get_input_stream(G_IO_STREAM(connection));
    GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(connection));

    GString *req = g_string_new(NULL);
    char buf[2048];
    int have_headers = 0;
    size_t header_end = 0, content_length = 0;

    while (1) {
        gssize n = g_input_stream_read(in, buf, sizeof(buf), NULL, NULL);
        if (n <= 0)
            break;
        g_string_append_len(req, buf, n);
        if (!have_headers) {
            char *p = g_strstr_len(req->str, req->len, "\r\n\r\n");
            if (p) {
                have_headers = 1;
                header_end = (size_t)(p - req->str) + 4;
                content_length = http_content_length(req->str, header_end);
            }
        }
        if (have_headers && req->len - header_end >= content_length)
            break;
        if (req->len > 262144)
            break;
    }

    int is_get = g_str_has_prefix(req->str, "GET ");
    int is_post = g_str_has_prefix(req->str, "POST ");
    int is_settings = 0;
    const char *sp1 = strchr(req->str, ' ');
    if (sp1) {
        const char *path = sp1 + 1;
        const char *sp2 = strchr(path, ' ');
        size_t plen = sp2 ? (size_t)(sp2 - path) : strlen(path);
        const char *q = memchr(path, '?', plen);
        size_t mlen = q ? (size_t)(q - path) : plen;
        if (mlen >= 8 && g_ascii_strncasecmp(path + mlen - 8, "settings", 8) == 0)
            is_settings = 1;
    }

    if (is_post && !has_action_header(req->str, (gsize)header_end)) {
        syslog(LOG_WARNING, "rejected POST without %s header", ACTION_HEADER);
        http_send(out, "403 Forbidden", "application/json", "{\"error\":\"missing " ACTION_HEADER " header\"}");
    } else if (is_settings && is_get) {
        gchar *json = http_build_settings_json();
        http_send(out, "200 OK", "application/json", json);
        g_free(json);
    } else if (is_settings && is_post) {
        const char *body = req->str + header_end;
        size_t body_len = req->len - header_end;
        if (body_len > content_length)
            body_len = content_length;
        const char *bad = NULL;
        http_apply_settings(body, body_len, TRUE, &bad);
        if (bad) {
            http_send(out, "400 Bad Request", "text/plain", "The preshared key must be 44 characters of base64");
        } else {
            int applied = http_apply_settings(body, body_len, FALSE, &bad);
            syslog(LOG_INFO, "settings http: applied %d parameter(s)", applied);
            if (reload_timer_id)
                g_source_remove(reload_timer_id);
            reload_timer_id = g_timeout_add(300, debounced_restart, NULL);
            if (bad) {
                gchar *message = g_strdup_printf("Could not save %s", bad);
                http_send(out, "500 Internal Server Error", "text/plain", message);
                g_free(message);
            } else {
                http_send(out, "200 OK", "text/plain", "OK");
            }
        }
    } else {
        http_send(out, "404 Not Found", "text/plain", "Not found");
    }

    g_string_free(req, TRUE);
    g_io_stream_close(G_IO_STREAM(connection), NULL, NULL);
    return TRUE;
}

static void http_server_start(void) {
    GError *err = NULL;
    GSocketService *service = g_socket_service_new();
    GInetAddress *addr = g_inet_address_new_from_string("127.0.0.1");
    GSocketAddress *saddr = g_inet_socket_address_new(addr, HTTP_PORT);
    if (!g_socket_listener_add_address(
            G_SOCKET_LISTENER(service), saddr, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, NULL, NULL, &err)) {
        syslog(LOG_WARNING, "settings http: bind 127.0.0.1:%d failed: %s", HTTP_PORT, err ? err->message : "unknown");
        if (err)
            g_error_free(err);
        g_object_unref(service);
    } else {
        g_signal_connect(service, "incoming", G_CALLBACK(http_on_incoming), NULL);
        g_socket_service_start(service);
        syslog(LOG_INFO, "settings http server on 127.0.0.1:%d", HTTP_PORT);
    }
    g_object_unref(addr);
    g_object_unref(saddr);
}

/* ── signal handler ───────────────────────────────────────────────────────── */

static gboolean signal_handler(gpointer loop) {
    syslog(LOG_INFO, "stopping");
    stop_proxy();
    g_main_loop_quit((GMainLoop *)loop);
    return G_SOURCE_REMOVE;
}

/* ── main ─────────────────────────────────────────────────────────────────── */

int main(void) {
    GError *error = NULL;

    openlog(APP_NAME, LOG_PID, LOG_USER);
    syslog(LOG_INFO, "starting");

    /* First, before a library installs GLib's signal handler: a stop that arrives
     * while the app starts (AXIS OS restarts it right after an install) waits for
     * the main loop. Added later, it was lost, and AXIS OS killed the app after 90 s. */
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    g_unix_signal_add(SIGTERM, signal_handler, loop);
    g_unix_signal_add(SIGINT, signal_handler, loop);

    AXParameter *handle = ax_parameter_new(APP_NAME, &error);
    if (!handle) {
        syslog(LOG_ERR, "ax_parameter_new: %s", error ? error->message : "unknown");
        if (error)
            g_error_free(error);
        return 1;
    }
    param_lines_watch(handle);
    g_ax_handle = handle;

    ensure_param(handle, "LocalForwards", "", "string");
    ensure_param(handle, "PresharedKey", "", "password");

    load_config_cache(handle);
    write_config_file();
    start_proxy();

    const char *params[] = {
        "PrivateKey",
        "ListenPort",
        "Endpoint",
        "PeerPublicKey",
        "PresharedKey",
        "AllowedIPs",
        "ClientIP",
        "HTTPProxyPort",
        "OutboundSOCKS5Port",
        "ForwardPorts",
        "MTU",
        "LocalForwards"};
    for (size_t i = 0; i < sizeof(params) / sizeof(params[0]); i++) {
        if (!param_lines_register(handle, params[i], parameter_changed, handle, &error)) {
            syslog(LOG_WARNING, "register callback %s: %s", params[i], error ? error->message : "unknown");
            if (error) {
                g_error_free(error);
                error = NULL;
            }
        }
    }

    g_timeout_add_seconds(60, watchdog_cb, NULL);

    http_server_start();

    syslog(LOG_INFO, "running — waiting for parameter changes");
    g_main_loop_run(loop);

    g_main_loop_unref(loop);
    ax_parameter_free(handle);
    return 0;
}
