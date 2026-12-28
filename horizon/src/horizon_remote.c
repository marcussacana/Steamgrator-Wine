/* Plays a game whose files stay on the PC, see proxy/library.cpp in Steamgrator-Switch. The SD wins over the
 * PC and gets all the writes. TODO: only ASCII names ignore case. Build without -include horizon.h. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifdef HORIZON_REMOTE_TEST
#include "remote_stub.h"
#else
#include <sys/iosupport.h>
#include <switch.h>
#endif

#define BLOCK      0x20000
#define BLOCKS     64
#define AHEAD      4            /* blocks per request when a file is read in order */
#define PATH_CAP   1024
#define FIND_PORT  8091
#define NET_MS     3000         /* an answer that takes longer: the connection is gone */
#define CONNECT_MS 2000
#define NONE       0xffffffffu

extern uint32_t horizon_path_identity( const char *path, const char *cwd );
extern void horizon_video_notice( const uint32_t *px );
extern void horizon_video_size( int *width, int *height );
extern uint32_t *horizon_notice_create( const char *title, const char *text, const char *fonts );

struct node
{
    const char *name;
    uint32_t parent, first, count;
    unsigned char dir, deleted, unsorted;
    uint64_t size;
    int64_t time;
};
static struct node *nodes;
static uint32_t node_count;
static char *tree_text;

static char root[PATH_CAP], deleted_path[PATH_CAP];  /* "/steamgrator/library/N/common/Game", no "sdmc:" */
static size_t root_len;
static unsigned int appid;
static const devoptab_t *base;
static devoptab_t dev;
static int active;

static int lower_cmp( const char *a, const char *b, size_t n )
{
    size_t i;
    for (i = 0; i < n; i++)
    {
        unsigned char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return x < y ? -1 : 1;
    }
    return a[n] ? 1 : 0;
}

static uint32_t find_child( uint32_t dir, const char *name, size_t len )
{
    uint32_t lo = nodes[dir].first, hi = lo + nodes[dir].count, i;

    if (nodes[dir].unsorted)
    {
        for (i = lo; i < hi; i++) if (!lower_cmp( nodes[i].name, name, len )) return i;
        return NONE;
    }
    while (lo < hi)
    {
        int c = lower_cmp( nodes[i = lo + (hi - lo) / 2].name, name, len );
        if (!c) return i;
        if (c < 0) lo = i + 1; else hi = i;
    }
    return NONE;
}

/* NONE also when the game deleted it. rel: "" or "/a/b" */
static uint32_t find_node( const char *rel )
{
    uint32_t n = 0;
    while (*rel == '/' && n != NONE)
    {
        const char *s = ++rel;
        while (*rel && *rel != '/') rel++;
        if (!nodes[n].dir) return NONE;
        n = find_child( n, s, rel - s );
        if (n != NONE && nodes[n].deleted) return NONE;
    }
    return n;
}

/* len: up to the last '/', 0 for the game's folder */
static uint32_t parent_node( const char *path, size_t len )
{
    const char *end = path + len;
    uint32_t n = 0;

    while (path < end && n != NONE)
    {
        const char *s = path;
        while (path < end && *path != '/') path++;
        n = nodes[n].dir ? find_child( n, s, path - s ) : NONE;
        if (path < end) path++;
    }
    return n;
}

/* One "D|F size time path" per line, tab separated, the children of a folder after it. */
static int load_tree( char *text )
{
    uint32_t count = 1, last_parent = 0;
    char *p, *nl, last_dir[PATH_CAP * 2] = "";
    size_t last_len = 0;

    for (p = text; (nl = strchr( p, '\n' )); p = nl + 1) count++;
    if (!(nodes = calloc( count, sizeof(*nodes) ))) return -1;
    nodes[0].name = "";
    nodes[0].dir = 1;
    node_count = 1;
    for (p = text; (nl = strchr( p, '\n' )); p = nl + 1)
    {
        struct node *n = &nodes[node_count];
        char *f[4], *slash;
        size_t len;
        int i;

        *nl = 0;
        for (i = 0, f[0] = p; i < 3; i++)
        {
            if (!(f[i + 1] = strchr( f[i], '\t' ))) return -1;
            *f[i + 1]++ = 0;
        }
        slash = strrchr( f[3], '/' );
        len = slash ? (size_t)(slash - f[3]) : 0;
        if (len >= sizeof(last_dir)) return -1;
        if (len != last_len || memcmp( last_dir, f[3], len ))
        {
            last_parent = parent_node( f[3], len );
            memcpy( last_dir, f[3], len );
            last_len = len;
            if (last_parent == NONE) return -1;
        }
        n->name = slash ? slash + 1 : f[3];
        n->dir = f[0][0] == 'D';
        n->size = strtoull( f[1], NULL, 10 );
        n->time = strtoll( f[2], NULL, 10 );
        n->parent = last_parent;
        if (!nodes[last_parent].count) nodes[last_parent].first = node_count;
        else if (nodes[last_parent].first + nodes[last_parent].count != node_count) return -1;
        else if (lower_cmp( nodes[node_count - 1].name, n->name, strlen( n->name ) ) >= 0) nodes[last_parent].unsorted = 1;
        nodes[last_parent].count++;
        node_count++;
    }
    tree_text = text;
    return 0;
}

static int node_path( uint32_t n, char *buf, size_t cap )
{
    size_t at = cap - 1, len;
    buf[at] = 0;
    for (; n; n = nodes[n].parent)
    {
        len = strlen( nodes[n].name );
        if (at < len + 1) return -1;
        at -= len;
        memcpy( buf + at, nodes[n].name, len );
        if (nodes[n].parent) buf[--at] = '/';
    }
    memmove( buf, buf + at, cap - at );
    return 0;
}

