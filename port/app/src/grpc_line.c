#include "grpc_line.h"

#include <nghttp2/nghttp2.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "sock.h"
#include "threads_vita.h"
#ifdef __vita__
#include <psp2/kernel/processmgr.h>
#define nap_ms(ms) sceKernelDelayThread((ms) * 1000)
#else
#define nap_ms(ms) usleep((ms) * 1000)
#endif

#define WAIT_MS 4                  // the most a message of the game's waits for the thread to look
#define STREAM_WINDOW (128 * 1024)
#define LINE_WINDOW (256 * 1024)
#define RECORD (16 * 1024)         // TLS hands over that much at a time
#define DETAIL sizeof(((GrpcEvent*)0)->detail)
#define STACK (512 * 1024)         // as the port's other threads with TLS

double grpc_now(void) {
#ifdef __vita__
  return (double)sceKernelGetProcessTimeWide() / 1e6;
#else
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
#endif
}

// ---- a queue between two threads, without a lock ----

enum { OPEN, SEND, SEND_LAST, SEND_NOT, SHUT, MESSAGE, ENDED };

typedef struct Node {
  _Atomic(struct Node*) next;
  struct Node* end;  // of OPEN: the ENDED its stream comes to, so that there is memory for that whatever happens
  int kind, stream, status;
  double at;
  size_t size;
  uint8_t data[];    // OPEN: the path and the bearer token; ENDED: the detail
} Node;

typedef struct {
  Node* first;  // the reader's: the one taken last, whose data is still in use
  Node* last;   // the writer's
} Queue;

static Node* node_new(int kind, int stream, size_t size) {  // NULL without memory
  Node* n = (Node*)calloc(1, sizeof *n + size);
  if (!n) return NULL;
  n->kind = kind;
  n->stream = stream;
  n->size = size;
  return n;
}

static int queue_make(Queue* q) { return (q->first = q->last = node_new(-1, 0, 0)) != NULL; }

static void queue_put(Queue* q, Node* n) {
  Node* before = q->last;
  q->last = n;
  atomic_store_explicit(&before->next, n, memory_order_release);
}

static Node* queue_take(Queue* q) {
  Node* n = atomic_load_explicit(&q->first->next, memory_order_acquire);
  if (!n) return NULL;
  free(q->first);
  return q->first = n;
}

static void queue_free(Queue* q) {
  if (!q->first) return;
  for (const Node* n; (n = queue_take(q));) free(n->end);
  free(q->first);
}

// ---- the line ----

typedef struct Out {
  struct Out* next;
  size_t size, sent;  // with the prefix
  uint8_t data[];
} Out;

typedef struct {
  int number;          // the game's; 0: free
  int32_t id;          // HTTP/2's
  Out *first, *last;
  int closing;         // no message follows what is there
  int held;            // nghttp2 waits to be told that there is more
  uint8_t head[5];
  size_t head_got, got, size;
  Node* message;       // the one coming in
  Node* end;
  size_t unread;       // bytes the server has been given no new window for
  int http, status;
  char detail[DETAIL], type[24];
} Stream;

struct GrpcLine {
  GrpcLineOptions o;
  char *host, *agent;
  pthread_t thread;
  atomic_int quit, over;
  atomic_int starved;  // there was no memory for something of the game's
  Queue asked, told;   // to the thread, from it
  int numbers;         // the game's thread alone
  atomic_size_t inbox, inbox_most;

  // The thread's own.
  Sock sock;
  SSL_CTX* tls_context;
  SSL* tls;
  BIO_METHOD* bio_method;
  nghttp2_session* h2;
  Stream streams[GRPC_STREAMS];
  uint8_t out[RECORD];
  size_t out_size, out_sent;
  const uint8_t* more;
  size_t more_size;
  int blocked;         // the socket takes nothing more for now
  double pinged;
  int ping_out;
  char lost[DETAIL];
  atomic_size_t h2_bytes, h2_most;
  atomic_int turns;
  char tls_name[48];
  atomic_int tls_named;
};

static void lose(GrpcLine* l, const char* why) {
  if (!l->lost[0]) snprintf(l->lost, sizeof l->lost, "%s", why);
}
void grpc_lose_here(GrpcLine* line, const char* why) { lose(line, why); }

static void starve(GrpcLine* l) { lose(l, "no memory"); }

// What nghttp2 cannot do for want of memory, it says once and never makes up for.
static int sure(GrpcLine* l, int error) {
  if (nghttp2_is_fatal(error)) lose(l, nghttp2_strerror(error));
  return error;
}

