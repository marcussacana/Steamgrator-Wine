/* Horizon display driver, linked into win32u. Vulkan and GL use the same window as the framebuffer. */
#if 0
#pragma makedep unix
#endif

#include "config.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdlib.h>
#include <pthread.h>
#include <dlfcn.h>

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "ntgdi.h"
#include "ntuser.h"
#include "wine/gdi_driver.h"
#include "wine/debug.h"
#include "wine/opengl_driver.h"
#include "wine/vulkan.h"
#include "wine/vulkan_driver.h"

WINE_DEFAULT_DEBUG_CHANNEL(horizon);

extern void horizon_video_size( int *width, int *height );
extern void horizon_video_window_size( int gl );
extern void horizon_video_blit( int x, int y, const uint32_t *src, int src_stride, int width, int height );
extern void *horizon_video_take_window(void);
extern void horizon_video_release_window(void);
extern void horizon_video_set_gdi_on_top( int on );
extern int horizon_chain_due(void);
extern void hidpad_pump(void);

static HWND vulkan_hwnd;  /* the window whose Vulkan surface has the screen */
static int vulkan_hwnd_surfaces;  /* a VMR9 presenter adds a second one */

/* a focused GDI window (a message box) goes over the Vulkan one */
static void update_gdi_on_top(void)
{
    HWND fg = NtUserGetForegroundWindow(), vk = vulkan_hwnd;
    int on = 0;

    if (vk && fg) on = NtUserGetAncestor( fg, GA_ROOT ) != NtUserGetAncestor( vk, GA_ROOT );
    /* a hidden window keeping the focus mustn't cover the game */
    if (on && !(NtUserGetWindowLongW( fg, GWL_STYLE ) & WS_VISIBLE)) on = 0;
    horizon_video_set_gdi_on_top( on );
}

extern int horizon_input_poll( int *x, int *y, int *buttons );
extern int horizon_input_keys( unsigned short *vks, int *downs, int max, int *wheel );
extern int horizon_input_text( unsigned short *vks, unsigned short *chars, int *up );
extern void horizon_video_clear( int x, int y, int width, int height );

static int screen_width, screen_height;

static BOOL intersect( RECT *dst, const RECT *a, const RECT *b )
{
    dst->left   = max( a->left, b->left );
    dst->top    = max( a->top, b->top );
    dst->right  = min( a->right, b->right );
    dst->bottom = min( a->bottom, b->bottom );
    return dst->left < dst->right && dst->top < dst->bottom;
}