/* two for reads, one for the monitor thread */
struct conn { int fd; pthread_mutex_t lock; };
static struct conn conns[2] = { { -1, PTHREAD_MUTEX_INITIALIZER }, { -1, PTHREAD_MUTEX_INITIALIZER } };
static struct conn mon = { -1, PTHREAD_MUTEX_INITIALIZER };
static struct sockaddr_in pc;   /* state_lock */
static char last_err[32];

static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t state_cond = PTHREAD_COND_INITIALIZER;
static _Atomic int lost, stopping, gpu_closed;
static int gpu_users;

static int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime( CLOCK_MONOTONIC, &ts );
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void nap( int ms )
{
    struct timespec ts = { ms / 1000, ms % 1000 * 1000000 };
    nanosleep( &ts, NULL );
}

static int ready( int fd, short what, int64_t deadline )
{
    for (;;)
    {
        struct pollfd p = { fd, what, 0 };
        int64_t left = deadline - now_ms();
        int r;
        if (left <= 0 || stopping) return 0;
        r = poll( &p, 1, left > 200 ? 200 : (int)left );
        if (r > 0) return 1;
        if (r < 0 && errno != EINTR) return 0;
    }
}

static int net_send( int fd, const char *p, size_t n )
{
    int64_t deadline = now_ms() + NET_MS;
    while (n)
    {
        ssize_t r = send( fd, p, n, 0 );
        if (r > 0) { p += r; n -= r; }
        else if ((errno != EAGAIN && errno != EWOULDBLOCK) || !ready( fd, POLLOUT, deadline )) return -1;
    }
    return 0;
}

static ssize_t net_recv( int fd, void *p, size_t n )
{
    int64_t deadline = now_ms() + NET_MS;
    for (;;)
    {
        ssize_t r = recv( fd, p, n, 0 );
        if (r > 0) return r;
        if (!r || (errno != EAGAIN && errno != EWOULDBLOCK) || !ready( fd, POLLIN, deadline )) return -1;
    }
}

struct piece { char *p; size_t n; };

/* Returns the size, -2 when the PC refused, -1 when the connection failed. */
static int64_t request( struct conn *c, const char *line, const struct piece *pieces, int count, char **alloc )
{
    char head[64];
    size_t have = 0;
    int64_t size, got = 0;
    int i = 0;
    size_t at = 0;

    if (c->fd < 0) return -1;
    if (net_send( c->fd, line, strlen( line ) )) goto broken;
    for (;;)  /* one byte at a time, so what follows goes straight to its place */
    {
        if (net_recv( c->fd, head + have, 1 ) != 1) goto broken;
        if (head[have] == '\n') break;
        if (++have == sizeof(head)) goto broken;
    }
    head[have] = 0;
    if (!strncmp( head, "ERR ", 4 ))
    {
        snprintf( last_err, sizeof(last_err), "%.31s", head + 4 );
        return -2;
    }
    if (strncmp( head, "OK ", 3 )) goto broken;
    size = strtoll( head + 3, NULL, 10 );
    if (alloc)
    {
        if (size < 0 || size > 0x10000000 || !(*alloc = malloc( size + 1 ))) goto broken;
        while (got < size)
        {
            ssize_t r = net_recv( c->fd, *alloc + got, size - got );
            if (r <= 0) { free( *alloc ); *alloc = NULL; goto broken; }
            got += r;
        }
        (*alloc)[size] = 0;
        return size;
    }
    while (got < size)
    {
        ssize_t r;
        while (i < count && at == pieces[i].n) { i++; at = 0; }
        if (i == count) goto broken;
        r = net_recv( c->fd, pieces[i].p + at, pieces[i].n - at );
        if (r <= 0) goto broken;
        at += r;
        got += r;
    }
    return size;

broken:
    close( c->fd );
    c->fd = -1;
    return -1;
}

static int open_conn( struct conn *c )
{
    struct sockaddr_in to;
    int fd, err = 0, on = 1;
    socklen_t len = sizeof(err);

    pthread_mutex_lock( &state_lock );
    to = pc;
    pthread_mutex_unlock( &state_lock );
    if (c->fd >= 0) close( c->fd );
    c->fd = -1;
    if ((fd = socket( AF_INET, SOCK_STREAM, 0 )) < 0) return -1;
    fcntl( fd, F_SETFL, fcntl( fd, F_GETFL, 0 ) | O_NONBLOCK );
    setsockopt( fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on) );
    if (connect( fd, (struct sockaddr *)&to, sizeof(to) ) &&
        (errno != EINPROGRESS || !ready( fd, POLLOUT, now_ms() + CONNECT_MS ) ||
         getsockopt( fd, SOL_SOCKET, SO_ERROR, &err, &len ) || err))
    {
        close( fd );
        return -1;
    }
    c->fd = fd;
    return request( c, "SGLIB 1\n", NULL, 0, NULL ) == 0 ? 0 : -1;
}

static void mark_lost(void)
{
    pthread_mutex_lock( &state_lock );
    if (!lost && !stopping)
    {
        lost = 1;
        fprintf( stderr, "horizon remote: the PC stopped answering: the game is paused\n" );
        pthread_cond_broadcast( &state_cond );
    }
    pthread_mutex_unlock( &state_lock );
}

int horizon_remote_active(void) { return active; }
int horizon_remote_lost(void) { return lost; }

void horizon_remote_wait(void)
{
    if (!lost) return;
    pthread_mutex_lock( &state_lock );
    while (lost && !stopping) pthread_cond_wait( &state_cond, &state_lock );
    pthread_mutex_unlock( &state_lock );
}

/* Wrap all Vulkan queue and swapchain use, the monitor thread draws while the PC is away. */
int horizon_remote_gpu_enter(void)
{
    if (!active) return 0;
    pthread_mutex_lock( &state_lock );
    while (gpu_closed && !stopping) pthread_cond_wait( &state_cond, &state_lock );
    gpu_users++;
    pthread_mutex_unlock( &state_lock );
    return 1;
}