static Stream* by_number(GrpcLine* l, int number) {  // 0: a free one
  for (int i = 0; i < GRPC_STREAMS; ++i)
    if (l->streams[i].number == number) return &l->streams[i];
  return NULL;
}

static void tell(GrpcLine* l, Node* n) {
  const size_t held = atomic_fetch_add(&l->inbox, sizeof *n + n->size) + sizeof *n + n->size;
  if (held > atomic_load(&l->inbox_most)) atomic_store(&l->inbox_most, held);
  queue_put(&l->told, n);
}

static void stream_free(Stream* s) {
  for (Out* next; s->first; s->first = next) next = s->first->next, free(s->first);
  free(s->message), free(s->end);
  memset(s, 0, sizeof *s);
}

static void tell_end(GrpcLine* l, Node* n, int status, const char* detail) {
  n->status = status;
  n->at = grpc_now();
  snprintf((char*)n->data, n->size, "%s", detail);
  tell(l, n);
}

// The one end every stream comes to.
static void stream_over(GrpcLine* l, Stream* s, int status, const char* detail) {
  Node* n = s->end;
  s->end = NULL;
  if (s->id > 0) nghttp2_session_set_stream_user_data(l->h2, s->id, NULL);
  if (s->unread) sure(l, nghttp2_session_consume_connection(l->h2, s->unread));  // the others' share of the line
  stream_free(s);
  tell_end(l, n, status, detail);
}

static void put_out(GrpcLine* l, Stream* s, const void* message, size_t size) {
  Out* o = (Out*)malloc(sizeof *o + 5 + size);
  if (!o) { starve(l); return; }
  o->next = NULL;
  o->sent = 0;
  o->size = 5 + size;
  o->data[0] = 0;  // not compressed
  for (int i = 0; i < 4; ++i) o->data[1 + i] = (uint8_t)(size >> (24 - 8 * i));
  if (size) memcpy(o->data + 5, message, size);
  if (s->last) s->last->next = o;
  else s->first = o;
  s->last = o;
}

static void stream_go_on(GrpcLine* l, Stream* s) {
  if (!s->held) return;
  s->held = 0;
  sure(l, nghttp2_session_resume_data(l->h2, s->id));
}

void grpc_send_here(GrpcLine* l, int stream, const void* message, size_t size) {
  Stream* s = stream ? by_number(l, stream) : NULL;
  if (!s || s->closing) return;
  put_out(l, s, message, size);
  stream_go_on(l, s);
}

// ---- what nghttp2 asks and tells ----

static nghttp2_ssize on_wants_data(nghttp2_session* h2, int32_t id, uint8_t* to, size_t room, uint32_t* flags,
                                   nghttp2_data_source* source, void* user) {
  (void)source;
  GrpcLine* l = (GrpcLine*)user;
  Stream* s = (Stream*)nghttp2_session_get_stream_user_data(h2, id);
  if (!s) return NGHTTP2_ERR_TEMPORAL_CALLBACK_FAILURE;
  size_t n = 0;
  while (s->first && n < room) {
    Out* o = s->first;
    if (!o->sent && l->o.leaving) l->o.leaving(l->o.user, s->number, o->data + 5, o->size - 5, grpc_now());
    const size_t part = o->size - o->sent < room - n ? o->size - o->sent : room - n;
    memcpy(to + n, o->data + o->sent, part);
    n += part;
    if ((o->sent += part) < o->size) break;
    if (!(s->first = o->next)) s->last = NULL;
    free(o);
  }
  if (!s->first && s->closing) *flags |= NGHTTP2_DATA_FLAG_EOF;
  else if (!n) return s->held = 1, NGHTTP2_ERR_DEFERRED;
  return (nghttp2_ssize)n;
}

static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

static int on_header(nghttp2_session* h2, const nghttp2_frame* frame, const uint8_t* name, size_t name_size, const uint8_t* value,
                     size_t size, uint8_t flags, void* user) {
  (void)flags, (void)user;
  Stream* s = (Stream*)nghttp2_session_get_stream_user_data(h2, frame->hd.stream_id);
  if (!s) return 0;
#define IS(text) (name_size == sizeof text - 1 && !memcmp(name, text, sizeof text - 1))
  if (IS(":status")) s->http = atoi((const char*)value);  // nghttp2 ends every value with a 0
  else if (IS("grpc-status")) s->status = atoi((const char*)value);
  else if (IS("content-type")) snprintf(s->type, sizeof s->type, "%s", (const char*)value);
  else if (IS("grpc-message")) {
    size_t n = 0;
    for (size_t i = 0; i < size && n + 1 < sizeof s->detail; ++i) {
      const int high = value[i] == '%' && i + 2 < size ? hex(value[i + 1]) : -1, low = high >= 0 ? hex(value[i + 2]) : -1;
      s->detail[n++] = (char)(low >= 0 ? high * 16 + low : value[i]);
      if (low >= 0) i += 2;
    }
    s->detail[n] = 0;
  }
#undef IS
  return 0;
}

