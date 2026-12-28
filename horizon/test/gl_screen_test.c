/* Host check of drv/horizon_gl_screen.h, on an EGL that refuses a second window surface as Mesa does:
 * gcc -Wall -g -fsanitize=address,undefined gl_screen_test.c -lpthread && ./a.out */
#undef NDEBUG
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

typedef int BOOL, EGLint;
typedef struct window *HWND;
typedef struct surface *EGLSurface;
typedef void *EGLConfig, *EGLContext, *EGLDisplay;
enum { FALSE, TRUE, GWL_STYLE, EGL_WIDTH, EGL_HEIGHT, EGL_NONE, EGL_READ, WS_VISIBLE = 0x10000000 };
#define ERR(...) printf( __VA_ARGS__ )

struct window { int style; };
struct surface { int window, dead; };
struct opengl_drawable { EGLSurface surface; int format; HWND hwnd; };

static int screen_width = 1280, screen_height = 720, added, dead_current;
static struct surface *on_window, *draw, *reading;
static void *gl_window = &screen_width;

static int sized;
static void horizon_video_window_size( int gl ) { sized = gl; }

static EGLSurface create_window( EGLDisplay d, EGLConfig c, void *w, const EGLint *a )
{
    assert( sized );
    sized = 0;
    if (on_window) return NULL;
    on_window = calloc( 1, sizeof(*on_window) );
    on_window->window = 1;
    return on_window;
}
static EGLSurface create_pbuffer( EGLDisplay d, EGLConfig c, const EGLint *a ) { return calloc( 1, sizeof(struct surface) ); }
static BOOL destroy( EGLDisplay d, EGLSurface s )
{
    assert( s && !s->dead );
    if (s == on_window) on_window = NULL;
    if (s != draw && s != reading) free( s );
    else s->dead = 1, dead_current++;
    return TRUE;
}
static BOOL make_current( EGLDisplay d, EGLSurface dr, EGLSurface rd, EGLContext c )
{
    EGLSurface old = draw, old_read = reading;
    assert( (!dr || !dr->dead) && (!rd || !rd->dead) );
    draw = dr;
    reading = rd;
    if (old && old->dead && old != old_read) free( old );
    if (old_read && old_read->dead) free( old_read );
    return TRUE;
}
static EGLint get_error(void) { return 0x3003; }
static EGLContext get_context(void) { return &screen_width; }
static EGLSurface get_surface( EGLint which ) { return reading; }

static const struct
{
    EGLSurface (*p_eglCreateWindowSurface)( EGLDisplay, EGLConfig, void *, const EGLint * );
    EGLSurface (*p_eglCreatePbufferSurface)( EGLDisplay, EGLConfig, const EGLint * );
    BOOL (*p_eglDestroySurface)( EGLDisplay, EGLSurface );
    BOOL (*p_eglMakeCurrent)( EGLDisplay, EGLSurface, EGLSurface, EGLContext );
    EGLint (*p_eglGetError)(void);
    EGLContext (*p_eglGetCurrentContext)(void);
    EGLSurface (*p_eglGetCurrentSurface)( EGLint );
} funcs = { create_window, create_pbuffer, destroy, make_current, get_error, get_context, get_surface }, *gl_funcs = &funcs;
static const struct { EGLDisplay display; } egl, *gl_egl = &egl;

static EGLConfig gl_config( int format ) { return NULL; }
static int NtUserGetWindowLongW( HWND hwnd, int index ) { return hwnd->style; }
static void screen_surface_added( HWND hwnd ) { added++; }
#include "../drv/horizon_gl_screen.h"

/* as horizon_gl_surface_create */
static void create( struct opengl_drawable *gl, HWND hwnd )
{
    gl->format = 1;
    gl->hwnd = hwnd;
    if (!gl_screen_take( gl, hwnd, TRUE )) gl->surface = gl_create_pbuffer( NULL );
    assert( gl->surface );
}
static void current( struct opengl_drawable *gl ) { make_current( NULL, gl ? gl->surface : NULL, gl ? gl->surface : NULL, NULL ); }
static BOOL swap( struct opengl_drawable *gl ) { return gl_screen_present( gl, gl->hwnd ); }

int main(void)
{
    struct window helper = { 0 }, main_win = { 0 }, next = { 0 };
    struct opengl_drawable h = { 0 }, m = { 0 }, n = { 0 }, m2 = { 0 };

    /* GLFW: the hidden helper gets a pixel format and stays, then the window is made, shown and drawn */
    create( &h, &helper );
    current( &h );
    current( NULL );
    create( &m, &main_win );
    assert( m.surface->window && !h.surface->window );
    main_win.style = WS_VISIBLE;
    current( &m );
    assert( swap( &m ) && swap( &m ) );

    /* the helper never takes it back, not even when it is the one drawn */
    current( &h );
    assert( !swap( &h ) && m.surface->window );
    current( &m );
    assert( swap( &m ) );

    /* another context on the same window, the first one's still current */
    create( &m2, &main_win );
    assert( m2.surface->window && !m.surface->window && dead_current == 1 );
    current( &m2 );
    gl_screen_drop( &m );
    assert( swap( &m2 ) );

    /* a new window while the old one is still in use, it gets the screen when that closes */
    create( &n, &next );
    next.style = WS_VISIBLE;
    assert( !n.surface->window );
    current( &n );
    assert( !swap( &n ) && m2.surface->window );
    gl_screen_drop( &m2 );
    assert( !swap( &n ) && n.surface->window && draw == n.surface && reading == n.surface && added == 1 );
    assert( swap( &n ) );

    /* or hides */
    create( &m, &main_win );
    current( &m );
    assert( !swap( &m ) );
    next.style = 0;
    assert( !swap( &m ) && swap( &m ) && !n.surface->window );

    current( NULL );
    gl_screen_drop( &m );
    gl_screen_drop( &n );
    gl_screen_drop( &h );
    assert( !on_window && !gl_screen );
    puts( "gl_screen: ok" );
    return 0;
}