void horizon_remote_gpu_leave( int entered )
{
    if (!entered) return;
    pthread_mutex_lock( &state_lock );
    gpu_users--;
    pthread_mutex_unlock( &state_lock );
}

static int (*notice_draw)( const uint32_t *px, int w, int h );  /* set by win32u; returns 1 when it is shown */
void horizon_remote_set_notice( int (*draw)( const uint32_t *px, int w, int h ) ) { notice_draw = draw; }

/* waits while the PC is away. -1 at exit */
static int64_t lasting_request( const char *line, const struct piece *pieces, int count )
{
    struct conn *c = &conns[0];
    int64_t ret = -1;
    int tries = 0;

    if (pthread_mutex_trylock( &c->lock ))
    {
        c = &conns[1];
        pthread_mutex_lock( &c->lock );
    }
    while (!stopping)
    {
        horizon_remote_wait();
        if ((ret = request( c, line, pieces, count, NULL )) != -1) break;
        if (tries++ || open_conn( c )) { mark_lost(); tries = 0; }  /* a new connection that doesn't answer either */
    }
    pthread_mutex_unlock( &c->lock );
    return ret;
}

/* the PC may have come back with another address */
static int discover(void)
{
    struct sockaddr_in to = { 0 }, from;
    int fd = socket( AF_INET, SOCK_DGRAM, 0 ), on = 1, port, found = 0;
    int64_t deadline = now_ms() + 1000;
    char buf[256], *lib;

    if (fd < 0) return 0;
    fcntl( fd, F_SETFL, fcntl( fd, F_GETFL, 0 ) | O_NONBLOCK );
    setsockopt( fd, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on) );
    to.sin_family = AF_INET;
    to.sin_port = htons( FIND_PORT );
    to.sin_addr.s_addr = htonl( INADDR_BROADCAST );
    sendto( fd, "SGFIND 1", 8, 0, (struct sockaddr *)&to, sizeof(to) );
    while (!found && ready( fd, POLLIN, deadline ))
    {
        socklen_t len = sizeof(from);
        ssize_t n = recvfrom( fd, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&from, &len );
        if (n <= 0) continue;
        buf[n] = 0;
        if (strncmp( buf, "SGPROXY 1 ", 10 ) || !(lib = strstr( buf, " lib=" )) || (port = atoi( lib + 5 )) < 1 || port > 65535) continue;
        pthread_mutex_lock( &state_lock );
        from.sin_port = htons( port );
        from.sin_family = AF_INET;
        pc = from;
        pthread_mutex_unlock( &state_lock );
        found = 1;
    }
    close( fd );
    return found;
}

static int has_game(void)  /* on mon: the PC still has this game */
{
    char line[32], *acf = NULL;
    int64_t r;
    snprintf( line, sizeof(line), "ACF %u\n", appid );
    r = request( &mon, line, NULL, 0, &acf );
    free( acf );
    return r >= 0;
}

static void wait_for_pc(void)
{
    const char *title = getenv( "SG_REMOTE_TITLE" ), *text = getenv( "SG_REMOTE_TEXT" );
    struct sockaddr_in known;
    uint32_t *px;
    int shown = 0, tries = 0, idle, i;
    int64_t t0 = now_ms();

    pthread_mutex_lock( &state_lock );
    known = pc;
    gpu_closed = 1;
    pthread_mutex_unlock( &state_lock );
    px = horizon_notice_create( title ? title : "Connection to the PC lost",
                                text ? text : "The game is paused. It goes on by itself when the connection is back.",
                                "sdmc:/steamgrator/overlay/font%d.ttf" );
    while (!stopping)
    {
        if (!shown && px)
        {
            /* the thread inside may be waiting for us, so skip the notice */
            for (i = 0, idle = 0; i < 50 && !idle && !stopping; i++)
            {
                pthread_mutex_lock( &state_lock );
                idle = !gpu_users;
                pthread_mutex_unlock( &state_lock );
                if (!idle) nap( 10 );
            }
            if (idle && notice_draw)
            {
                int w, h;
                horizon_video_size( &w, &h );
                shown = notice_draw( px, w, h );
            }
            if (!shown) horizon_video_notice( px );
        }
        if (!open_conn( &mon ) && has_game()) break;
        if (tries++ & 1)
        {
            if (!discover())
            {
                pthread_mutex_lock( &state_lock );
                pc = known;
                pthread_mutex_unlock( &state_lock );
            }
        }
        else nap( 500 );
    }
    horizon_video_notice( NULL );
    free( px );
    pthread_mutex_lock( &state_lock );
    lost = gpu_closed = 0;
    pthread_cond_broadcast( &state_cond );
    pthread_mutex_unlock( &state_lock );
    fprintf( stderr, "horizon remote: %s after %d ms\n", stopping ? "leaving" : "the PC is back: the game goes on", (int)(now_ms() - t0) );
}

static void monitor(void)
{
    int64_t last = now_ms(), t0;
    while (!stopping)
    {
        nap( 100 );
        if (!lost && now_ms() - last < 2000) continue;
        t0 = now_ms();
        /* no answer in time, or closed and it can't be opened again */
        if (!lost && request( &mon, "PING\n", NULL, 0, NULL ) < 0 && (now_ms() - t0 >= NET_MS || open_conn( &mon ))) mark_lost();
        if (lost) wait_for_pc();
        last = now_ms();
    }
}

struct block { uint32_t node, index, len; unsigned int used; char state; char *data; };  /* state: 0 free, 1 loading, 2 ready */
static struct block blocks[BLOCKS];
static unsigned int block_tick;
static pthread_mutex_t cache_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cache_cond = PTHREAD_COND_INITIALIZER;

static struct block *cached( uint32_t node, uint32_t index )
{
    int i;
    for (i = 0; i < BLOCKS; i++)
        if (blocks[i].state && blocks[i].node == node && blocks[i].index == index) return &blocks[i];
    return NULL;
}

