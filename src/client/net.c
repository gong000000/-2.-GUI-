/*
 * RetroTalk - net.c
 * 접속 스레드, 수신 스레드, 스레드 안전한 프레임 송신.
 */
#include "client.h"

#include "util.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static void post_event(rt_app_t *app, rt_net_event_kind_t kind, const char *msg)
{
    rt_net_event_t *ev = g_new0(rt_net_event_t, 1);
    ev->kind = kind;
    ev->app = app;
    if (msg) {
        g_strlcpy(ev->message, msg, sizeof(ev->message));
    }
    g_idle_add(rt_net_event_cb, ev);
}

int rt_client_send_frame(rt_app_t *app, uint8_t type, const rt_pb_t *payload)
{
    if (!app || !atomic_load(&app->connected)) return -1;
    pthread_mutex_lock(&app->send_lock);
    int fd = app->fd;
    int rc = -1;
    if (fd >= 0 && atomic_load(&app->connected)) {
        rc = rt_send_frame(fd, type, payload);
        if (rc != 0) {
            atomic_store(&app->connected, 0);
            shutdown(fd, SHUT_RDWR);
        }
    }
    pthread_mutex_unlock(&app->send_lock);
    return rc;
}

int rt_client_send_fields(rt_app_t *app, uint8_t type,
                          const char **fields, int count)
{
    rt_pb_t b;
    rt_pb_init(&b);
    for (int i = 0; i < count; ++i) {
        if (rt_pb_add_str(&b, fields[i] ? fields[i] : "") != 0) {
            rt_pb_free(&b);
            return -1;
        }
    }
    int rc = rt_client_send_frame(app, type, &b);
    rt_pb_free(&b);
    return rc;
}

int rt_client_send_file_chunk(rt_app_t *app, uint8_t type,
                              uint32_t transfer_id, uint64_t offset,
                              const void *data, uint32_t data_len)
{
    rt_pb_t b;
    rt_pb_init(&b);
    if (rt_pb_add_u32(&b, transfer_id) != 0 ||
        rt_pb_add_u64(&b, offset) != 0 ||
        rt_pb_add_u32(&b, data_len) != 0 ||
        rt_pb_add_bytes(&b, data, data_len) != 0) {
        rt_pb_free(&b);
        return -1;
    }
    int rc = rt_client_send_frame(app, type, &b);
    rt_pb_free(&b);
    return rc;
}

static void *reader_thread(void *arg)
{
    rt_app_t *app = arg;
    while (!atomic_load(&app->quitting)) {
        uint8_t type = 0;
        uint8_t *payload = NULL;
        uint32_t len = 0;
        int rc = rt_recv_frame(app->fd, &type, &payload, &len);
        if (rc == RT_RECV_TIMEOUT) {
            continue;
        }
        if (rc != RT_RECV_OK) {
            break;
        }
        rt_net_event_t *ev = g_new0(rt_net_event_t, 1);
        ev->kind = RT_NET_FRAME;
        ev->app = app;
        ev->type = type;
        ev->payload = payload;
        ev->len = len;
        g_idle_add(rt_net_event_cb, ev);
    }
    if (!atomic_load(&app->quitting)) {
        post_event(app, RT_NET_DISCONNECTED, "서버와의 연결이 끊어졌습니다.");
    }
    return NULL;
}

static int connect_tcp(const char *host, int port)
{
    char portstr[16];
    snprintf(portstr, sizeof(portstr), "%d", port);

    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    int gai = getaddrinfo(host, portstr, &hints, &res);
    if (gai != 0) {
        return -1;
    }

    int fd = -1;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            continue;
        }
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static void *connect_thread(void *arg)
{
    rt_auth_req_t *req = arg;
    rt_app_t *app = req->app;
    int fd = connect_tcp(req->host, req->port);
    if (fd < 0) {
        char msg[256];
        snprintf(msg, sizeof(msg), "서버에 접속할 수 없습니다: %s:%d",
                 req->host, req->port);
        post_event(app, RT_NET_CONNECT_FAILED, msg);
        atomic_store(&app->connecting, 0);
        g_free(req);
        return NULL;
    }

    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof(one));

    pthread_mutex_lock(&app->send_lock);
    app->fd = fd;
    atomic_store(&app->connected, 1);
    pthread_mutex_unlock(&app->send_lock);

    if (pthread_create(&app->reader, NULL, reader_thread, app) != 0) {
        rt_client_disconnect(app);
        post_event(app, RT_NET_CONNECT_FAILED, "수신 스레드를 만들 수 없습니다.");
        atomic_store(&app->connecting, 0);
        g_free(req);
        return NULL;
    }
    pthread_detach(app->reader);

    int rc;
    if (req->is_register) {
        const char *fields[3] = {req->username, req->password, req->nickname};
        rc = rt_client_send_fields(app, RT_C2S_REGISTER, fields, 3);
    } else {
        const char *fields[2] = {req->username, req->password};
        rc = rt_client_send_fields(app, RT_C2S_LOGIN, fields, 2);
    }

    if (rc != 0) {
        rt_client_disconnect(app);
        post_event(app, RT_NET_CONNECT_FAILED, "로그인 요청을 보낼 수 없습니다.");
    } else {
        post_event(app, RT_NET_CONNECTED, "RetroNet 인증 중...");
    }

    atomic_store(&app->connecting, 0);
    g_free(req);
    return NULL;
}

void rt_net_connect_async(rt_app_t *app, rt_auth_req_t *req)
{
    if (!app || !req) return;
    if (atomic_load(&app->connecting) || atomic_load(&app->connected)) {
        g_free(req);
        return;
    }
    if (atomic_load(&app->quitting)) {
        g_free(req);
        return;
    }
    atomic_store(&app->connecting, 1);
    if (pthread_create(&app->connector, NULL, connect_thread, req) != 0) {
        atomic_store(&app->connecting, 0);
        post_event(app, RT_NET_CONNECT_FAILED, "접속 스레드를 만들 수 없습니다.");
        g_free(req);
        return;
    }
    pthread_detach(app->connector);
}

void rt_client_disconnect(rt_app_t *app)
{
    if (!app) return;
    atomic_store(&app->connected, 0);
    atomic_store(&app->connecting, 0);

    pthread_mutex_lock(&app->send_lock);
    int fd = app->fd;
    app->fd = -1;
    pthread_mutex_unlock(&app->send_lock);

    if (fd >= 0) {
        shutdown(fd, SHUT_RDWR);
        close(fd);
    }
}