static BOOL same_rect( const RECT *a, const RECT *b )
{
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

/* visible rects, from WindowPosChanged */
#define MAX_WINDOWS 256
static struct { HWND hwnd; RECT visible; } windows[MAX_WINDOWS];
static pthread_mutex_t windows_lock = PTHREAD_MUTEX_INITIALIZER;

static void set_window_rect( HWND hwnd, const RECT *visible )
{
    int i, free_slot = -1;

    pthread_mutex_lock( &windows_lock );
    for (i = 0; i < MAX_WINDOWS; i++)
    {
        if (windows[i].hwnd == hwnd) break;
        if (!windows[i].hwnd && free_slot < 0) free_slot = i;
    }
    if (i == MAX_WINDOWS) i = free_slot;
    if (i >= 0)
    {
        windows[i].hwnd = hwnd;
        if (visible) windows[i].visible = *visible;
        else windows[i].hwnd = 0;
    }
    pthread_mutex_unlock( &windows_lock );
}

static BOOL get_window_visible( HWND hwnd, RECT *rect )
{
    BOOL ret = FALSE;
    int i;

    pthread_mutex_lock( &windows_lock );
    for (i = 0; i < MAX_WINDOWS; i++)
        if (windows[i].hwnd == hwnd)
        {
            *rect = windows[i].visible;
            ret = TRUE;
            break;
        }
    pthread_mutex_unlock( &windows_lock );
    return ret;
}

/* Nobody paints the desktop here, so clear where the window was. */
static void clear_old_rect( HWND hwnd, const RECT *new_rect )
{
    RECT old;

    if (!get_window_visible( hwnd, &old ) || old.right <= old.left || old.bottom <= old.top) return;
    if (new_rect && same_rect( &old, new_rect )) return;
    horizon_video_clear( old.left, old.top, old.right - old.left, old.bottom - old.top );
}

static BOOL get_window_origin( HWND hwnd, POINT *pt )
{
    BOOL ret = FALSE;
    int i;

    pthread_mutex_lock( &windows_lock );
    for (i = 0; i < MAX_WINDOWS; i++)
        if (windows[i].hwnd == hwnd)
        {
            pt->x = windows[i].visible.left;
            pt->y = windows[i].visible.top;
            ret = TRUE;
            break;
        }
    pthread_mutex_unlock( &windows_lock );
    return ret;
}

static void horizon_surface_set_clip( struct window_surface *surface, const RECT *rects, UINT count )
{
    /* no clipping against other windows yet */
}

/* both rects in window-visible coordinates */
static BOOL horizon_surface_flush( struct window_surface *surface, const RECT *rect, const RECT *dirty,
                                   const BITMAPINFO *color_info, const void *color_bits, BOOL shape_changed,
                                   const BITMAPINFO *shape_info, const void *shape_bits )
{
    int stride = color_info->bmiHeader.biWidth;
    const uint32_t *src;
    POINT origin;
    RECT r;

    if (color_info->bmiHeader.biBitCount != 32)
    {
        TRACE( "hwnd %p: %u bpp, not drawn\n", surface->hwnd, color_info->bmiHeader.biBitCount );
        return TRUE;
    }
    if (!get_window_origin( surface->hwnd, &origin ))
    {
        TRACE( "hwnd %p: no position yet, not drawn\n", surface->hwnd );
        return TRUE;
    }
    if (!intersect( &r, rect, dirty ))
    {
        TRACE( "hwnd %p: rect %s dirty %s don't meet\n", surface->hwnd, wine_dbgstr_rect( rect ), wine_dbgstr_rect( dirty ) );
        return TRUE;
    }
    TRACE( "hwnd %p: blit %s at (%d,%d), width %d\n", surface->hwnd, wine_dbgstr_rect( &r ), (int)origin.x,
           (int)origin.y, stride );

    src = (const uint32_t *)color_bits + (r.top - rect->top) * stride + (r.left - rect->left);
    horizon_video_blit( origin.x + r.left, origin.y + r.top, src, stride,
                        r.right - r.left, r.bottom - r.top );
    return TRUE;
}

static void horizon_surface_destroy( struct window_surface *surface )
{
    TRACE( "surface %p\n", surface );
}

static const struct window_surface_funcs horizon_surface_funcs =
{
    horizon_surface_set_clip,
    horizon_surface_flush,
    horizon_surface_destroy
};

static BOOL HORIZON_CreateWindowSurface( HWND hwnd, BOOL layered, const RECT *surface_rect,
                                         struct window_surface **surface )
{
    char buffer[FIELD_OFFSET( BITMAPINFO, bmiColors[256] )];
    BITMAPINFO *info = (BITMAPINFO *)buffer;
    int width = surface_rect->right - surface_rect->left, height = surface_rect->bottom - surface_rect->top;
    struct window_surface *previous = *surface;

    if (NtUserGetAncestor( hwnd, GA_PARENT ) != NtUserGetDesktopWindow()) return FALSE;  /* top-level only */
    if (previous && previous->funcs == &horizon_surface_funcs &&
        same_rect( &previous->rect, surface_rect )) return TRUE;

    memset( info, 0, sizeof(*info) );
    info->bmiHeader.biSize        = sizeof(info->bmiHeader);
    info->bmiHeader.biWidth       = width;
    info->bmiHeader.biHeight      = -height;  /* top-down */
    info->bmiHeader.biPlanes      = 1;
    info->bmiHeader.biBitCount    = 32;
    info->bmiHeader.biSizeImage   = width * height * 4;
    info->bmiHeader.biCompression = BI_RGB;

    if (previous) window_surface_release( previous );
    *surface = window_surface_create( sizeof(struct window_surface), &horizon_surface_funcs, hwnd,
                                      surface_rect, info, 0 );
    TRACE( "hwnd %p rect %s -> %p\n", hwnd, wine_dbgstr_rect( surface_rect ), *surface );
    return TRUE;
}

/* No window manager to give focus, and some games pause without it. */
static HWND activate_hwnd;

static BOOL can_activate( HWND hwnd )
{
    DWORD style = NtUserGetWindowLongW( hwnd, GWL_STYLE ), ex_style = NtUserGetWindowLongW( hwnd, GWL_EXSTYLE );

    if (!(style & WS_VISIBLE) || (style & (WS_DISABLED | WS_CHILD))) return FALSE;
    return !(ex_style & (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW));
}

/* an active window can still lack keyboard focus */
static void activate_if_unfocused(void)
{
    static HWND logged;
    DWORD tid = HandleToULong( NtCurrentTeb()->ClientId.UniqueThread );
    GUITHREADINFO info = { .cbSize = sizeof(info) };
    HWND hwnd = activate_hwnd, fg;

    {
        static int calls;
        static DWORD seen[8];
        int i;

        for (i = 0; i < 8 && seen[i] && seen[i] != tid; i++);
        if (i < 8 && !seen[i] && calls++ < 8)
        {
            seen[i] = tid;
            ERR( "first call from %04x: activate_hwnd %p (thread %04x)\n", (int)tid, hwnd,
                 hwnd ? (int)NtUserGetWindowThread( hwnd, NULL ) : 0 );
        }
    }
    if (!hwnd || NtUserGetWindowThread( hwnd, NULL ) != tid) return;
    fg = NtUserGetForegroundWindow();
    NtUserGetGUIThreadInfo( tid, &info );
    if (logged != hwnd)
    {
        logged = hwnd;
        ERR( "hwnd %p: foreground %p, active %p, focus %p, visible %u\n", hwnd, fg, info.hwndActive,
             info.hwndFocus, !!(NtUserGetWindowLongW( hwnd, GWL_STYLE ) & WS_VISIBLE) );
    }
    if (!can_activate( hwnd )) return;
    if (!fg || !(NtUserGetWindowLongW( fg, GWL_STYLE ) & WS_VISIBLE))
    {
        ERR( "foreground %p: activating %p\n", fg, hwnd );
        NtUserSetForegroundWindow( hwnd );
        return;
    }
    if (fg == hwnd && info.hwndActive == hwnd && !info.hwndFocus)
    {
        ERR( "hwnd %p active without focus: focusing it\n", hwnd );
        NtUserSetFocus( hwnd );
    }
    if (fg == hwnd && info.hwndFocus == hwnd)
    {
        /* Some games wait for a first mouse move. */
        static HWND moved_for;
        if (moved_for != hwnd)
        {
            extern int horizon_video_cursor( int *x, int *y, int *w, int *h, const uint32_t **pixels );
            INPUT input = { .type = INPUT_MOUSE };
            const uint32_t *pixels;
            int x, y, w, h;

            moved_for = hwnd;
            horizon_video_cursor( &x, &y, &w, &h, &pixels );
            input.mi.dx = x;
            input.mi.dy = y;
            input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
            ERR( "hwnd %p focused: pointer placed at %d,%d\n", hwnd, x, y );
            NtUserSendHardwareInput( 0, 0, &input, 0 );
        }
    }
}

static void HORIZON_WindowPosChanged( HWND hwnd, HWND insert_after, HWND owner_hint, UINT swp_flags,
                                      const struct window_rects *new_rects, struct window_surface *surface )
{
    if (NtUserGetAncestor( hwnd, GA_PARENT ) != NtUserGetDesktopWindow()) return;
    TRACE( "hwnd %p visible %s flags %#x\n", hwnd, wine_dbgstr_rect( &new_rects->visible ), swp_flags );
    if (swp_flags & SWP_HIDEWINDOW)
    {
        clear_old_rect( hwnd, NULL );
        set_window_rect( hwnd, NULL );
        update_gdi_on_top();
        return;
    }
    /* WS_VISIBLE may not be set yet: activate_if_unfocused checks it */
    if ((swp_flags & SWP_SHOWWINDOW) &&
        !(NtUserGetWindowLongW( hwnd, GWL_EXSTYLE ) & (WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW)))
    {
        ERR( "hwnd %p shown (flags %#x): the window to keep focused\n", hwnd, swp_flags );
        activate_hwnd = hwnd;
    }
    clear_old_rect( hwnd, &new_rects->visible );
    set_window_rect( hwnd, &new_rects->visible );
    update_gdi_on_top();
}

static void HORIZON_ActivateWindow( HWND hwnd, HWND previous )
{
    TRACE( "hwnd %p previous %p (vulkan %p)\n", hwnd, previous, vulkan_hwnd );
    update_gdi_on_top();
}

static void HORIZON_DestroyWindow( HWND hwnd )
{
    clear_old_rect( hwnd, NULL );
    set_window_rect( hwnd, NULL );
    if (hwnd == vulkan_hwnd) { vulkan_hwnd = 0; vulkan_hwnd_surfaces = 0; }
    if (hwnd == activate_hwnd) activate_hwnd = 0;
    update_gdi_on_top();
}

static BOOL HORIZON_CreateWindow( HWND hwnd )
{
    return TRUE;
}

static BOOL HORIZON_CreateDesktop( const WCHAR *name, UINT width, UINT height )
{
    return TRUE;
}

static UINT HORIZON_UpdateDisplayDevices( const struct gdi_device_manager *device_manager, void *param )
{
    static const DWORD source_flags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE |
                                      DISPLAY_DEVICE_VGA_COMPATIBLE;
    struct pci_id pci_id = { 0 };
    struct gdi_monitor monitor = { 0 };
    DEVMODEW mode = { 0 }, current;

    monitor.rc_monitor.right = screen_width;
    monitor.rc_monitor.bottom = screen_height;
    monitor.rc_work = monitor.rc_monitor;
    mode.dmSize = sizeof(mode);
    mode.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL |
                    DM_DISPLAYFLAGS | DM_DISPLAYFREQUENCY;
    mode.dmBitsPerPel = 32;
    mode.dmPelsWidth = screen_width;
    mode.dmPelsHeight = screen_height;
    mode.dmDisplayFrequency = 60;
    current = mode;
    current.dmFields |= DM_POSITION;

    device_manager->add_gpu( "Horizon", &pci_id, NULL, param );
    device_manager->add_source( "Default", source_flags, NtUserGetSystemDpiForProcess( NULL ), param );
    device_manager->add_monitor( &monitor, param );
    device_manager->add_modes( &current, 1, &mode, param );
    return STATUS_SUCCESS;
}

static LONG HORIZON_ChangeDisplaySettings( LPDEVMODEW displays, LPCWSTR primary_name, HWND hwnd,
                                           DWORD flags, LPVOID lpvoid )
{
    return DISP_CHANGE_SUCCESSFUL;
}

/* one surface at a time owns the screen */

typedef struct
{
    VkStructureType sType;
    const void *pNext;
    VkFlags flags;
    void *window;
} vi_surface_create_info;  /* VkViSurfaceCreateInfoNN: not in Wine's headers */
#define VI_SURFACE_CREATE_INFO_NN ((VkStructureType)1000062000)
typedef VkResult (VKAPI_PTR *create_vi_surface_fn)( VkInstance, const vi_surface_create_info *,
                                                    const VkAllocationCallbacks *, VkSurfaceKHR * );

static PFN_vkGetInstanceProcAddr p_vkGetInstanceProcAddr;

static void horizon_client_destroy( struct client_surface *client )
{
    TRACE( "%p\n", client );
    if (client->hwnd == vulkan_hwnd && !--vulkan_hwnd_surfaces) vulkan_hwnd = 0;
    horizon_video_release_window();
    update_gdi_on_top();
}

static void horizon_client_noop( struct client_surface *client )
{
}

static void horizon_client_present( struct client_surface *client, HDC hdc )
{
}

static const struct client_surface_funcs horizon_client_funcs =
{
    .destroy = horizon_client_destroy,
    .detach = horizon_client_noop,
    .update = horizon_client_noop,
    .present = horizon_client_present,
};

static VkResult horizon_vulkan_surface_create( HWND hwnd, BOOL raw, const struct vulkan_instance *instance,
                                               VkSurfaceKHR *handle, struct client_surface **client )
{
    vi_surface_create_info info = { VI_SURFACE_CREATE_INFO_NN };
    create_vi_surface_fn create;
    VkResult res;

    create = (create_vi_surface_fn)p_vkGetInstanceProcAddr( instance->host.instance, "vkCreateViSurfaceNN" );
    if (!create)
    {
        ERR( "no vkCreateViSurfaceNN\n" );
        return VK_ERROR_EXTENSION_NOT_PRESENT;
    }
    if (!(*client = client_surface_create( sizeof(struct client_surface), &horizon_client_funcs, hwnd )))
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    info.window = horizon_video_take_window();
    horizon_video_window_size( 0 );
    res = create( instance->host.instance, &info, NULL, handle );
    ERR( "hwnd %p: vkCreateViSurfaceNN %d\n", hwnd, res );
    if (res)
    {
        client_surface_release( *client );
        *client = NULL;
    }
    else
    {
        if (vulkan_hwnd != hwnd) vulkan_hwnd_surfaces = 0;
        vulkan_hwnd = hwnd;
        vulkan_hwnd_surfaces++;
        update_gdi_on_top();
    }
    return res;
}

static VkBool32 horizon_get_physical_device_presentation_support( struct vulkan_physical_device *physical_device,
                                                                  uint32_t index )
{
    return VK_TRUE;
}

static void horizon_map_instance_extensions( struct vulkan_instance_extensions *extensions )
{
    /* vi_surface itself is added to the host instance in win32u */
    if (extensions->has_VK_KHR_win32_surface) extensions->has_VK_KHR_surface = 1;
    if (extensions->has_VK_KHR_surface) extensions->has_VK_KHR_win32_surface = 1;
}

static void horizon_map_device_extensions( struct vulkan_device_extensions *extensions )
{
}

static const struct vulkan_driver_funcs horizon_vulkan_funcs =
{
    .p_vulkan_surface_create = horizon_vulkan_surface_create,
    .p_get_physical_device_presentation_support = horizon_get_physical_device_presentation_support,
    .p_map_instance_extensions = horizon_map_instance_extensions,
    .p_map_device_extensions = horizon_map_device_extensions,
};

static UINT HORIZON_VulkanInit( UINT version, void *vulkan_handle, const struct vulkan_driver_funcs **driver_funcs )
{
    if (version != WINE_VULKAN_DRIVER_VERSION)
    {
        ERR( "version mismatch, win32u wants %u but driver has %u\n", version, WINE_VULKAN_DRIVER_VERSION );
        return STATUS_INVALID_PARAMETER;
    }
    if (!(p_vkGetInstanceProcAddr = dlsym( vulkan_handle, "vkGetInstanceProcAddr" )))
        return STATUS_NOT_SUPPORTED;
    *driver_funcs = &horizon_vulkan_funcs;
    return STATUS_SUCCESS;
}

/* win32u's egldrv does the rest, only the window surface is ours */

static const struct egl_platform *gl_egl;
static const struct opengl_funcs *gl_funcs;
static struct opengl_driver_funcs horizon_gl_driver_funcs;
static void *gl_window;

static EGLConfig gl_config( int format )
{
    return gl_egl->configs[(format - 1) % gl_egl->config_count];
}

/* horizon_client_destroy uncounts it */
static void screen_surface_added( HWND hwnd )
{
    if (vulkan_hwnd != hwnd) vulkan_hwnd_surfaces = 0;
    vulkan_hwnd = hwnd;
    vulkan_hwnd_surfaces++;
    update_gdi_on_top();
}

#include "horizon_gl_screen.h"

static void horizon_gl_init_egl_platform( struct egl_platform *platform )
{
    /* type 0: win32u opens EGL_DEFAULT_DISPLAY */
    gl_egl = platform;
}

static void horizon_gl_drawable_destroy( struct opengl_drawable *base )
{
    TRACE( "%s\n", debugstr_opengl_drawable( base ) );
    gl_screen_drop( base );
}

static void horizon_gl_drawable_flush( struct opengl_drawable *base, UINT flags )
{
    if (flags & GL_FLUSH_INTERVAL) gl_funcs->p_eglSwapInterval( gl_egl->display, abs( base->interval ) );
}

static BOOL horizon_gl_drawable_swap( struct opengl_drawable *base )
{
    if (!gl_screen_present( base, base->client->hwnd )) return TRUE;
    if (!gl_funcs->p_eglSwapBuffers( gl_egl->display, base->surface ))
        WARN( "eglSwapBuffers failed: %#x\n", gl_funcs->p_eglGetError() );
    return TRUE;
}

static const struct opengl_drawable_funcs horizon_gl_drawable_funcs =
{
    .destroy = horizon_gl_drawable_destroy,
    .flush = horizon_gl_drawable_flush,
    .swap = horizon_gl_drawable_swap,
};

static BOOL horizon_gl_surface_create( HWND hwnd, BOOL raw, int format, struct opengl_drawable **drawable )
{
    struct opengl_drawable *previous = *drawable, *gl;
    struct client_surface *client;
    BOOL screen;

    if (previous && previous->format == format) return TRUE;
    if (!gl_egl || !gl_egl->config_count || format < 1) return FALSE;

    /* the window's old surface has to give the screen back first */
    if (previous)
    {
        opengl_drawable_release( previous );
        *drawable = NULL;
    }
    /* take it first, the surface's destroy gives it back */
    gl_window = horizon_video_take_window();
    if (!(client = client_surface_create( sizeof(struct client_surface), &horizon_client_funcs, hwnd )))
    {
        horizon_video_release_window();
        return FALSE;
    }
    gl = opengl_drawable_create( sizeof(*gl), &horizon_gl_drawable_funcs, format, client );
    client_surface_release( client );
    if (!gl) return FALSE;
    gl->buffer_map[0] = GL_BACK_LEFT;
    gl->buffer_map[1] = GL_BACK_RIGHT;
    gl->buffer_map[GL_FRONT - GL_FRONT_LEFT] = GL_BACK;
    gl->buffer_map[GL_FRONT_AND_BACK - GL_FRONT_LEFT] = GL_BACK;

    screen = gl_screen_take( gl, hwnd, TRUE );
    if (!screen) gl->surface = gl_create_pbuffer( gl_config( format ) );
    /* also when not on the screen, as the window's surfaces are counted by its handle */
    if (screen || hwnd == vulkan_hwnd) screen_surface_added( hwnd );
    if (!gl->surface)
    {
        ERR( "hwnd %p format %d: no pbuffer: %#x\n", hwnd, format, gl_funcs->p_eglGetError() );
        opengl_drawable_release( gl );  /* the client surface's destroy gives the window back */
        return FALSE;
    }
    ERR( "hwnd %p: GL %s surface %p, format %d\n", hwnd, screen ? "window" : "offscreen", gl->surface, format );
    *drawable = gl;
    return TRUE;
}

static UINT HORIZON_OpenGLInit( UINT version, const struct opengl_funcs *opengl_funcs,
                                const struct opengl_driver_funcs **driver_funcs )
{
    if (version != WINE_OPENGL_DRIVER_VERSION)
    {
        ERR( "version mismatch, opengl32 wants %u but driver has %u\n", version, WINE_OPENGL_DRIVER_VERSION );
        return STATUS_INVALID_PARAMETER;
    }
    if (!opengl_funcs->egl_handle)
    {
        ERR( "no EGL: OpenGL unavailable\n" );
        return STATUS_NOT_SUPPORTED;
    }
    gl_funcs = opengl_funcs;
    horizon_gl_driver_funcs = **driver_funcs;
    horizon_gl_driver_funcs.p_init_egl_platform = horizon_gl_init_egl_platform;
    horizon_gl_driver_funcs.p_surface_create = horizon_gl_surface_create;
    *driver_funcs = &horizon_gl_driver_funcs;
    ERR( "OpenGL over EGL (OunceVK Zink)\n" );
    return STATUS_SUCCESS;
}

static pthread_mutex_t input_lock = PTHREAD_MUTEX_INITIALIZER;
static int input_buttons;

static BOOL HORIZON_ProcessEvents( DWORD mask )
{
    INPUT input = { .type = INPUT_MOUSE }, wheel_input = { .type = INPUT_MOUSE };
    unsigned short vks[32], text_vks[1], text_chars[1];
    int downs[32], x, y, buttons, moved, wheel = 0, keys, text, text_up = 0, i;

    activate_if_unfocused();
    hidpad_pump();
    if (horizon_chain_due())  /* it started another program and stayed, so end it */
    {
        NtTerminateProcess( 0, 0 );
        NtTerminateProcess( GetCurrentProcess(), 0 );
    }
    /* Hold it until everything is sent, or a key could go up before down. */
    if (pthread_mutex_trylock( &input_lock )) return FALSE;
    moved = horizon_input_poll( &x, &y, &buttons );
    keys = horizon_input_keys( vks, downs, ARRAY_SIZE(vks), &wheel );
    text = horizon_input_text( text_vks, text_chars, &text_up );
    if (!moved && !keys && !wheel && !text)
    {
        pthread_mutex_unlock( &input_lock );
        return FALSE;
    }
    /* driver input is in screen pixels, not SendInput's 0..65535 */
    input.mi.dx = x;
    input.mi.dy = y;
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    if ((buttons & 1) && !(input_buttons & 1)) input.mi.dwFlags |= MOUSEEVENTF_LEFTDOWN;
    if (!(buttons & 1) && (input_buttons & 1)) input.mi.dwFlags |= MOUSEEVENTF_LEFTUP;
    if ((buttons & 2) && !(input_buttons & 2)) input.mi.dwFlags |= MOUSEEVENTF_RIGHTDOWN;
    if (!(buttons & 2) && (input_buttons & 2)) input.mi.dwFlags |= MOUSEEVENTF_RIGHTUP;
    if (input.mi.dwFlags & (MOUSEEVENTF_LEFTDOWN | MOUSEEVENTF_LEFTUP | MOUSEEVENTF_RIGHTDOWN | MOUSEEVENTF_RIGHTUP))
        TRACE( "pointer %d,%d buttons %#x\n", x, y, buttons );
    if (input.mi.dwFlags & MOUSEEVENTF_LEFTDOWN)
    {
        static int clicks;
        HWND hwnd = activate_hwnd;
        GUITHREADINFO info = { .cbSize = sizeof(info) };

        if (hwnd && clicks++ < 3 && NtUserGetGUIThreadInfo( NtUserGetWindowThread( hwnd, NULL ), &info ))
            ERR( "click %d at %d,%d: hwnd %p, foreground %p, active %p, focus %p, capture %p\n", clicks, x, y,
                 hwnd, NtUserGetForegroundWindow(), info.hwndActive, info.hwndFocus, info.hwndCapture );
    }
    input_buttons = buttons;
    if (moved) NtUserSendHardwareInput( 0, 0, &input, 0 );
    if (wheel)
    {
        wheel_input.mi.dwFlags = MOUSEEVENTF_WHEEL;
        wheel_input.mi.mouseData = wheel * WHEEL_DELTA;
        NtUserSendHardwareInput( 0, 0, &wheel_input, 0 );
    }
    for (i = 0; i < keys; i++)
    {
        INPUT key = { .type = INPUT_KEYBOARD };
        BYTE vk = vks[i];

        key.ki.wVk = vk;
        key.ki.wScan = NtUserMapVirtualKeyEx( vk, MAPVK_VK_TO_VSC, NtUserGetKeyboardLayout( 0 ) );
        if (!downs[i]) key.ki.dwFlags |= KEYEVENTF_KEYUP;
        if (vk >= VK_PRIOR && vk <= VK_DOWN) key.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        TRACE( "key %#x %s\n", vk, downs[i] ? "down" : "up" );
        NtUserSendHardwareInput( 0, 0, &key, 0 );
    }
    /* the console keyboard's text, each key pressed and released */
    /* DirectInput goes by scan code and VK_PACKET has none, so type real keys when the layout has them. */
    for (i = 0; i < text; i++)
    {
        INPUT key = { .type = INPUT_KEYBOARD }, shift = { .type = INPUT_KEYBOARD };
        HKL layout = NtUserGetKeyboardLayout( 0 );
        WORD scan = text_vks[i] ? text_vks[i] : NtUserVkKeyScanEx( text_chars[i], layout );
        BOOL shifted = FALSE;

        if (text_vks[i] || (scan != 0xffff && !(scan & 0x600)))  /* 0x600: Ctrl/Alt needed, not typed here */
        {
            key.ki.wVk = scan & 0xff;
            key.ki.wScan = NtUserMapVirtualKeyEx( key.ki.wVk, MAPVK_VK_TO_VSC, layout );
            shifted = !text_vks[i] && (scan & 0x100);
        }
        else
        {
            key.ki.wScan = text_chars[i];
            key.ki.dwFlags = KEYEVENTF_UNICODE;
        }
        /* one event per call, so each is held over frames */
        shift.ki.wVk = VK_SHIFT;
        shift.ki.wScan = NtUserMapVirtualKeyEx( VK_SHIFT, MAPVK_VK_TO_VSC, layout );
        if (!text_up)
        {
            if (shifted) NtUserSendHardwareInput( 0, 0, &shift, 0 );
            NtUserSendHardwareInput( 0, 0, &key, 0 );
        }
        else
        {
            key.ki.dwFlags |= KEYEVENTF_KEYUP;
            NtUserSendHardwareInput( 0, 0, &key, 0 );
            if (shifted)
            {
                shift.ki.dwFlags = KEYEVENTF_KEYUP;
                NtUserSendHardwareInput( 0, 0, &shift, 0 );
            }
        }
        TRACE( "text key %#x char %#x %s\n", key.ki.wVk, text_chars[i], text_up ? "up" : "down" );
    }
    pthread_mutex_unlock( &input_lock );
    return TRUE;
}

static const struct user_driver_funcs horizon_driver =
{
    .pChangeDisplaySettings = HORIZON_ChangeDisplaySettings,
    .pUpdateDisplayDevices = HORIZON_UpdateDisplayDevices,
    .pCreateDesktop = HORIZON_CreateDesktop,
    .pCreateWindow = HORIZON_CreateWindow,
    .pDestroyWindow = HORIZON_DestroyWindow,
    .pCreateWindowSurface = HORIZON_CreateWindowSurface,
    .pWindowPosChanged = HORIZON_WindowPosChanged,
    .pActivateWindow = HORIZON_ActivateWindow,
    .pVulkanInit = HORIZON_VulkanInit,
    .pOpenGLInit = HORIZON_OpenGLInit,
    .pProcessEvents = HORIZON_ProcessEvents,
};

void horizon_drv_init(void)
{
    horizon_video_size( &screen_width, &screen_height );
    ERR( "horizon display driver: %dx%d\n", screen_width, screen_height );
    __wine_set_user_driver( &horizon_driver, WINE_GDI_DRIVER_VERSION );
}