static struct block *take_block(void)
{
    struct block *b = NULL;
    int i;
    for (i = 0; i < BLOCKS; i++)
    {
        if (blocks[i].state == 1) continue;
        if (!blocks[i].state) return &blocks[i];
        if (!b || (int)(blocks[i].used - b->used) < 0) b = &blocks[i];
    }
    return b;
}

/* needs cache_lock, released while it waits. 0, or an errno */
static int load_blocks( uint32_t node, uint32_t index, int ahead )
{
    struct piece pieces[AHEAD];
    struct block *b[AHEAD];
    char *line, *path;
    uint64_t off = (uint64_t)index * BLOCK, want = 0;
    int64_t got = -1;
    int n = 0, i;

    while (n < ahead && off + want < nodes[node].size && (!n || !cached( node, index + n )) && (b[n] = take_block()))
    {
        uint64_t left = nodes[node].size - off - want;
        b[n]->state = 1;
        b[n]->node = node;
        b[n]->index = index + n;
        b[n]->len = left < BLOCK ? (uint32_t)left : BLOCK;
        pieces[n].p = b[n]->data;
        pieces[n].n = b[n]->len;
        want += b[n]->len;
        n++;
    }
    if (!n)
    {
        pthread_cond_wait( &cache_cond, &cache_lock );  /* every block is loading */
        return 0;
    }
    pthread_mutex_unlock( &cache_lock );
    if ((line = malloc( 4096 + 128 )) && (path = malloc( 4096 )))
    {
        if (!node_path( node, path, 4096 ))
        {
            snprintf( line, 4096 + 128, "READ %u %llu %lld %llu %llu %s\n", appid, (unsigned long long)nodes[node].size,
                      (long long)nodes[node].time, (unsigned long long)off, (unsigned long long)want, path );
            got = lasting_request( line, pieces, n );
            if (got != (int64_t)want)
                fprintf( stderr, "horizon remote: %s: %s\n", path, got == -2 ? last_err : "short read" );
        }
        free( path );
    }
    free( line );
    pthread_mutex_lock( &cache_lock );
    for (i = 0; i < n; i++)
    {
        b[i]->state = got == (int64_t)want ? 2 : 0;
        b[i]->used = ++block_tick;
    }
    pthread_cond_broadcast( &cache_cond );
    return got == (int64_t)want ? 0 : EIO;
}

static ssize_t remote_read( uint32_t node, uint64_t *next, char *buf, size_t len, uint64_t off )
{
    size_t done = 0;
    int in_order = next && *next == off, err = 0;

    if (off >= nodes[node].size) return 0;
    if (len > nodes[node].size - off) len = nodes[node].size - off;
    pthread_mutex_lock( &cache_lock );
    while (done < len && !err)
    {
        uint32_t index = (off + done) / BLOCK, at = (off + done) % BLOCK, n;
        struct block *b = cached( node, index );

        if (!b)
        {
            uint64_t need = (at + len - done + BLOCK - 1) / BLOCK;
            err = load_blocks( node, index, in_order || need > AHEAD ? AHEAD : (int)need );
            continue;
        }
        if (b->state == 1) { pthread_cond_wait( &cache_cond, &cache_lock ); continue; }
        n = b->len - at;
        if (n > len - done) n = len - done;
        memcpy( buf + done, b->data + at, n );
        b->used = ++block_tick;
        done += n;
    }
    pthread_mutex_unlock( &cache_lock );
    if (next) *next = off + done;
    if (err && !done) { errno = err; return -1; }
    return done;
}

static const char *inside( const char *path, char buf[PATH_CAP * 2] )
{
    char cwd[PATH_CAP];
    const char *src[2], *p;
    size_t len = 0, n;
    int i, count = 0;

    if (path[0] != '/' && strncmp( path, "sdmc:", 5 ) && getcwd( cwd, sizeof(cwd) )) src[count++] = cwd;
    src[count++] = path;
    for (i = 0; i < count; i++)
    {
        p = src[i];
        if (!strncmp( p, "sdmc:", 5 )) p += 5;
        for (;;)
        {
            while (*p == '/') p++;
            for (n = 0; p[n] && p[n] != '/'; n++) ;
            if (!n) break;
            if (n == 1 && p[0] == '.') ;
            else if (n == 2 && p[0] == '.' && p[1] == '.')
            {
                while (len && buf[len - 1] != '/') len--;
                if (len) len--;
            }
            else
            {
                if (len + n + 2 > PATH_CAP * 2) return NULL;
                buf[len++] = '/';
                memcpy( buf + len, p, n );
                len += n;
            }
            p += n;
        }
    }
    buf[len] = 0;
    if (len < root_len || strncasecmp( buf, root, root_len ) || (buf[root_len] && buf[root_len] != '/')) return NULL;
    return buf + root_len;
}

static void sd_path( char *out, size_t cap, const char *rel ) { snprintf( out, cap, "sdmc:%s%s", root, rel ); }

static int on_sd( struct _reent *r, const char *rel )
{
    char path[PATH_CAP * 3];
    struct stat st;
    int old = r->_errno, ret;
    sd_path( path, sizeof(path), rel );
    /* EIO and the like: the file is there but can't be opened now */
    ret = !base->stat_r( r, path, &st ) || (r->_errno != ENOENT && r->_errno != ENOTDIR);
    r->_errno = old;
    return ret;
}

static void make_parents( struct _reent *r, const char *rel )
{
    char path[PATH_CAP * 3];
    size_t start = strlen( "sdmc:" ) + root_len, i;
    int old = r->_errno;
    sd_path( path, sizeof(path), rel );
    for (i = start; path[i]; i++)
    {
        if (path[i] != '/' ) continue;
        path[i] = 0;
        if (find_node( path + start ) != NONE) base->mkdir_r( r, path, 0777 );
        path[i] = '/';
    }
    r->_errno = old;
}