// gRPC over HTTP/2, "HTTP2 Transport Mapping": what an answer without a grpc-status means.
static int status_of_http(int http) {
  switch (http) {
    case 400: return GRPC_INTERNAL;
    case 401: return GRPC_UNAUTHENTICATED;
    case 403: return GRPC_PERMISSION_DENIED;
    case 404: return GRPC_UNIMPLEMENTED;
    case 429: case 502: case 503: case 504: return GRPC_UNAVAILABLE;
    default: return GRPC_UNKNOWN;
  }
}
static int status_of_reset(uint32_t code) {
  switch (code) {
    case NGHTTP2_REFUSED_STREAM: return GRPC_UNAVAILABLE;
    case NGHTTP2_CANCEL: return GRPC_CANCELLED;
    case NGHTTP2_ENHANCE_YOUR_CALM: return GRPC_RESOURCE_EXHAUSTED;
    case NGHTTP2_INADEQUATE_SECURITY: return GRPC_PERMISSION_DENIED;
    default: return GRPC_INTERNAL;
  }
}

static void answered(GrpcLine* l, Stream* s) {
  char text[DETAIL];
  if (s->status >= 0) snprintf(text, sizeof text, "%s", s->detail);
  else snprintf(text, sizeof text, "HTTP %d without a grpc-status", s->http);
  stream_over(l, s, s->status >= 0 ? s->status : s->http == 200 ? GRPC_UNKNOWN : status_of_http(s->http), text);
}

static void refuse(GrpcLine* l, Stream* s, int status, const char* why) {
  sure(l, nghttp2_submit_rst_stream(l->h2, NGHTTP2_FLAG_NONE, s->id, NGHTTP2_CANCEL));
  stream_over(l, s, status, why);
}

static int on_data(nghttp2_session* h2, uint8_t flags, int32_t id, const uint8_t* data, size_t size, void* user) {
  (void)flags;
  GrpcLine* l = (GrpcLine*)user;
  Stream* s = (Stream*)nghttp2_session_get_stream_user_data(h2, id);
  if (!s) return sure(l, nghttp2_session_consume_connection(h2, size)), 0;
  s->unread += size;
  while (size) {
    if (!s->message) {
      const size_t part = 5 - s->head_got < size ? 5 - s->head_got : size;
      memcpy(s->head + s->head_got, data, part);
      s->head_got += part, data += part, size -= part;
      if (s->head_got < 5) return 0;
      s->size = (size_t)s->head[1] << 24 | (size_t)s->head[2] << 16 | (size_t)s->head[3] << 8 | s->head[4];
      if (s->head[0]) return refuse(l, s, GRPC_INTERNAL, "a compressed message, which was not asked for"), 0;
      if (s->size > l->o.max_receive) return refuse(l, s, GRPC_RESOURCE_EXHAUSTED, "a message over the limit"), 0;
      s->message = node_new(MESSAGE, s->number, s->size);
      if (!s->message) return starve(l), NGHTTP2_ERR_CALLBACK_FAILURE;
      s->got = 0;
    }
    const size_t part = s->size - s->got < size ? s->size - s->got : size;
    memcpy(s->message->data + s->got, data, part);
    s->got += part, data += part, size -= part;
    if (s->got < s->size) return 0;
    Node* whole = s->message;
    s->message = NULL;
    s->head_got = 0;
    whole->at = grpc_now();
    if (l->o.arrived && l->o.arrived(l->o.user, s->number, whole->data, whole->size, whole->at)) free(whole);
    else tell(l, whole);
  }
  return 0;
}

