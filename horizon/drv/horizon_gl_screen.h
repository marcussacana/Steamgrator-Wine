/* Every window's OpenGL ends on the console's only screen, and EGL refuses a second surface for it. One drawable
 * has the screen, the others draw to pbuffers. GLFW and others keep a hidden window with a pixel format around. */

static pthread_mutex_t gl_screen_lock = PTHREAD_MUTEX_INITIALIZER;
static struct opengl_drawable *gl_screen;  /* the one that has it */
static HWND gl_screen_hwnd;
static BOOL gl_screen_shown;  /* it has presented */

static EGLSurface gl_create_pbuffer( EGLConfig config )
{
    const EGLint attribs[] = { EGL_WIDTH, screen_width, EGL_HEIGHT, screen_height, EGL_NONE };
    return gl_funcs->p_eglCreatePbufferSurface( gl_egl->display, config, attribs );
}

/* A window in use keeps the screen. The caller destroys gl's old surface. */
static BOOL gl_screen_take( struct opengl_drawable *gl, HWND hwnd, BOOL creating )
{
    HWND owner = gl_screen_hwnd;
    BOOL ret, busy = owner && gl_screen_shown && !(creating && owner == hwnd) &&
                     (NtUserGetWindowLongW( owner, GWL_STYLE ) & WS_VISIBLE);  /* not under the lock, it may need win32u's */
    EGLSurface surface;

    pthread_mutex_lock( &gl_screen_lock );
    if (gl_screen && busy)
    {
        pthread_mutex_unlock( &gl_screen_lock );
        return FALSE;
    }
    if (gl_screen)
    {
        surface = gl_screen->surface;
        gl_screen->surface = gl_create_pbuffer( gl_config( gl_screen->format ) );
        gl_funcs->p_eglDestroySurface( gl_egl->display, surface );
        ERR( "hwnd %p gives the screen to hwnd %p\n", owner, hwnd );
        gl_screen = NULL;
        gl_screen_hwnd = 0;
    }
    horizon_video_window_size( 1 );
    surface = gl_funcs->p_eglCreateWindowSurface( gl_egl->display, gl_config( gl->format ), gl_window, NULL );
    if ((ret = !!surface))
    {
        gl->surface = surface;
        gl_screen = gl;
        gl_screen_hwnd = hwnd;
        gl_screen_shown = FALSE;
    }
    else if (creating) ERR( "hwnd %p format %d: eglCreateWindowSurface failed: %#x\n", hwnd, gl->format, gl_funcs->p_eglGetError() );
    pthread_mutex_unlock( &gl_screen_lock );
    return ret;
}

/* The surface goes before anyone else can ask for the screen. */
static void gl_screen_drop( struct opengl_drawable *gl )
{
    pthread_mutex_lock( &gl_screen_lock );
    if (gl_screen == gl)
    {
        gl_screen = NULL;
        gl_screen_hwnd = 0;
    }
    if (gl->surface) gl_funcs->p_eglDestroySurface( gl_egl->display, gl->surface );
    gl->surface = NULL;
    pthread_mutex_unlock( &gl_screen_lock );
}

/* TRUE when gl has the screen and can present. One that just got it has nothing drawn on it yet. */
static BOOL gl_screen_present( struct opengl_drawable *gl, HWND hwnd )
{
    EGLSurface old = gl->surface, read;

    if (gl_screen == gl) return gl_screen_shown = TRUE;
    if (!(NtUserGetWindowLongW( hwnd, GWL_STYLE ) & WS_VISIBLE)) return FALSE;
    read = gl_funcs->p_eglGetCurrentSurface( EGL_READ );
    if (!gl_screen_take( gl, hwnd, FALSE )) return FALSE;
    gl_funcs->p_eglMakeCurrent( gl_egl->display, gl->surface, read == old ? gl->surface : read,
                                gl_funcs->p_eglGetCurrentContext() );
    if (old) gl_funcs->p_eglDestroySurface( gl_egl->display, old );
    screen_surface_added( hwnd );
    ERR( "hwnd %p: took the screen\n", hwnd );
    return FALSE;
}