static void make_folder( const char *path )
{
    char sd[PATH_CAP + 8];
    struct _reent r = { 0 };
    snprintf( sd, sizeof(sd), "sdmc:%s", path );
    base->mkdir_r( &r, sd, 0777 );
}

static pthread_mutex_t deleted_lock = PTHREAD_MUTEX_INITIALIZER;

static void set_deleted( struct _reent *r, uint32_t n )
{
    char path[PATH_CAP * 2], sd[PATH_CAP * 2];
    void *fs = malloc( base->structSize );
    size_t len;

    pthread_mutex_lock( &deleted_lock );
    if (!nodes[n].deleted && fs && !node_path( n, path, sizeof(path) - 1 ))
    {
        snprintf( sd, sizeof(sd), "sdmc:%s", deleted_path );
        len = strlen( path );
        path[len++] = '\n';
        if (base->open_r( r, fs, sd, O_WRONLY | O_CREAT | O_APPEND, 0666 ) != -1)
        {
            base->write_r( r, fs, path, len );
            base->close_r( r, fs );
        }
    }
    nodes[n].deleted = 1;
    pthread_mutex_unlock( &deleted_lock );
    free( fs );
}

static void load_deleted(void)
{
    char line[PATH_CAP * 2], rel[PATH_CAP * 2 + 1];
    FILE *f;
    int count = 0;

    snprintf( line, sizeof(line), "sdmc:%s", deleted_path );
    if (!(f = fopen( line, "rb" ))) return;
    while (fgets( line, sizeof(line), f ))
    {
        uint32_t n;
        line[strcspn( line, "\r\n" )] = 0;
        snprintf( rel, sizeof(rel), "/%s", line );
        if (line[0] && (n = find_node( rel )) != NONE && n) { nodes[n].deleted = 1; count++; }
    }
    fclose( f );
    fprintf( stderr, "horizon remote: %d files deleted by the game before\n", count );
}

static int copy_up( struct _reent *r, uint32_t n, const char *rel )
{
    char path[PATH_CAP * 3], tmp[PATH_CAP * 3 + 8], *buf = malloc( BLOCK );
    void *fs = malloc( base->structSize );
    uint64_t off = 0, next = 0;
    int err = 0;

    if (!buf || !fs) { free( buf ); free( fs ); r->_errno = ENOMEM; return -1; }
    fprintf( stderr, "horizon remote: %s is copied to the SD: the game changes it (%llu bytes)\n", rel, (unsigned long long)nodes[n].size );
    make_parents( r, rel );
    sd_path( path, sizeof(path), rel );
    snprintf( tmp, sizeof(tmp), "%s.sgpart", path );
    if (base->open_r( r, fs, tmp, O_WRONLY | O_CREAT | O_TRUNC, 0666 ) == -1) err = r->_errno ? r->_errno : EIO;
    else
    {
        while (off < nodes[n].size && !err)
        {
            ssize_t got = remote_read( n, &next, buf, BLOCK, off );
            if (got <= 0) err = EIO;
            else if (base->write_r( r, fs, buf, got ) != got) err = r->_errno ? r->_errno : ENOSPC;
            else off += got;
        }
        if (base->close_r( r, fs ) == -1 && !err) err = EIO;
        if (!err && base->rename_r( r, tmp, path )) err = r->_errno ? r->_errno : EIO;
        if (err) base->unlink_r( r, tmp );
    }
    free( buf );
    free( fs );
    if (err) r->_errno = err;
    return err ? -1 : 0;
}

/* keyed by newlib's state pointer */
struct rfile
{
    struct rfile *link;
    const void *fs;
    uint32_t node;
    int flags;
    _Atomic int moved;          /* kept until the close, another thread may be reading */
    uint64_t pos, next;
    char *rel;
};
struct rdir
{
    struct rdir *link;
    const void *key;
    uint32_t node, at;
    int sd, count;              /* sd: the folder is on the SD too, open in the SD's device */
    char **names;
};
#define BUCKETS 64
#define BUCKET(p) (((uintptr_t)(p) >> 4 ^ (uintptr_t)(p) >> 12) % BUCKETS)
static struct rfile *files[BUCKETS];
static struct rdir *dirs;
static pthread_mutex_t files_lock = PTHREAD_MUTEX_INITIALIZER;

static struct rfile *any_file( const void *fs )
{
    struct rfile *f;
    pthread_mutex_lock( &files_lock );
    for (f = files[BUCKET( fs )]; f && f->fs != fs; f = f->link) ;
    pthread_mutex_unlock( &files_lock );
    return f;
}

static struct rfile *get_file( const void *fs )
{
    struct rfile *f = any_file( fs );
    return f && !f->moved ? f : NULL;
}

static void drop_file( struct rfile *f )
{
    struct rfile **p;
    pthread_mutex_lock( &files_lock );
    for (p = &files[BUCKET( f->fs )]; *p != f; p = &(*p)->link) ;
    *p = f->link;
    pthread_mutex_unlock( &files_lock );
    free( f->rel );
    free( f );
}

static struct rdir *get_dir( const void *key )
{
    struct rdir *d;
    pthread_mutex_lock( &files_lock );
    for (d = dirs; d && d->key != key; d = d->link) ;
    pthread_mutex_unlock( &files_lock );
    return d;
}

static void fill_stat( uint32_t n, uint32_t id, struct stat *st )
{
    unsigned int d = (id >> 16) & 0x7fff;  /* as horizon_ident.c's set_identity */
    memset( st, 0, sizeof(*st) );
    st->st_dev = d ? d : 1;
    st->st_ino = id & 0xffff;
    st->st_mode = nodes[n].dir ? S_IFDIR | 0777 : S_IFREG | 0666;
    st->st_nlink = 1;
    st->st_size = nodes[n].size;
    st->st_mtime = st->st_atime = st->st_ctime = nodes[n].time;
}