static int on_frame(nghttp2_session* h2, const nghttp2_frame* frame, void* user) {
  GrpcLine* l = (GrpcLine*)user;
  if (frame->hd.type == NGHTTP2_PING && frame->hd.flags & NGHTTP2_FLAG_ACK) l->ping_out = 0;
  if (frame->hd.type != NGHTTP2_HEADERS && frame->hd.type != NGHTTP2_DATA) return 0;
  Stream* s = (Stream*)nghttp2_session_get_stream_user_data(h2, frame->hd.stream_id);
  if (!s) return 0;
  if (frame->hd.flags & NGHTTP2_FLAG_END_STREAM) {
    // A server that has said how it ended takes nothing more, though this side has not finished.
    if (nghttp2_session_get_stream_local_close(h2, s->id) == 0) sure(l, nghttp2_submit_rst_stream(h2, NGHTTP2_FLAG_NONE, s->id, NGHTTP2_NO_ERROR));
    answered(l, s);
  } else if (frame->hd.type == NGHTTP2_HEADERS && (s->http != 200 || strncmp(s->type, "application/grpc", 16))) {
    char why[DETAIL];
    snprintf(why, sizeof why, "not gRPC: HTTP %d, %s", s->http, s->type);
    refuse(l, s, s->http == 200 ? GRPC_UNKNOWN : status_of_http(s->http), why);
  }
  return 0;
}

static int on_closed(nghttp2_session* h2, int32_t id, uint32_t code, void* user) {
  Stream* s = (Stream*)nghttp2_session_get_stream_user_data(h2, id);
  if (!s) return 0;
  s->id = 0;  // it is not nghttp2's any more; what came of it is counted there
  char why[64];
  snprintf(why, sizeof why, "the stream was reset: %s", nghttp2_http2_strerror(code));
  stream_over((GrpcLine*)user, s, status_of_reset(code), why);
  return 0;
}

// A stream that could not begin any more: the server is going away.
static int on_not_sent(nghttp2_session* h2, const nghttp2_frame* frame, int error, void* user) {
  if (frame->hd.type != NGHTTP2_HEADERS) return 0;
  Stream* s = (Stream*)nghttp2_session_get_stream_user_data(h2, frame->hd.stream_id);
  if (!s) return 0;
  stream_over((GrpcLine*)user, s, GRPC_UNAVAILABLE, nghttp2_strerror(error));  // on_closed is still to come, and finds nobody
  return 0;
}

// ---- memory, counted ----

#define COUNT 16
static void counted(GrpcLine* l, size_t more, size_t less) {
  const size_t now = atomic_fetch_add(&l->h2_bytes, more - less) + more - less;
  if (now > atomic_load(&l->h2_most)) atomic_store(&l->h2_most, now);
}
static void* h2_malloc(size_t size, void* user) {
  uint8_t* p = (uint8_t*)malloc(size + COUNT);
  if (!p) return NULL;
  *(size_t*)p = size;
  counted((GrpcLine*)user, size, 0);
  return p + COUNT;
}
static void h2_free(void* at, void* user) {
  if (!at) return;
  uint8_t* p = (uint8_t*)at - COUNT;
  counted((GrpcLine*)user, 0, *(size_t*)p);
  free(p);
}
static void* h2_calloc(size_t n, size_t size, void* user) {
  void* p = h2_malloc(n * size, user);
  if (p) memset(p, 0, n * size);
  return p;
}
static void* h2_realloc(void* at, size_t size, void* user) {
  if (!at) return h2_malloc(size, user);
  uint8_t* p = (uint8_t*)at - COUNT;
  const size_t before = *(size_t*)p;
  if (!(p = (uint8_t*)realloc(p, size + COUNT))) return NULL;
  *(size_t*)p = size;
  counted((GrpcLine*)user, size, before);
  return p + COUNT;
}

// ---- TLS over the socket ----

static int bio_write(BIO* b, const char* data, int size) {
  BIO_clear_retry_flags(b);
  const int n = sock_write((Sock*)BIO_get_data(b), data, (size_t)size);
  if (n == SOCK_AGAIN) BIO_set_retry_write(b);
  return n >= 0 ? n : -1;
}
static int bio_read(BIO* b, char* data, int size) {
  BIO_clear_retry_flags(b);
  const int n = sock_read((Sock*)BIO_get_data(b), data, (size_t)size);
  if (n == SOCK_AGAIN) BIO_set_retry_read(b);
  return n >= 0 ? n : -1;
}
static long bio_control(BIO* b, int what, long number, void* pointer) { return (void)b, (void)number, (void)pointer, what == BIO_CTRL_FLUSH; }
static int bio_create(BIO* b) { return BIO_set_init(b, 1), 1; }

static void lose_tls(GrpcLine* l, const char* what) {
  char why[DETAIL];
  const long verified = l->tls ? SSL_get_verify_result(l->tls) : X509_V_OK;
  const unsigned long error = ERR_peek_error();
  const char* reason = error ? ERR_reason_error_string(error) : NULL;
  snprintf(why, sizeof why, "%s: %s", what, verified != X509_V_OK ? X509_verify_cert_error_string(verified) : reason ? reason : "closed");
  ERR_clear_error();
  lose(l, why);
}