static uint32_t node_identity( uint32_t n )
{
    char rel[PATH_CAP * 2], path[PATH_CAP * 3];
    if (node_path( n, rel, sizeof(rel) )) return n;
    snprintf( path, sizeof(path), "%s/%s", root, rel );
    return horizon_path_identity( path, NULL );
}

static int r_open( struct _reent *r, void *fs, const char *path, int flags, int mode )
{
    char buf[PATH_CAP * 2];
    const char *rel = inside( path, buf );
    int writing = (flags & O_ACCMODE) != O_RDONLY;
    struct rfile *f;
    uint32_t n;

    if (!rel || !*rel || on_sd( r, rel )) return base->open_r( r, fs, path, flags, mode );
    if ((n = find_node( rel )) == NONE || nodes[n].dir)
    {
        if (n == NONE && (flags & O_CREAT)) make_parents( r, rel );
        return base->open_r( r, fs, path, flags, mode );
    }
    if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) { r->_errno = EEXIST; return -1; }
    if (writing && (flags & O_TRUNC))  /* none of the PC's contents is needed */
    {
        make_parents( r, rel );
        return base->open_r( r, fs, path, flags | O_CREAT, 0666 );
    }
    if (!(f = calloc( 1, sizeof(*f) )) || (writing && !(f->rel = strdup( rel )))) { free( f ); r->_errno = ENOMEM; return -1; }
    f->fs = fs;
    f->node = n;
    f->flags = flags & ~(O_CREAT | O_EXCL | O_TRUNC);
    pthread_mutex_lock( &files_lock );
    f->link = files[BUCKET( fs )];
    files[BUCKET( fs )] = f;
    pthread_mutex_unlock( &files_lock );
    return 0;
}

/* first change to a PC file, from here on it is the SD's */
static int to_sd( struct _reent *r, struct rfile *f )
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    char path[PATH_CAP * 3];
    void *fs = (void *)f->fs;
    int ret = -1;

    if ((f->flags & O_ACCMODE) == O_RDONLY) { r->_errno = EBADF; return -1; }
    pthread_mutex_lock( &lock );
    sd_path( path, sizeof(path), f->rel );
    if (f->moved) ret = 0;
    else if ((on_sd( r, f->rel ) || !copy_up( r, f->node, f->rel )) && base->open_r( r, fs, path, f->flags, 0666 ) != -1)
    {
        base->seek_r( r, fs, f->pos, SEEK_SET );
        f->moved = 1;
        ret = 0;
    }
    pthread_mutex_unlock( &lock );
    return ret;
}

static int r_close( struct _reent *r, void *fs )
{
    struct rfile *f = any_file( fs );
    int moved = !f || f->moved;
    if (f) drop_file( f );
    return moved ? base->close_r( r, fs ) : 0;
}

static ssize_t r_read( struct _reent *r, void *fs, char *ptr, size_t len )
{
    struct rfile *f = get_file( fs );
    ssize_t ret;
    if (!f) return base->read_r( r, fs, ptr, len );
    if ((ret = remote_read( f->node, &f->next, ptr, len, f->pos )) < 0) r->_errno = errno;
    else f->pos += ret;
    return ret;
}

static ssize_t r_write( struct _reent *r, void *fs, const char *ptr, size_t len )
{
    struct rfile *f = get_file( fs );
    if (f && to_sd( r, f )) return -1;
    return base->write_r( r, fs, ptr, len );
}

static off_t r_seek( struct _reent *r, void *fs, off_t pos, int whence )
{
    struct rfile *f = get_file( fs );
    if (!f) return base->seek_r( r, fs, pos, whence );
    if (whence == SEEK_CUR) pos += f->pos;
    else if (whence == SEEK_END) pos += nodes[f->node].size;
    if (pos < 0) { r->_errno = EINVAL; return -1; }
    return f->pos = pos;
}

static int r_fstat( struct _reent *r, void *fs, struct stat *st )
{
    struct rfile *f = get_file( fs );
    if (!f) return base->fstat_r( r, fs, st );
    fill_stat( f->node, node_identity( f->node ), st );
    return 0;
}

static int r_ftruncate( struct _reent *r, void *fs, off_t len )
{
    struct rfile *f = get_file( fs );
    if (f && to_sd( r, f )) return -1;
    return base->ftruncate_r( r, fs, len );
}

static int r_fsync( struct _reent *r, void *fs )
{
    return get_file( fs ) || !base->fsync_r ? 0 : base->fsync_r( r, fs );
}

static int any_stat( struct _reent *r, int (*fn)( struct _reent *, const char *, struct stat * ), const char *path, struct stat *st )
{
    char buf[PATH_CAP * 2];
    int ret = fn( r, path, st );
    const char *rel;
    uint32_t n;

    if (!ret || (r->_errno != ENOENT && r->_errno != ENOTDIR)) return ret;
    if (!(rel = inside( path, buf )) || (n = find_node( rel )) == NONE) { r->_errno = ENOENT; return ret; }
    fill_stat( n, horizon_path_identity( buf, NULL ), st );
    return 0;
}
static int r_stat( struct _reent *r, const char *path, struct stat *st ) { return any_stat( r, base->stat_r, path, st ); }
static int r_lstat( struct _reent *r, const char *path, struct stat *st )
{
    return any_stat( r, base->lstat_r ? base->lstat_r : base->stat_r, path, st );
}

static int r_unlink( struct _reent *r, const char *path )
{
    char buf[PATH_CAP * 2];
    const char *rel = inside( path, buf );
    uint32_t n = rel ? find_node( rel ) : NONE;

    if (n == NONE || !n) return base->unlink_r( r, path );
    if (nodes[n].dir) { r->_errno = EISDIR; return -1; }
    if (on_sd( r, rel ) && base->unlink_r( r, path )) return -1;
    set_deleted( r, n );
    return 0;
}

static int r_rmdir( struct _reent *r, const char *path )
{
    int (*remove_dir)( struct _reent *, const char * ) = base->rmdir_r ? base->rmdir_r : base->unlink_r;
    char buf[PATH_CAP * 2];
    const char *rel = inside( path, buf );
    uint32_t n = rel ? find_node( rel ) : NONE, i;

    if (n == NONE || !n) return remove_dir( r, path );
    if (!nodes[n].dir) { r->_errno = ENOTDIR; return -1; }
    for (i = nodes[n].first; i < nodes[n].first + nodes[n].count; i++)
        if (!nodes[i].deleted) { r->_errno = ENOTEMPTY; return -1; }
    if (on_sd( r, rel ) && remove_dir( r, path )) return -1;
    set_deleted( r, n );
    return 0;
}

static int r_mkdir( struct _reent *r, const char *path, int mode )
{
    char buf[PATH_CAP * 2];
    const char *rel = inside( path, buf );

    if (!rel || !*rel) return base->mkdir_r( r, path, mode );
    if (find_node( rel ) != NONE) { r->_errno = EEXIST; return -1; }
    make_parents( r, rel );
    return base->mkdir_r( r, path, mode );
}

static int r_chdir( struct _reent *r, const char *path )
{
    char buf[PATH_CAP * 2], sd[PATH_CAP * 3];
    const char *rel = inside( path, buf );
    uint32_t n = rel ? find_node( rel ) : NONE;

    if (n != NONE && nodes[n].dir && !on_sd( r, rel ))  /* the SD's device wants a folder of its own */
    {
        make_parents( r, rel );
        sd_path( sd, sizeof(sd), rel );
        base->mkdir_r( r, sd, 0777 );
    }
    return base->chdir_r( r, path );
}

static int r_rename( struct _reent *r, const char *from, const char *to )
{
    char buf[PATH_CAP * 2], buf2[PATH_CAP * 2];
    const char *rel = inside( from, buf ), *rel2 = inside( to, buf2 );
    uint32_t n = rel && *rel ? find_node( rel ) : NONE;
    int ret;

    if (rel2 && *rel2) make_parents( r, rel2 );
    if (n == NONE) return base->rename_r( r, from, to );
    if (nodes[n].dir)  /* its files are on the PC */
    {
        fprintf( stderr, "horizon remote: rename of the PC's folder %s refused\n", rel );
        r->_errno = EACCES;
        return -1;
    }
    if (!on_sd( r, rel ) && copy_up( r, n, rel )) return -1;
    if (!(ret = base->rename_r( r, from, to )) && (!rel2 || strcasecmp( rel, rel2 ))) set_deleted( r, n );
    return ret;
}

static int r_utimes( struct _reent *r, const char *path, const struct timeval t[2] )
{
    char buf[PATH_CAP * 2];
    const char *rel = inside( path, buf );
    if (rel && !on_sd( r, rel ) && find_node( rel ) != NONE) return 0;  /* not worth a copy of the file */
    return base->utimes_r( r, path, t );
}

static DIR_ITER *r_diropen( struct _reent *r, DIR_ITER *it, const char *path )
{
    char buf[PATH_CAP * 2], name[PATH_CAP];
    const char *rel = inside( path, buf );
    uint32_t n = rel ? find_node( rel ) : NONE;
    struct rdir *d;

    if (n == NONE || !nodes[n].dir) return base->diropen_r( r, it, path );
    if (!(d = calloc( 1, sizeof(*d) ))) { r->_errno = ENOMEM; return NULL; }
    d->key = it->dirStruct;
    d->node = n;
    if (on_sd( r, rel ) && base->diropen_r( r, it, path ))
    {
        int cap = 0;
        d->sd = 1;
        struct stat st;  /* libnx's fsdev_dirnext writes to it unasked, so it can't be NULL */
        while (!base->dirnext_r( r, it, name, &st ))
        {
            if (d->count == cap)
            {
                char **more = realloc( d->names, (cap = cap ? cap * 2 : 16) * sizeof(*more) );
                if (!more) break;
                d->names = more;
            }
            if (!(d->names[d->count] = strdup( name ))) break;
            d->count++;
        }
        base->dirreset_r( r, it );
    }
    r->_errno = 0;
    pthread_mutex_lock( &files_lock );
    d->link = dirs;
    dirs = d;
    pthread_mutex_unlock( &files_lock );
    return it;
}

static int r_dirreset( struct _reent *r, DIR_ITER *it )
{
    struct rdir *d = get_dir( it->dirStruct );
    if (!d) return base->dirreset_r( r, it );
    d->at = 0;
    return d->sd ? base->dirreset_r( r, it ) : 0;
}

static int r_dirnext( struct _reent *r, DIR_ITER *it, char *name, struct stat *st )
{
    struct rdir *d = get_dir( it->dirStruct );
    int i;

    if (!d) return base->dirnext_r( r, it, name, st );
    if (d->sd && !d->at && !base->dirnext_r( r, it, name, st )) return 0;
    while (d->at < nodes[d->node].count)
    {
        uint32_t n = nodes[d->node].first + d->at++;
        if (nodes[n].deleted) continue;
        for (i = 0; i < d->count && lower_cmp( d->names[i], nodes[n].name, strlen( nodes[n].name ) ); i++) ;
        if (i < d->count) continue;  /* the SD's, already listed */
        strcpy( name, nodes[n].name );
        if (st) fill_stat( n, node_identity( n ), st );
        return 0;
    }
    d->at = nodes[d->node].count ? nodes[d->node].count : 1;
    r->_errno = ENOENT;
    return -1;
}

static int r_dirclose( struct _reent *r, DIR_ITER *it )
{
    struct rdir *d = get_dir( it->dirStruct ), **p;
    int i, ret;

    if (!d) return base->dirclose_r( r, it );
    ret = d->sd ? base->dirclose_r( r, it ) : 0;
    pthread_mutex_lock( &files_lock );
    for (p = &dirs; *p != d; p = &(*p)->link) ;
    *p = d->link;
    pthread_mutex_unlock( &files_lock );
    for (i = 0; i < d->count; i++) free( d->names[i] );
    free( d->names );
    free( d );
    return ret;
}