static int late(GrpcLine* l, double by, const char* why) {
  if (atomic_load(&l->quit)) return lose(l, "closed"), 1;
  if (grpc_now() < by) return 0;
  return lose(l, why), 1;
}

static int tls_make(GrpcLine* l) {
  ERR_clear_error();
  X509_STORE* certificates = l->o.certificates();
  if (!certificates) return lose(l, "TLS: no certificates to check the server by"), 0;
  l->tls_context = SSL_CTX_new(TLS_client_method());
  l->bio_method = BIO_meth_new(BIO_TYPE_SOURCE_SINK, "sock");
  if (!l->tls_context || !l->bio_method || !(l->tls = SSL_new(l->tls_context))) return 0;
  SSL_CTX_set1_cert_store(l->tls_context, certificates);
  SSL_set_verify(l->tls, SSL_VERIFY_PEER, NULL);
  SSL_set_mode(l->tls, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER | SSL_MODE_RELEASE_BUFFERS);
  BIO_meth_set_write(l->bio_method, bio_write);
  BIO_meth_set_read(l->bio_method, bio_read);
  BIO_meth_set_ctrl(l->bio_method, bio_control);
  BIO_meth_set_create(l->bio_method, bio_create);
  BIO* bio = BIO_new(l->bio_method);
  if (!bio) return 0;
  BIO_set_data(bio, &l->sock);
  SSL_set_bio(l->tls, bio, bio);
  return SSL_set_min_proto_version(l->tls, TLS1_2_VERSION) && !SSL_set_alpn_protos(l->tls, (const unsigned char*)"\2h2", 3) &&
         SSL_set_tlsext_host_name(l->tls, l->host) && SSL_set1_host(l->tls, l->host);
}

static int tls_begin(GrpcLine* l, double by) {
  if (!tls_make(l)) return lose_tls(l, "TLS"), 0;
  for (;;) {
    ERR_clear_error();
    const int n = SSL_connect(l->tls);
    if (n == 1) break;
    const int why = SSL_get_error(l->tls, n);
    if (why != SSL_ERROR_WANT_READ && why != SSL_ERROR_WANT_WRITE) return lose_tls(l, "TLS"), 0;
    if (late(l, by, "TLS: no answer")) return 0;
    sock_wait(&l->sock, why == SSL_ERROR_WANT_WRITE, WAIT_MS);
  }
  const unsigned char* chosen = NULL;
  unsigned size = 0;
  SSL_get0_alpn_selected(l->tls, &chosen, &size);
  if (size != 2 || memcmp(chosen, "h2", 2)) return lose(l, "the server does not speak HTTP/2 here"), 0;
  snprintf(l->tls_name, sizeof l->tls_name, "%s %s", SSL_get_version(l->tls), SSL_get_cipher_name(l->tls));
  atomic_store(&l->tls_named, 1);
  return 1;
}

static int raw_read(GrpcLine* l, void* data, size_t size) {
  if (!l->tls) return sock_read(&l->sock, data, size);
  ERR_clear_error();
  const int n = SSL_read(l->tls, data, (int)size);
  if (n > 0) return n;
  const int why = SSL_get_error(l->tls, n);
  return why == SSL_ERROR_WANT_READ || why == SSL_ERROR_WANT_WRITE ? SOCK_AGAIN : why == SSL_ERROR_ZERO_RETURN ? SOCK_CLOSED : SOCK_FAILED;
}
static int raw_write(GrpcLine* l, const void* data, size_t size) {
  if (!l->tls) return sock_write(&l->sock, data, size);
  ERR_clear_error();
  const int n = SSL_write(l->tls, data, (int)size);
  if (n > 0) return n;
  const int why = SSL_get_error(l->tls, n);
  return why == SSL_ERROR_WANT_READ || why == SSL_ERROR_WANT_WRITE ? SOCK_AGAIN : SOCK_FAILED;
}

// ---- the thread ----