/* no global lock, so a slow read doesn't hold the others. -2 when fd isn't a PC file */
ssize_t horizon_remote_pread( int fd, void *buf, size_t len, off_t off )
{
    __handle *h;
    struct rfile *f;
    if (!active || !(h = __get_handle( fd )) || !(f = get_file( h->fileStruct ))) return -2;
    return remote_read( f->node, &f->next, buf, len, off );
}

#ifdef HORIZON_REMOTE_TEST
static pthread_t monitor_thread;
static void *monitor_main( void *arg ) { (void)arg; monitor(); return NULL; }
static int start_monitor(void) { return pthread_create( &monitor_thread, NULL, monitor_main, NULL ); }
static void join_monitor(void) { pthread_join( monitor_thread, NULL ); }
#else
static Thread monitor_thread;
static void monitor_main( void *arg ) { (void)arg; monitor(); }
static int start_monitor(void)
{
    /* above the game's threads, or a busy game looks like a lost connection */
    Result rc = threadCreate( &monitor_thread, monitor_main, NULL, NULL, 0x20000, 0x2b, -2 );
    if (R_SUCCEEDED( rc ) && R_FAILED( rc = threadStart( &monitor_thread ) )) threadClose( &monitor_thread );
    if (R_FAILED( rc )) fprintf( stderr, "horizon remote: thread rc=0x%x\n", rc );
    return R_FAILED( rc );
}
static void join_monitor(void) { threadWaitForExit( &monitor_thread ); threadClose( &monitor_thread ); }
#endif

/* call before socketExit */
void horizon_remote_shutdown(void)
{
    if (!active || stopping) return;
    pthread_mutex_lock( &state_lock );
    stopping = 1;
    pthread_cond_broadcast( &state_cond );
    pthread_mutex_unlock( &state_lock );
    join_monitor();
    if (mon.fd >= 0) close( mon.fd );
    mon.fd = -1;
    fprintf( stderr, "horizon remote: closed\n" );
}

/* 0: not a game of the PC, 1: ready, -1: the PC did not answer */
int horizon_remote_start(void)
{
    const char *addr = getenv( "SG_REMOTE" ), *id = getenv( "SG_REMOTE_APPID" ), *dir = getenv( "SG_REMOTE_DIR" );
    char ip[64], line[32], *text = NULL, *slash;
    const char *colon;
    int i;

    if (!addr || !*addr) return 0;
    if (!id || !dir || dir[0] != '/' || strlen( dir ) >= sizeof(root) - 32 || !(colon = strchr( addr, ':' )) ||
        colon - addr >= (int)sizeof(ip)) goto bad;
    snprintf( ip, sizeof(ip), "%.*s", (int)(colon - addr), addr );
    pc.sin_family = AF_INET;
    pc.sin_port = htons( atoi( colon + 1 ) );
    if (inet_pton( AF_INET, ip, &pc.sin_addr ) != 1) goto bad;
    appid = strtoul( id, NULL, 10 );
    snprintf( root, sizeof(root), "%s", dir );
    root_len = strlen( root );
    while (root_len > 1 && root[root_len - 1] == '/') root[--root_len] = 0;
    snprintf( deleted_path, sizeof(deleted_path) - 16, "%s", root );
    for (i = 0; i < 2; i++) if ((slash = strrchr( deleted_path, '/' ))) *slash = 0;
    strcat( deleted_path, "/pc_deleted.txt" );

    snprintf( line, sizeof(line), "TREE %u\n", appid );
    for (i = 0; i < 4 && !text; i++)
    {
        if (i == 2) discover();
        if (!open_conn( &mon ) && request( &mon, line, NULL, 0, &text ) == -2) break;
    }
    if (!text)
    {
        fprintf( stderr, "horizon remote: no game %u at %s: %s\n", appid, addr, last_err[0] ? last_err : "no answer" );
        return -1;
    }
    if (load_tree( text ))
    {
        fprintf( stderr, "horizon remote: the PC's list of files is not usable (entry %u)\n", node_count );
        return -1;
    }
    for (i = 0; i < BLOCKS; i++) if (!(blocks[i].data = malloc( BLOCK ))) return -1;
    if (!(base = GetDeviceOpTab( "sdmc" ))) return -1;
    for (i = 1; root[i]; i++)  /* the game's folder on the SD, for what the game writes */
        if (root[i] == '/') { root[i] = 0; make_folder( root ); root[i] = '/'; }
    make_folder( root );
    load_deleted();
    dev = *base;
    dev.open_r = r_open; dev.close_r = r_close; dev.read_r = r_read; dev.write_r = r_write; dev.seek_r = r_seek;
    dev.fstat_r = r_fstat; dev.ftruncate_r = r_ftruncate; dev.fsync_r = r_fsync;
    dev.stat_r = r_stat; dev.lstat_r = r_lstat; dev.unlink_r = r_unlink; dev.rmdir_r = r_rmdir; dev.mkdir_r = r_mkdir;
    if (base->chdir_r) dev.chdir_r = r_chdir;
    if (base->utimes_r) dev.utimes_r = r_utimes;
    dev.rename_r = r_rename; dev.diropen_r = r_diropen; dev.dirreset_r = r_dirreset; dev.dirnext_r = r_dirnext;
    dev.dirclose_r = r_dirclose;
    active = 1;
    if (start_monitor()) { active = 0; return -1; }
    if (AddDevice( &dev ) < 0) return -1;
    fprintf( stderr, "horizon remote: game %u played from %s: %u files and folders\n", appid, addr, node_count - 1 );
    return 1;

bad:
    fprintf( stderr, "horizon remote: bad SG_REMOTE settings\n" );
    return -1;
}