static int begin(GrpcLine* l) {
  const double by = grpc_now() + l->o.connect_sec;
  if (sock_connect(&l->sock, l->host, l->o.port, l->o.connect_sec)) return lose(l, atomic_load(&l->quit) ? "closed" : "no connection"), 0;
  for (int done; (done = sock_connected(&l->sock)) != 1;) {
    if (done == SOCK_FAILED) return lose(l, "no connection"), 0;
    if (late(l, by, "no answer")) return 0;
    sock_wait(&l->sock, 1, WAIT_MS);
  }
  if (l->o.certificates && !tls_begin(l, by)) return 0;

  nghttp2_session_callbacks* calls = NULL;
  nghttp2_option* option = NULL;
  int error = nghttp2_session_callbacks_new(&calls);
  if (!error) error = nghttp2_option_new(&option);
  if (!error) {
    nghttp2_session_callbacks_set_on_header_callback(calls, on_header);
    nghttp2_session_callbacks_set_on_data_chunk_recv_callback(calls, on_data);
    nghttp2_session_callbacks_set_on_frame_recv_callback(calls, on_frame);
    nghttp2_session_callbacks_set_on_stream_close_callback(calls, on_closed);
    nghttp2_session_callbacks_set_on_frame_not_send_callback(calls, on_not_sent);
    nghttp2_option_set_no_auto_window_update(option, 1);  // give_window: what nobody takes is not asked for
    nghttp2_mem memory = {l, h2_malloc, h2_free, h2_calloc, h2_realloc};
    error = nghttp2_session_client_new3(&l->h2, calls, l, option, &memory);
  }
  nghttp2_option_del(option);
  nghttp2_session_callbacks_del(calls);
  const nghttp2_settings_entry ours[] = {{NGHTTP2_SETTINGS_ENABLE_PUSH, 0},
                                         {NGHTTP2_SETTINGS_INITIAL_WINDOW_SIZE, STREAM_WINDOW},
                                         {NGHTTP2_SETTINGS_MAX_HEADER_LIST_SIZE, 16 * 1024}};
  if (!error) error = nghttp2_submit_settings(l->h2, NGHTTP2_FLAG_NONE, ours, sizeof ours / sizeof *ours);
  if (!error) error = nghttp2_session_set_local_window_size(l->h2, NGHTTP2_FLAG_NONE, 0, LINE_WINDOW);
  if (error) return lose(l, nghttp2_strerror(error)), 0;
  l->pinged = grpc_now();
  return 1;
}

static void begin_stream(GrpcLine* l, Node* asked) {
  Stream* s = by_number(l, 0);
  Node* end = asked->end;
  asked->end = NULL;
  if (!s || l->lost[0]) {
    tell_end(l, end, GRPC_UNAVAILABLE, l->lost[0] ? l->lost : "too many streams");
    return;
  }
  s->end = end;
  s->number = asked->stream;
  s->status = -1;
  const char* path = (const char*)asked->data;
  char authority[280], bearer[1024];
  snprintf(authority, sizeof authority, "%s:%d", l->host, l->o.port);
  if (l->o.port == 443 && l->o.certificates) snprintf(authority, sizeof authority, "%s", l->host);
  snprintf(bearer, sizeof bearer, "Bearer %s", path + strlen(path) + 1);
#define FIELD(name, value, flag) {(uint8_t*)name, (uint8_t*)(value), sizeof name - 1, strlen(value), flag}
  const nghttp2_nv fields[] = {
      FIELD(":method", "POST", 0), FIELD(":scheme", l->o.certificates ? "https" : "http", 0), FIELD(":path", path, 0),
      FIELD(":authority", authority, 0), FIELD("te", "trailers", 0), FIELD("content-type", "application/grpc", 0),
      FIELD("grpc-accept-encoding", "identity", 0), FIELD("user-agent", l->agent, 0),
      FIELD("authorization", bearer, NGHTTP2_NV_FLAG_NO_INDEX)};
#undef FIELD
  const nghttp2_data_provider2 body = {{0}, on_wants_data};
  s->id = nghttp2_submit_request2(l->h2, NULL, fields, sizeof fields / sizeof *fields, &body, s);
  if (s->id < 0) {
    const int error = s->id;
    s->id = 0;
    stream_over(l, s, GRPC_UNAVAILABLE, nghttp2_strerror(sure(l, error)));
  }
}

static int take_asked(GrpcLine* l) {
  int any = 0;
  if (atomic_load(&l->starved)) starve(l);
  for (Node* n; (n = queue_take(&l->asked)); any = 1) {
    Stream* s = n->kind == OPEN ? NULL : by_number(l, n->stream);
    if (n->kind == OPEN) begin_stream(l, n);
    else if (!s) continue;
    else if (n->kind == SHUT) refuse(l, s, GRPC_CANCELLED, "closed here");
    else if (n->kind == SEND_NOT) refuse(l, s, GRPC_RESOURCE_EXHAUSTED, "a message over the limit");
    else if (!s->closing) {
      put_out(l, s, n->data, n->size);
      s->closing = n->kind == SEND_LAST;
      stream_go_on(l, s);
    }
  }
  return any;
}

static void give_window(GrpcLine* l) {
  if (atomic_load(&l->inbox) >= l->o.inbox_most) return;
  for (int i = 0; i < GRPC_STREAMS; ++i) {
    Stream* s = &l->streams[i];
    if (!s->id || !s->unread) continue;
    sure(l, nghttp2_session_consume(l->h2, s->id, s->unread));
    s->unread = 0;
  }
}

// Small frames go out together, as one record of TLS.
static int write_out(GrpcLine* l) {
  int any = 0;
  l->blocked = 0;
  for (;;) {
    while (l->out_size < RECORD) {
      if (!l->more_size) {
        const nghttp2_ssize n = nghttp2_session_mem_send2(l->h2, &l->more);
        if (n < 0) return lose(l, nghttp2_strerror((int)n)), any;
        if (!n) break;
        l->more_size = (size_t)n;
      }
      const size_t part = l->more_size < RECORD - l->out_size ? l->more_size : RECORD - l->out_size;
      memcpy(l->out + l->out_size, l->more, part);
      l->out_size += part, l->more += part, l->more_size -= part;
    }
    if (!l->out_size) return any;
    const int n = raw_write(l, l->out + l->out_sent, l->out_size - l->out_sent);
    if (n == SOCK_AGAIN) return l->blocked = 1, any;
    if (n <= 0) return lose(l, "the connection broke while writing"), any;
    any = 1;
    if ((l->out_sent += (size_t)n) == l->out_size) l->out_sent = l->out_size = 0;
  }
}

static int read_in(GrpcLine* l) {
  uint8_t data[RECORD];
  int any = 0;
  for (int i = 0; i < 16; ++i) {  // then the other way has its turn
    const int n = raw_read(l, data, sizeof data);
    if (n == SOCK_AGAIN) return any;
    if (n <= 0) return lose(l, n ? "the connection broke" : "the server closed the connection"), any;
    any = 1;
    const nghttp2_ssize used = nghttp2_session_mem_recv2(l->h2, data, (size_t)n);
    if (used < 0) return lose(l, nghttp2_strerror((int)used)), any;
  }
  return any;
}

static void keep_alive(GrpcLine* l, double now) {
  if (l->ping_out && now - l->pinged > l->o.ping_wait_sec) lose(l, "no answer to a ping");
  if (l->ping_out || now - l->pinged < l->o.ping_sec) return;
  l->ping_out = 1;
  l->pinged = now;
  sure(l, nghttp2_submit_ping(l->h2, NGHTTP2_FLAG_NONE, NULL));
}

static void end(GrpcLine* l) {
  for (int i = 0; i < GRPC_STREAMS; ++i)
    if (l->streams[i].number) l->streams[i].id = 0, stream_over(l, &l->streams[i], GRPC_UNAVAILABLE, l->lost);
  nghttp2_session_del(l->h2);
  l->h2 = NULL;
  l->more_size = 0;
  SSL_free(l->tls);
  SSL_CTX_free(l->tls_context);
  BIO_meth_free(l->bio_method);
  l->tls = NULL;
  l->tls_context = NULL;
  l->bio_method = NULL;
  sock_close(&l->sock);
}

static void* run(void* user) {
  GrpcLine* l = (GrpcLine*)user;
  thread_be(PRIORITY_COVERS, CORE_HELPERS);  // a handshake is long work, and nobody hears or sees by it
  if (begin(l)) {
    thread_be(PRIORITY_LINE, CORE_HELPERS);
    while (!l->lost[0] && !atomic_load(&l->quit)) {
      atomic_fetch_add_explicit(&l->turns, 1, memory_order_relaxed);
      int any = take_asked(l);
      const double now = grpc_now();
      if (l->o.work) l->o.work(l->o.user, l, now);
      keep_alive(l, now);
      any |= read_in(l);
      give_window(l);
      if (!l->lost[0]) any |= write_out(l);
      if (!nghttp2_session_want_read(l->h2) && !nghttp2_session_want_write(l->h2)) lose(l, "the server goes away");
      if (!any && !l->lost[0]) sock_wait(&l->sock, l->blocked, WAIT_MS);
    }
    if (!l->lost[0]) {  // closed here: the server is told, as far as it goes at once, and has what was said last
      take_asked(l);
      write_out(l);
      nghttp2_session_terminate_session(l->h2, NGHTTP2_NO_ERROR);
      write_out(l);
      if (l->tls && !l->blocked) SSL_shutdown(l->tls);
      lose(l, "closed here");
    }
  }
  end(l);
  thread_be(PRIORITY_IDLE, CORE_HELPERS);
  // Whoever still opens a stream on it hears that it is gone.
  for (;;) {
    const int quit = atomic_load(&l->quit);
    take_asked(l);
    if (quit) break;
    nap_ms(WAIT_MS);
  }
  if (l->o.certificates) OPENSSL_thread_stop();
  atomic_store(&l->over, 1);
  return NULL;
}

// ---- the game's side ----

static char* copy(const char* s) {
  const size_t size = strlen(s) + 1;
  char* to = (char*)malloc(size);
  return to ? (char*)memcpy(to, s, size) : NULL;
}

static void line_free(GrpcLine* l) {
  queue_free(&l->asked);
  queue_free(&l->told);
  free(l->host), free(l->agent), free(l);
}

GrpcLine* grpc_line_open(const GrpcLineOptions* options) {
  GrpcLine* l = (GrpcLine*)calloc(1, sizeof *l);
  if (!l) return NULL;
  l->o = *options;
  sock_make(&l->sock);
  if (!(l->host = copy(options->host)) || !(l->agent = copy(options->user_agent)) || !queue_make(&l->asked) || !queue_make(&l->told)) return line_free(l), NULL;
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, STACK);
  const int failed = pthread_create(&l->thread, &attr, run, l);
  pthread_attr_destroy(&attr);
  if (failed) return line_free(l), NULL;
  return l;
}

void grpc_line_end(GrpcLine* l) {
  if (atomic_exchange(&l->quit, 1)) return;
  sock_stop(&l->sock);
}

int grpc_line_ended(const GrpcLine* l) { return atomic_load(&l->over); }

void grpc_line_close(GrpcLine* l) {
  if (!l) return;
  grpc_line_end(l);
  pthread_join(l->thread, NULL);
  line_free(l);
}

int grpc_stream_open(GrpcLine* l, const char* path, const char* bearer) {
  const size_t first = strlen(path) + 1, second = strlen(bearer) + 1;
  Node* n = node_new(OPEN, l->numbers + 1, first + second);
  Node* end = node_new(ENDED, l->numbers + 1, DETAIL);
  if (!n || !end) return free(n), free(end), 0;
  memcpy(n->data, path, first);
  memcpy(n->data + first, bearer, second);
  n->end = end;
  queue_put(&l->asked, n);
  return ++l->numbers;
}

static void ask(GrpcLine* l, int kind, int stream, const void* message, size_t size) {
  if (!stream) return;  // one that could not be opened
  Node* n = node_new(kind, stream, size);
  if (!n) { atomic_store(&l->starved, 1); return; }
  if (size) memcpy(n->data, message, size);
  queue_put(&l->asked, n);
}

void grpc_send(GrpcLine* l, int stream, const void* message, size_t size, int last) {
  if (size > l->o.max_send) ask(l, SEND_NOT, stream, NULL, 0);
  else ask(l, last ? SEND_LAST : SEND, stream, message, size);
}

void grpc_stream_close(GrpcLine* l, int stream) { ask(l, SHUT, stream, NULL, 0); }

int grpc_take(GrpcLine* l, GrpcEvent* out) {
  const Node* n = queue_take(&l->told);
  if (!n) return 0;
  atomic_fetch_sub(&l->inbox, sizeof *n + n->size);
  memset(out, 0, sizeof *out);
  out->stream = n->stream;
  out->at = n->at;
  if ((out->ended = n->kind == ENDED)) {
    out->status = n->status;
    memcpy(out->detail, n->data, sizeof out->detail);
    return 1;
  }
  out->data = n->data;
  out->size = n->size;
  return 1;
}

void grpc_line_stats(const GrpcLine* l, GrpcLineStats* out) {
  memset(out, 0, sizeof *out);
  out->h2_bytes = atomic_load(&l->h2_bytes);
  out->h2_most = atomic_load(&l->h2_most);
  out->inbox_bytes = atomic_load(&l->inbox);
  out->inbox_most = atomic_load(&l->inbox_most);
  out->turns = atomic_load(&l->turns);
  if (atomic_load(&l->tls_named)) memcpy(out->tls, l->tls_name, sizeof out->tls);
}

const char* grpc_code_of(int status, const char* detail) {
  switch (status) {
    case GRPC_UNAUTHENTICATED: return "AUTH_REQUIRED";
    case GRPC_PERMISSION_DENIED: return "BANNED";
    case GRPC_RESOURCE_EXHAUSTED: return "TOO_MANY_MESSAGES";
    case GRPC_UNIMPLEMENTED: return "NOT_AVAILABLE";
    case GRPC_UNAVAILABLE: if (!strcmp(detail, "AUTH_UNAVAILABLE")) return "AUTH_UNAVAILABLE"; break;
    default: break;
  }
  return "CONNECTION_LOST";
}
