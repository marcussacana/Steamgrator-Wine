/* Entry of the Wine NRO. Every unixlib is linked in and found by basename (hz_dl_register).
 * 
 *   wine.nro [program.exe args...]   default: first line of /steamgrator/wine/run.txt, else hello.exe
 * 
 * stdout/stderr go to sdmc:/steamgrator/wine.log. Build without -include horizon.h. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/iosupport.h>  /* __get_handle */
#include <switch.h>  /* socketInitializeDefault */
#include <hzposix.h>

extern void __wine_main( int argc, char *argv[] );        /* dlls/ntdll/unix/loader.c */
extern int horizon_dosdevices_init( const char *prefix );  /* horizon_dosdev.c */
extern int horizon_identity_init(void);
extern int horizon_remote_start(void);
extern void horizon_remote_shutdown(void);
extern void horizon_accel_startup(void);                   /* horizon_accel.c */
extern int horizon_register_net_unixlibs(void);            /* horizon_unixlibs_net.c */
extern int horizon_register_crypto_unixlibs(void);         /* horizon_unixlibs_crypto.c */
extern const void *fex_unix_call_funcs[];                  /* fex_unixlib.c */

/* Wine looks the table up by this name, only the C symbol is renamed */
static const hz_dl_sym fex_syms[] = { { "__wine_unix_call_funcs", (void *)fex_unix_call_funcs }, { NULL, NULL } };
/* 32-bit processes ask for the wow64 table, without it the load fails with 0xc0000139 */
extern const void *ws2_32_unix_call_funcs[], *ws2_32_unix_call_wow64_funcs[];  /* dlls/ws2_32/unixlib.o, renamed in stage nro */
static const hz_dl_sym ws2_32_syms[] = { { "__wine_unix_call_funcs", (void *)ws2_32_unix_call_funcs },
                                         { "__wine_unix_call_wow64_funcs", (void *)ws2_32_unix_call_wow64_funcs }, { NULL, NULL } };
extern const void *win32u_unix_call_funcs[];               /* dlls/win32u/syscall.o, renamed in stage nro */
static const hz_dl_sym win32u_syms[] = { { "__wine_unix_call_funcs", (void *)win32u_unix_call_funcs }, { NULL, NULL } };
extern const void *winevulkan_unix_call_funcs[], *winevulkan_unix_call_wow64_funcs[];  /* dlls/winevulkan/vulkan.o, renamed in stage nro */
static const hz_dl_sym winevulkan_syms[] = { { "__wine_unix_call_funcs", (void *)winevulkan_unix_call_funcs },
                                             { "__wine_unix_call_wow64_funcs", (void *)winevulkan_unix_call_wow64_funcs }, { NULL, NULL } };
extern const void *opengl32_unix_call_funcs[], *opengl32_unix_call_wow64_funcs[];  /* dlls/opengl32/unix_*.o, renamed in stage nro */
static const hz_dl_sym opengl32_syms[] = { { "__wine_unix_call_funcs", (void *)opengl32_unix_call_funcs },
                                           { "__wine_unix_call_wow64_funcs", (void *)opengl32_unix_call_wow64_funcs }, { NULL, NULL } };
extern const void *wineoss_unix_call_funcs[], *wineoss_unix_call_wow64_funcs[];  /* dlls/wineoss.drv/oss.c (stage audio), renamed in stage nro */
static const hz_dl_sym wineoss_syms[] = { { "__wine_unix_call_funcs", (void *)wineoss_unix_call_funcs },
                                          { "__wine_unix_call_wow64_funcs", (void *)wineoss_unix_call_wow64_funcs }, { NULL, NULL } };
extern const void *winegstreamer_unix_call_funcs[], *winegstreamer_unix_call_wow64_funcs[];  /* dlls/winegstreamer unix side (stage gst), renamed in stage nro */
static const hz_dl_sym winegstreamer_syms[] = { { "__wine_unix_call_funcs", (void *)winegstreamer_unix_call_funcs },
                                                { "__wine_unix_call_wow64_funcs", (void *)winegstreamer_unix_call_wow64_funcs }, { NULL, NULL } };
/* What win32u dlsyms from SONAME_LIBVULKAN. No Vulkan headers, only the addresses matter. */
extern void vkGetInstanceProcAddr(void);
extern void vkGetDeviceProcAddr(void);
/* OunceVK's EGL as libEGL.so.1. win32u dlsyms these two and gets the rest from eglGetProcAddress. */
extern void eglGetProcAddress(void);
extern void eglQueryString(void);
static const hz_dl_sym libegl_syms[] =
{
    { "eglGetProcAddress", (void *)eglGetProcAddress },
    { "eglQueryString", (void *)eglQueryString },
    { NULL, NULL }
};

static const hz_dl_sym libvulkan_syms[] =
{
    { "vkGetInstanceProcAddr", (void *)vkGetInstanceProcAddr },
    { "vkGetDeviceProcAddr", (void *)vkGetDeviceProcAddr },
    { NULL, NULL }
};

/* What win32u's freetype.c dlsyms from SONAME_LIBFREETYPE. Addresses only. */
extern void FT_Done_Face(void);
extern void FT_Get_Char_Index(void);
extern void FT_Get_First_Char(void);
extern void FT_Get_Next_Char(void);
extern void FT_Get_Sfnt_Name(void);
extern void FT_Get_Sfnt_Name_Count(void);
extern void FT_Get_Sfnt_Table(void);
extern void FT_Get_TrueType_Engine_Type(void);
extern void FT_Get_WinFNT_Header(void);
extern void FT_Init_FreeType(void);
extern void FT_Library_SetLcdFilter(void);
extern void FT_Library_Version(void);
extern void FT_Load_Glyph(void);
extern void FT_Load_Sfnt_Table(void);
extern void FT_Matrix_Multiply(void);
extern void FT_MulDiv(void);
extern void FT_MulFix(void);
extern void FT_New_Face(void);
extern void FT_New_Memory_Face(void);
extern void FT_Outline_Embolden(void);
extern void FT_Outline_Get_Bitmap(void);
extern void FT_Outline_Get_CBox(void);
extern void FT_Outline_Transform(void);
extern void FT_Outline_Translate(void);
extern void FT_Property_Set(void);
extern void FT_Render_Glyph(void);
extern void FT_Set_Charmap(void);
extern void FT_Set_Pixel_Sizes(void);
extern void FT_Vector_Length(void);
extern void FT_Vector_Transform(void);
extern void FT_Vector_Unit(void);
static const hz_dl_sym libfreetype_syms[] =
{
    { "FT_Done_Face", (void *)FT_Done_Face },
    { "FT_Get_Char_Index", (void *)FT_Get_Char_Index },
    { "FT_Get_First_Char", (void *)FT_Get_First_Char },
    { "FT_Get_Next_Char", (void *)FT_Get_Next_Char },
    { "FT_Get_Sfnt_Name", (void *)FT_Get_Sfnt_Name },
    { "FT_Get_Sfnt_Name_Count", (void *)FT_Get_Sfnt_Name_Count },
    { "FT_Get_Sfnt_Table", (void *)FT_Get_Sfnt_Table },
    { "FT_Get_TrueType_Engine_Type", (void *)FT_Get_TrueType_Engine_Type },
    { "FT_Get_WinFNT_Header", (void *)FT_Get_WinFNT_Header },
    { "FT_Init_FreeType", (void *)FT_Init_FreeType },
    { "FT_Library_SetLcdFilter", (void *)FT_Library_SetLcdFilter },
    { "FT_Library_Version", (void *)FT_Library_Version },
    { "FT_Load_Glyph", (void *)FT_Load_Glyph },
    { "FT_Load_Sfnt_Table", (void *)FT_Load_Sfnt_Table },
    { "FT_Matrix_Multiply", (void *)FT_Matrix_Multiply },
    { "FT_MulDiv", (void *)FT_MulDiv },
    { "FT_MulFix", (void *)FT_MulFix },
    { "FT_New_Face", (void *)FT_New_Face },
    { "FT_New_Memory_Face", (void *)FT_New_Memory_Face },
    { "FT_Outline_Embolden", (void *)FT_Outline_Embolden },
    { "FT_Outline_Get_Bitmap", (void *)FT_Outline_Get_Bitmap },
    { "FT_Outline_Get_CBox", (void *)FT_Outline_Get_CBox },
    { "FT_Outline_Transform", (void *)FT_Outline_Transform },
    { "FT_Outline_Translate", (void *)FT_Outline_Translate },
    { "FT_Property_Set", (void *)FT_Property_Set },
    { "FT_Render_Glyph", (void *)FT_Render_Glyph },
    { "FT_Set_Charmap", (void *)FT_Set_Charmap },
    { "FT_Set_Pixel_Sizes", (void *)FT_Set_Pixel_Sizes },
    { "FT_Vector_Length", (void *)FT_Vector_Length },
    { "FT_Vector_Transform", (void *)FT_Vector_Transform },
    { "FT_Vector_Unit", (void *)FT_Vector_Unit },
    { NULL, NULL }
};

#define WINE_DIR "/steamgrator/wine"

/* horizon_chain.c: a launcher and its game, one after the other */
extern void horizon_chain_launch_env( const char *line );
extern void horizon_chain_return_path( const char *path );
extern void horizon_chain_init( const char *self, const char *program );

/* hbmenu passes no arguments. run.txt has a Unix path on the SD */
static char *default_program(void)
{
    static char def_exe[] = WINE_DIR "/hello.exe";
    static char path[512];
    FILE *f = fopen( "sdmc:" WINE_DIR "/run.txt", "r" );
    size_t len;

    if (!f) return def_exe;
    if (!fgets( path, sizeof(path), f )) path[0] = 0;
    fclose( f );
    len = strlen( path );
    while (len && (path[len - 1] == '\n' || path[len - 1] == '\r' || path[len - 1] == ' ')) path[--len] = 0;
    return len ? path : def_exe;
}

/* The app leaves its NRO path in return.txt so the game ends back in it instead of hbmenu.
 * Read once and removed, a later run from hbmenu must not go there. */
static void set_return_nro(void)
{
    static char path[512], args[600];
    FILE *f = fopen( "sdmc:" WINE_DIR "/return.txt", "r" );
    size_t len;

    if (!f) return;
    if (!fgets( path, sizeof(path), f )) path[0] = 0;
    fclose( f );
    remove( "sdmc:" WINE_DIR "/return.txt" );
    len = strlen( path );
    while (len && (path[len - 1] == '\n' || path[len - 1] == '\r' || path[len - 1] == ' ')) path[--len] = 0;
    if (!len || !envHasNextLoad()) return;
    horizon_chain_return_path( path );
    snprintf( args, sizeof(args), "\"%s\"", path );
    fprintf( stderr, "nro: returns to %s on exit: rc %#x\n", path, envSetNextLoad( path, args ) );
}

/* Steam environment left by the app, Wine copies it into the game's. Read once and removed, it holds the token. */
static int load_launch_env(void)
{
    char line[4600];
    int n = 0;
    FILE *f = fopen( "sdmc:" WINE_DIR "/launch.env", "r" );

    if (!f) return 0;
    while (fgets( line, sizeof(line), f ))
    {
        char *eq = strchr( line, '=' );
        size_t len = strlen( line );
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
        if (!eq || eq == line) continue;
        horizon_chain_launch_env( line );
        *eq = 0;
        setenv( line, eq + 1, 1 );
        fprintf( stderr, "nro: launch.env %s%s\n", line, strstr( line, "TOKEN" ) ? " (set)" : "" );
        n++;
    }
    fclose( f );
    remove( "sdmc:" WINE_DIR "/launch.env" );
    return n;
}

/* steam_api finds the client through HKCU\Software\Valve\Steam\ActiveProcess: pid must be alive
 * (the first process is 0x20) and ActiveUser non-zero.
 * Appended to user.reg before the wineserver loads it, a later section of a key wins. */
static void seed_steam( const char *prefix )
{
    char path[512];
    FILE *f;
    long size = 0;

    if (!prefix || !getenv( "SteamAppId" )) return;
    snprintf( path, sizeof(path), "%s/user.reg", prefix );
    if ((f = fopen( path, "rb" )))
    {
        fseek( f, 0, SEEK_END );
        size = ftell( f );
        fclose( f );
    }
    if (!(f = fopen( path, size > 0 ? "ab" : "wb" )))
    {
        fprintf( stderr, "nro: steam: can't open %s\n", path );
        return;
    }
    if (size <= 0) fputs( "WINE REGISTRY Version 2\n;; All keys relative to \\\\User\\\\S-1-5-21-0-0-0-1000\n\n#arch=win64\n", f );
    fprintf( f, "\n[Software\\\\Valve\\\\Steam\\\\ActiveProcess] 1797183057\n"
                "\"ActiveUser\"=dword:00000001\n\"pid\"=dword:00000020\n"
                "\"SteamClientDll\"=\"Z:\\\\steamgrator\\\\wine\\\\steam\\\\steamclient.dll\"\n"
                "\"SteamClientDll64\"=\"Z:\\\\steamgrator\\\\wine\\\\steam\\\\steamclient64.dll\"\n" );
    fclose( f );
    fprintf( stderr, "nro: steam: app %s, client Z:\\steamgrator\\wine\\steam\\steamclient64.dll, proxy %s\n",
             getenv( "SteamAppId" ), getenv( "STEAMGRATOR_PROXY" ) ? getenv( "STEAMGRATOR_PROXY" ) : "(none)" );
}

extern int relocgen_sidecar_name( const char *exe, char *buf, size_t cap );
extern int relocgen_sidecar( const char *exe_path, const char *out_dir, char *err, size_t errcap );
extern size_t relocgen_peak_bytes(void);
extern size_t relocgen_last_count(void);

/* An i386 exe without relocations can't load at its base, nothing maps below 0x8000000.
 * Make the .sgreloc sidecar on the first run, the game's files stay untouched. */
static void make_reloc_sidecar( const char *program )
{
    char exe[600], name[32], out[96], err[256];
    struct stat st;
    u64 t0;
    int rc;

    if (program[0] != '/') return;
    snprintf( exe, sizeof(exe), "sdmc:%s", program );
    if (relocgen_sidecar_name( exe, name, sizeof(name) ) != 1) return;   /* has relocations, or not a PE */
    snprintf( out, sizeof(out), "sdmc:/steamgrator/relocs/%s", name );
    if (!stat( out, &st )) return;
    mkdir( "sdmc:/steamgrator/relocs", 0777 );
    fprintf( stderr, "nro: relocgen: %s has no relocations; making %s\n", program, name );
    t0 = armGetSystemTick();
    rc = relocgen_sidecar( exe, "sdmc:/steamgrator/relocs", err, sizeof(err) );
    fprintf( stderr, "nro: relocgen: rc %d, %lu relocations, %lu ms, peak %lu KB%s%s\n", rc,
             (unsigned long)relocgen_last_count(), (unsigned long)(armTicksToNs( armGetSystemTick() - t0 ) / 1000000),
             (unsigned long)(relocgen_peak_bytes() >> 10), rc < 0 ? ": " : "", rc < 0 ? err : "" );
}

static int is_i386_program( const char *path )
{
    char sd[600];
    unsigned char hdr[0x40], nt[6];
    unsigned int lfanew;
    FILE *f;
    int ret = 0;

    if (path[0] != '/') return 0;
    snprintf( sd, sizeof(sd), "sdmc:%s", path );
    if (!(f = fopen( sd, "rb" ))) return 0;
    if (fread( hdr, 1, sizeof(hdr), f ) == sizeof(hdr) && hdr[0] == 'M' && hdr[1] == 'Z')
    {
        lfanew = hdr[0x3c] | hdr[0x3d] << 8 | hdr[0x3e] << 16 | (unsigned int)hdr[0x3f] << 24;
        if (!fseek( f, lfanew, SEEK_SET ) && fread( nt, 1, sizeof(nt), f ) == sizeof(nt) &&
            !memcmp( nt, "PE\0\0", 4 ))
            ret = (nt[4] | nt[5] << 8) == 0x14c;
    }
    fclose( f );
    return ret;
}

/* WoW64: the 32-bit side must live below 2 GiB (4 GiB if large address aware), so put the whole arena there.
 * Must run before the first mmap. */
static void setup_wow64_arena( const char *program )
{
    static const uintptr_t bases[] = { 0x10000000, 0x20000000, 0x30000000 };
    unsigned int i;
    size_t size;

    if (!is_i386_program( program )) return;
    for (i = 0; i < sizeof(bases) / sizeof(bases[0]); i++)
        for (size = 0x7f000000 - bases[i]; size >= ((size_t)512 << 20); size -= (size_t)256 << 20)
            if (!hz_mmap_init_fixed( bases[i], size ))
            {
                fprintf( stderr, "nro: i386 program, WoW64 arena at %#lx, %zu MB\n", (unsigned long)bases[i], size >> 20 );
                return;
            }
    fprintf( stderr, "nro: i386 program but no WoW64 arena below 2 GiB (errno %d)\n", errno );
}

/* The kernel places alias, heap and stack at random. If one covers an address Wine needs fixed,
 * RO fails with 0xdc01. Log this run's layout. */
static void log_address_space(void)
{
    static const struct { const char *name; u32 addr, size; } regions[] =
    {
        { "aslr", InfoType_AslrRegionAddress, InfoType_AslrRegionSize },
        { "alias", InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
        { "heap", InfoType_HeapRegionAddress, InfoType_HeapRegionSize },
        { "stack", InfoType_StackRegionAddress, InfoType_StackRegionSize },
    };
    unsigned int i;

    for (i = 0; i < sizeof(regions) / sizeof(regions[0]); i++)
    {
        u64 addr = 0, size = 0;
        svcGetInfo( &addr, regions[i].addr, CUR_PROCESS_HANDLE, 0 );
        svcGetInfo( &size, regions[i].size, CUR_PROCESS_HANDLE, 0 );
        fprintf( stderr, "nro: %s region 0x%llx-0x%llx\n", regions[i].name,
                 (unsigned long long)addr, (unsigned long long)(addr + size) );
    }
}

/* First 64 KiB aligned address >= a that misses the kernel's alias, heap and stack regions.
 * Fixed maps inside them are refused (0xdc01). */
uintptr_t horizon_skip_kernel_regions( uintptr_t a, size_t size )
{
    static const u32 kinds[][2] = {
        { InfoType_AliasRegionAddress, InfoType_AliasRegionSize },
        { InfoType_HeapRegionAddress, InfoType_HeapRegionSize },
        { InfoType_StackRegionAddress, InfoType_StackRegionSize },
    };
    unsigned int i, moved;

    a = (a + 0xffff) & ~(uintptr_t)0xffff;
    do
    {
        moved = 0;
        for (i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++)
        {
            u64 base = 0, len = 0;
            if (R_FAILED( svcGetInfo( &base, kinds[i][0], CUR_PROCESS_HANDLE, 0 ) ) ||
                R_FAILED( svcGetInfo( &len, kinds[i][1], CUR_PROCESS_HANDLE, 0 ) ) || !len) continue;
            if (a < base + len && a + size > base)
            {
                a = (uintptr_t)((base + len + 0xffff) & ~(u64)0xffff);
                moved = 1;
            }
        }
    } while (moved);
    return a;
}

/* HZ_PROBE_LOW=1: log the low 4 GB and whether a fixed map at 0x400000 works */
static void probe_low_memory(void)
{
    static const u64 addrs[] = { 0x0, 0x10000, 0x400000, 0x1000000, 0x7ff0000, 0x8000000, 0x10000000,
                                 0x40000000, 0x7fff0000, 0xfff00000 };
    const char *s = getenv( "HZ_PROBE_LOW" );
    unsigned int i;

    if (!s || *s != '1') return;
    for (i = 0; i < sizeof(addrs) / sizeof(addrs[0]); i++)
    {
        MemoryInfo mi;
        u32 pi;
        Result rc = svcQueryMemory( &mi, &pi, addrs[i] );
        fprintf( stderr, "nro: probe 0x%llx: rc %#x region 0x%llx-0x%llx type %#x perm %#x\n",
                 (unsigned long long)addrs[i], rc, (unsigned long long)mi.addr,
                 (unsigned long long)(mi.addr + mi.size), mi.type, mi.perm );
    }
    {
        void *p = hz_map_fixed( (void *)0x400000, 0x10000, HZ_PROT_READ | HZ_PROT_WRITE );
        fprintf( stderr, "nro: probe map 0x400000: %p errno %d\n", p, p == HZ_MAP_FAILED ? errno : 0 );
        if (p != HZ_MAP_FAILED) hz_unmap_fixed( p, 0x10000 );
        p = hz_map_fixed( (void *)0x10000000, 0x10000, HZ_PROT_READ | HZ_PROT_WRITE );
        fprintf( stderr, "nro: probe map 0x10000000: %p errno %d\n", p, p == HZ_MAP_FAILED ? errno : 0 );
        if (p != HZ_MAP_FAILED) hz_unmap_fixed( p, 0x10000 );
    }
}

/* sdmc:/steamgrator/wine/env.txt, one KEY=VALUE per line, '#' comments.
 * Loaded before the defaults below, which never overwrite. */
static void load_env_file(void)
{
    char line[512];
    FILE *f = fopen( "sdmc:" WINE_DIR "/env.txt", "r" );

    if (!f) return;
    while (fgets( line, sizeof(line), f ))
    {
        size_t len = strlen( line );
        char *eq;

        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ')) line[--len] = 0;
        if (!len || line[0] == '#' || !(eq = strchr( line, '=' )) || eq == line) continue;
        *eq = 0;
        setenv( line, eq + 1, 1 );
        fprintf( stderr, "nro: env.txt %s=%s\n", line, eq + 1 );
    }
    fclose( f );
}

/* hbloader reuses the heap for the next NRO, so nothing mapped here may outlive the exit
 * and no other thread may keep running on that memory. */
extern int FEXUnixLib_HorizonJitReleaseAll(void);  /* fex/src/Source/Windows/UnixLib/FEXUnixLibHorizonJit.cpp */
extern void horizon_vulkan_release_host_memory(void);
extern void horizon_audio_shutdown(void);
extern void __malloc_lock( struct _reent *r );

/* write(2) only: a paused thread may hold the stderr lock */
static void exit_log( const char *line )
{
    write( 2, line, strlen( line ) );
    write( 2, "\n", 1 );
}

static void exit_drivers(void);
static Thread exit_watchdog_thread;
static int exit_watchdog_started;
static UEvent exit_watchdog_done;

/* registered first so it runs last, after the wineserver stops and sockets close */
static void release_process_memory(void)
{
    char line[160];
    int paused, jits, mem, ended;

    /* first, while the driver's threads can still take their locks:
     * pages the GPU maps can't be unmapped from the arena */
    horizon_audio_shutdown();
    horizon_vulkan_release_host_memory();
    /* libounce would close these after NVK's own threads have ended, and hbmenu comes back without a picture */
    exit_drivers();
    __malloc_lock( _REENT );  /* kept: a paused thread may have been inside malloc (recursive for us) */
    hz_set_log( exit_log );
    paused = hz_thread_pause_others();
    jits = FEXUnixLib_HorizonJitReleaseAll();
    mem = hz_mmap_shutdown();
    /* end them: one left paused makes hbloader end the whole process, one resumed runs into freed images */
    ended = hz_thread_end_others();
    snprintf( line, sizeof(line), "nro: exit: paused %d threads (%d ended), closed %d JIT regions, mappings %s",
              paused, ended, jits, mem ? "NOT all released" : "released" );
    exit_log( line );
    /* a plain libnx thread too: wake it and wait */
    if (exit_watchdog_started)
    {
        ueventSignal( &exit_watchdog_done );
        threadWaitForExit( &exit_watchdog_thread );
        threadClose( &exit_watchdog_thread );
    }
    /* svcExitProcess here crashes the console, so the threads have to end */
    if (ended < paused) exit_log( "nro: exit: threads left behind, hbloader may hang" );
}

/* Log whether the GPU driver and window close and how long they take. The SD is still mounted here.
 * Linked with --wrap=__nx_gpu_exit --wrap=__nx_win_exit. */
extern void __real___nx_gpu_exit(void);
extern void __real___nx_win_exit(void);

static void exit_step( const char *what, void (*fn)(void) )
{
    char line[96];
    u64 t0 = armGetSystemTick();
    snprintf( line, sizeof(line), "nro: exit: %s ...", what );
    exit_log( line );
    fn();
    snprintf( line, sizeof(line), "nro: exit: %s done in %llu ms", what,
              (unsigned long long)(armTicksToNs( armGetSystemTick() - t0 ) / 1000000) );
    exit_log( line );
}

/* release_process_memory closes both early, libounce's later calls then do nothing */
static int drivers_closed;

static void exit_drivers(void)
{
    if (drivers_closed++) return;
    exit_step( "GPU driver close (__nx_gpu_exit)", __real___nx_gpu_exit );
    exit_step( "default window close (__nx_win_exit)", __real___nx_win_exit );
}

void __wrap___nx_gpu_exit(void) { exit_drivers(); }
void __wrap___nx_win_exit(void) { exit_drivers(); }

/* Which condvar and mutex each thread waits on, so the exit can wake it: svcGetThreadContext3 loses the condvar.
 * Linked with --wrap=condvarWaitTimeout. Slots are claimed once per handle. */
static struct { u32 handle; uintptr_t cv, mutex; } cond_waits[256];

extern Result __real_condvarWaitTimeout( CondVar *c, Mutex *m, u64 timeout );

static int cond_wait_slot( u32 handle, int claim )
{
    unsigned i, n = sizeof(cond_waits) / sizeof(cond_waits[0]);
    for (i = 0; i < n; i++)
    {
        unsigned s = (handle + i) % n;
        u32 cur = __atomic_load_n( &cond_waits[s].handle, __ATOMIC_ACQUIRE ), zero = 0;
        if (cur == handle) return s;
        if (!cur)
        {
            if (!claim) return -1;
            if (__atomic_compare_exchange_n( &cond_waits[s].handle, &zero, handle, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ))
                return s;
            if (zero == handle) return s;
        }
    }
    return -1;
}

Result __wrap_condvarWaitTimeout( CondVar *c, Mutex *m, u64 timeout )
{
    int s = cond_wait_slot( threadGetCurHandle(), 1 );
    Result rc;
    if (s >= 0)
    {
        __atomic_store_n( &cond_waits[s].mutex, (uintptr_t)m, __ATOMIC_RELAXED );
        __atomic_store_n( &cond_waits[s].cv, (uintptr_t)c, __ATOMIC_RELEASE );
    }
    rc = __real_condvarWaitTimeout( c, m, timeout );
    if (s >= 0) __atomic_store_n( &cond_waits[s].cv, 0, __ATOMIC_RELEASE );
    return rc;
}

int hz_cond_wait_lookup( uintptr_t handle, uintptr_t *cv, uintptr_t *mutex )
{
    int s = cond_wait_slot( (u32)handle, 0 );
    if (s < 0) return -1;
    *cv = __atomic_load_n( &cond_waits[s].cv, __ATOMIC_ACQUIRE );
    *mutex = __atomic_load_n( &cond_waits[s].mutex, __ATOMIC_RELAXED );
    return 0;
}

/* GLib, GStreamer and FFmpeg threads come from newlib's pthreads, outside hzposix's list.
 * Attach them so the exit can end them too. Wine's threads attach again, harmless.
 * Linked with --wrap=pthread_create. */
struct hz_pthread_start { void *(*func)(void *); void *arg; };

extern int __real_pthread_create( pthread_t *thread, const pthread_attr_t *attr, void *(*func)(void *), void *arg );

static void *hz_pthread_trampoline( void *param )
{
    struct hz_pthread_start start = *(struct hz_pthread_start *)param;
    void *ret;

    free( param );
    hz_thread_attach();
    ret = start.func( start.arg );
    hz_thread_detach();
    return ret;
}

int __wrap_pthread_create( pthread_t *thread, const pthread_attr_t *attr, void *(*func)(void *), void *arg )
{
    struct hz_pthread_start *start = malloc( sizeof(*start) );
    int ret;

    if (!start) return EAGAIN;
    start->func = func;
    start->arg = arg;
    if ((ret = __real_pthread_create( thread, attr, hz_pthread_trampoline, start ))) free( start );
    return ret;
}

/* Wine calls this on its kernel stack, which release_process_memory unmaps: move to a .bss stack first.
 * Off the main thread it returns to hbloader on that thread, with main paused for good. */
static char exit_stack[256 * 1024] __attribute__((aligned(16)));

void horizon_exit( int status ) __attribute__((noreturn));
void horizon_exit( int status )
{
    static u32 exiting;  /* the thread that exits, there is only one exit_stack */
    u32 self = threadGetCurHandle(), other = 0;

    if (!__atomic_compare_exchange_n( &exiting, &other, self, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ) && other != self)
        for (;;) svcSleepThread( 100000000 );  /* release_process_memory ends it */
    if (threadGetCurHandle() != envGetMainThreadHandle())
        exit_log( "nro: exit from a thread other than main" );
    __asm__ volatile( "mov sp, %0\n\t"
                      "mov x29, #0\n\t"
                      "mov w0, %w1\n\t"
                      "b exit"
                      :: "r"(exit_stack + sizeof(exit_stack)), "r"(status) : "memory" );
    __builtin_unreachable();
}

/* HZ_WATCHDOG=<seconds>: logs where every thread stands after that long, then twice more 5 s apart.
 * Plain libnx thread, outside hzposix's list. Map the pcs with wine.map. */
static Thread watchdog_thread;

static void watchdog( void *arg )
{
    int i;
    svcSleepThread( (s64)(uintptr_t)arg * 1000000000LL );
    for (i = 0; i < 3; i++)
    {
        fprintf( stderr, "nro: watchdog %d: watchdog() at %p\n", i, (void *)&watchdog );
        hz_thread_dump_all();
        svcSleepThread( 5000000000LL );
    }
}

/* dumps every thread if the exit takes over 6 s */
static Thread exit_watchdog_thread;
static int exit_watchdog_started;
static UEvent exit_watchdog_done;  /* the watchdog must leave before the NRO does */

static void exit_watchdog( void *arg )
{
    int i;
    (void)arg;
    for (i = 0; i < 2; i++)
    {
        if (R_SUCCEEDED( waitSingle( waiterForUEvent( &exit_watchdog_done ), 6000000000LL ) )) return;
        fprintf( stderr, "nro: exit watchdog %d: exit not done (watchdog() at %p), threads:\n", i, (void *)&watchdog );
        hz_thread_dump_all();
    }
}

void horizon_exit_watchdog(void)
{
    Result rc;
    if (__atomic_exchange_n( &exit_watchdog_started, 1, __ATOMIC_ACQ_REL )) return;
    ueventCreate( &exit_watchdog_done, false );
    rc = threadCreate( &exit_watchdog_thread, exit_watchdog, NULL, NULL, 0x10000, 0x2b, -2 );
    if (R_SUCCEEDED( rc )) rc = threadStart( &exit_watchdog_thread );
    fprintf( stderr, "nro: exit watchdog armed: %#x\n", rc );
}

/* Logs the heap's lowest free point, to size LAZY_HEAP_KEEP. Sampled every 200 ms, logged per 128 MiB drop.
 * Every 30 s also what is free and what the video libraries hold, to spot slow leaks. */
extern void hz_media_stats( long *heap, long *lazy, int *lazy_blocks );
static Thread heap_sampler_thread;
unsigned long horizon_heap_low_water = ~0ul;

static void heap_sampler( void *arg )
{
    unsigned long reported = ~0ul;
    unsigned int ticks = 0;
    (void)arg;
    for (;;)
    {
        unsigned long free_now = (unsigned long)heapGetFreeSize();
        if (free_now < horizon_heap_low_water) horizon_heap_low_water = free_now;
        if (free_now + (128ul << 20) <= reported)
        {
            reported = free_now;
            fprintf( stderr, "nro: heap low-water %lu MiB\n", free_now >> 20 );
        }
        if (++ticks % 150 == 0)
        {
            long heap, lazy;
            int blocks;
            hz_media_stats( &heap, &lazy, &blocks );
            fprintf( stderr, "nro: heap %lu MiB free (lowest %lu); video: %ld KB in the heap, %ld KB in %d lazy blocks\n",
                     free_now >> 20, horizon_heap_low_water >> 20, heap >> 10, lazy >> 10, blocks );
        }
        svcSleepThread( 200000000LL );
    }
}

static void start_heap_sampler(void)
{
    Result rc = threadCreate( &heap_sampler_thread, heap_sampler, NULL, NULL, 0x8000, 0x2c, -2 );
    if (R_SUCCEEDED( rc )) rc = threadStart( &heap_sampler_thread );
    if (R_FAILED( rc )) fprintf( stderr, "nro: heap sampler failed: %#x\n", rc );
}

/* HZ_PROFILE=<seconds>: sampling profiler, starts after that long. 10 ms samples, a report every 20 s.
 * A blocked thread's pc is its svc instruction.
 * wine.nro's base = "profiler at" minus hz_profile_report's address in wine.map. */
static Thread profile_thread;
static int prof_spot_dump; /* HZ_PROFILE_SPOTS */

#define PROF_SPOTS 8192
#define PROF_THREADS 128
static struct { uintptr_t key, pc, lr, c2, c3; uint32_t n; } prof_spot[PROF_SPOTS], prof_lock[1024];
/* running spots per thread, c2 = the thread's index */
static typeof(prof_spot[0]) prof_tspot[PROF_SPOTS];
/* waits per thread. pc = first caller | svc << 56, lr and c2 = first two callers outside the NRO, c3 = thread
 * index */
static typeof(prof_spot[0]) prof_twait[PROF_SPOTS];
/* wineserver calls by request name and thread, with round-trip time.
 * Key = name pointer | tid << 40. Lock-free, cleared by each report. */
#define SRV_SLOTS 256
static struct { uint64_t key, n, ticks; } srv_calls[SRV_SLOTS];

unsigned long long horizon_server_call_ticks( void )
{
    return armGetSystemTick();
}

void horizon_server_call_note( const char *name, unsigned int tid, unsigned long long start )
{
    uint64_t key = (uint64_t)(uintptr_t)name | ((uint64_t)(tid & 0xffffff) << 40), ticks = armGetSystemTick() - start;
    unsigned i, h = (unsigned)((key ^ (key >> 40) * 31) * 2654435761u) % SRV_SLOTS;
    for (i = 0; i < SRV_SLOTS; i++, h = (h + 1) % SRV_SLOTS)
    {
        uint64_t cur = __atomic_load_n( &srv_calls[h].key, __ATOMIC_ACQUIRE ), zero = 0;
        if (cur != key && (cur || !__atomic_compare_exchange_n( &srv_calls[h].key, &zero, key, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE ))
            && __atomic_load_n( &srv_calls[h].key, __ATOMIC_ACQUIRE ) != key)
            continue;
        __atomic_add_fetch( &srv_calls[h].n, 1, __ATOMIC_RELAXED );
        __atomic_add_fetch( &srv_calls[h].ticks, ticks, __ATOMIC_RELAXED );
        return;
    }
}

static typeof(srv_calls[0]) srv_snap[SRV_SLOTS];

static void srv_report( void )
{
    uint64_t calls = 0, ticks = 0;
    unsigned i, k;
    /* copy: the counts keep growing while this prints */
    memcpy( srv_snap, srv_calls, sizeof(srv_calls) );
    memset( srv_calls, 0, sizeof(srv_calls) );
#define srv_calls srv_snap
    for (i = 0; i < SRV_SLOTS; i++) { calls += srv_calls[i].n; ticks += srv_calls[i].ticks; }
    fprintf( stderr, "nro: profile: wineserver calls %llu, %llu ms in all\n", (unsigned long long)calls,
             (unsigned long long)(armTicksToNs( ticks ) / 1000000) );
    for (k = 0; k < 15; k++)
    {
        unsigned top = SRV_SLOTS;
        for (i = 0; i < SRV_SLOTS; i++)
            if (srv_calls[i].n && (top == SRV_SLOTS || srv_calls[i].ticks > srv_calls[top].ticks)) top = i;
        if (top == SRV_SLOTS) break;
        fprintf( stderr, "nro: profile:   server %-30s wine %04x: %7llu calls, %6llu ms, %5llu us each\n",
                 (const char *)(uintptr_t)(srv_calls[top].key & (((uint64_t)1 << 40) - 1)),
                 (unsigned)(srv_calls[top].key >> 40), (unsigned long long)srv_calls[top].n,
                 (unsigned long long)(armTicksToNs( srv_calls[top].ticks ) / 1000000),
                 (unsigned long long)(armTicksToNs( srv_calls[top].ticks ) / 1000 / srv_calls[top].n) );
        srv_calls[top].n = 0;
    }
#undef srv_calls
}
static struct { uint64_t tid; unsigned long wtid; uint32_t run, mutex, wait; } prof_thr[PROF_THREADS];
/* Kernel CPU time: a "running" sample may only be ready, without a core.
 * last = ticks at the previous report, delta = this report's. */
static struct { uint64_t tid, last, delta; } prof_cpu[256];
static uint64_t prof_report_tick;

static void prof_ticks( uint64_t tid, uint64_t ticks, void *arg )
{
    int i;
    (void)arg;
    for (i = 0; i < 256 && prof_cpu[i].tid && prof_cpu[i].tid != tid; i++);
    if (i == 256) return;
    if (!prof_cpu[i].tid) { prof_cpu[i].tid = tid; prof_cpu[i].last = ticks; prof_cpu[i].delta = 0; return; }
    prof_cpu[i].delta = ticks - prof_cpu[i].last;
    prof_cpu[i].last = ticks;
}

static unsigned prof_cpu_ms( uint64_t tid )
{
    int i;
    for (i = 0; i < 256 && prof_cpu[i].tid; i++)
        if (prof_cpu[i].tid == tid) return (unsigned)(armTicksToNs( prof_cpu[i].delta ) / 1000000);
    return 0;
}
static uint32_t prof_total, prof_svc[0x80];
static uintptr_t prof_text_lo, prof_text_hi;

/* Horizon can't catch a fault, so check before loading */
static int prof_readable( uintptr_t a, size_t n )
{
    MemoryInfo mi;
    u32 pi;
    if (!a || (a & 7) || R_FAILED( svcQueryMemory( &mi, &pi, a ) )) return 0;
    return mi.type != MemType_Unmapped && (mi.perm & Perm_R) && a + n <= mi.addr + mi.size;
}

static void prof_add( typeof(prof_spot[0]) *tab, unsigned size, uintptr_t key, uintptr_t pc, uintptr_t lr,
                      uintptr_t c2, uintptr_t c3 )
{
    unsigned i, probes = 0;
    for (i = (unsigned)(key * 2654435761u) % size; tab[i].n && tab[i].key != key && probes < size; i = (i + 1) % size, probes++);
    if (probes == size) return;
    if (!tab[i].n) { tab[i].key = key; tab[i].pc = pc; tab[i].lr = lr; tab[i].c2 = c2; tab[i].c3 = c3; }
    tab[i].n++;
}


/* HZ_PROFILE_SPOTS=1: instruction kinds at the pc inside FEX's JIT, per thread.
 * Also the instruction before it, where a stall often shows. */
enum { IC_ALU, IC_FLAGS, IC_MULDIV, IC_LOAD, IC_STORE, IC_LDAPR, IC_LDAR, IC_LDAXR, IC_STREL, IC_ATOMIC, IC_BARRIER,
       IC_BDIRECT, IC_BCOND, IC_BINDIRECT, IC_FP, IC_FPMEM, IC_MSRNZCV, IC_MRSNZCV, IC_CFINV, IC_HINT, IC_MSR, IC_MRS,
       IC_COUNT };
static const char *const prof_icname[IC_COUNT] = { "alu", "alu-flags", "muldiv", "load", "store", "ldapr", "ldar",
    "ldaxr", "st-release", "atomic", "barrier", "b/bl", "b.cond/cbz/tbz", "br/blr/ret", "fp/simd", "fp-mem",
    "msr-nzcv", "mrs-nzcv", "cfinv/xaflag", "hint", "msr", "mrs" };
static uint32_t prof_icls[PROF_THREADS][IC_COUNT][2], prof_ijit[PROF_THREADS];

static int prof_iclass( uint32_t i )
{
    if ((i & 0xffc00000) == 0xd5000000)                                       /* before branches: same op0 */
    {
        if ((i & 0xffffffe0) == 0xd51b4200) return IC_MSRNZCV;
        if ((i & 0xffffffe0) == 0xd53b4200) return IC_MRSNZCV;
        if ((i & 0xffffff9f) == 0xd500401f) return IC_CFINV;
        if ((i & 0xfffff01f) == 0xd503201f) return IC_HINT;
        if ((i & 0xfffff01f) == 0xd503301f && ((i >> 5) & 7) >= 4 && ((i >> 5) & 7) <= 6) return IC_BARRIER;
        return (i & (1u << 21)) ? IC_MRS : IC_MSR;
    }
    if ((i & 0xff9ffc1f) == 0xd61f0000) return IC_BINDIRECT;                  /* br, blr, ret */
    if ((i & 0xff000010) == 0x54000000 || (i & 0x7c000000) == 0x34000000) return IC_BCOND; /* b.cond, cbz, tbz */
    if ((i & 0x7c000000) == 0x14000000) return IC_BDIRECT;
    if ((i & 0x0a000000) == 0x08000000)                                       /* loads and stores */
    {
        if ((i & 0x3f000000) == 0x08000000)                                   /* exclusive, ordered, cas */
        {
            if (i & (1u << 21)) return IC_ATOMIC;
            if (i & (1u << 22)) return (i & (1u << 23)) ? IC_LDAR : (i & (1u << 15)) ? IC_LDAXR : IC_LOAD;
            return (i & (1u << 15)) ? IC_STREL : IC_STORE;
        }
        if ((i & 0x3ffffc00) == 0x38bfc000) return IC_LDAPR;
        if ((i & 0x3f200c00) == 0x19000000) return ((i >> 22) & 3) ? IC_LDAPR : IC_STREL; /* ldapur, stlur */
        if ((i & 0x3b200c00) == 0x38200000) return IC_ATOMIC;                 /* ldadd, swp, ... (LSE) */
        if (i & (1u << 26)) return IC_FPMEM;
        if ((i & 0x3a000000) == 0x28000000) return (i & (1u << 22)) ? IC_LOAD : IC_STORE; /* pairs */
        if ((i & 0x3b000000) == 0x18000000) return IC_LOAD;                   /* literal */
        return ((i >> 22) & 3) ? IC_LOAD : IC_STORE;
    }
    if ((i & 0x0e000000) == 0x0e000000) return IC_FP;
    if ((i & 0x1f000000) == 0x1b000000 || (i & 0x7fe0f800) == 0x1ac00800) return IC_MULDIV;
    /* flag-setting: adds/subs, ands, adcs/sbcs, ccmp/ccmn, rmif, setf */
    if (((i & 0x1f000000) == 0x11000000 || (i & 0x1f000000) == 0x0b000000) && (i & (1u << 29))) return IC_FLAGS;
    if (((i & 0x1f800000) == 0x12000000 || (i & 0x1f000000) == 0x0a000000) && ((i >> 29) & 3) == 3) return IC_FLAGS;
    if ((i & 0x1fe00000) == 0x1a000000 && (i & (1u << 29))) return IC_FLAGS;
    if ((i & 0x1fe00000) == 0x1a400000) return IC_FLAGS;
    if ((i & 0xffe07c10) == 0xba000400 || (i & 0xffffbc1f) == 0x3a00080d) return IC_FLAGS;
    return IC_ALU;
}

static void prof_jit_insn( int t, uintptr_t pc )
{
    MemoryInfo mi;
    u32 pi;
    if (!prof_spot_dump || t >= PROF_THREADS || (pc & 3)) return;
    if (R_FAILED( svcQueryMemory( &mi, &pi, pc ) ) || mi.type == MemType_Unmapped) return;
    if ((mi.perm & (Perm_R | Perm_X)) != (Perm_R | Perm_X) || mi.size < ((u64)32 << 20)) return;
    prof_ijit[t]++;
    prof_icls[t][prof_iclass( *(const volatile uint32_t *)pc )][0]++;
    if (pc - 4 >= mi.addr) prof_icls[t][prof_iclass( *(const volatile uint32_t *)(pc - 4) )][1]++;
}

/* HZ_PROFILE_SPOTS=2 also logs the exact pc of every running sample: "nro: profile: pcs <thread id> pc:n ..." */
#define PROF_PCS 65536
static struct { uint64_t key; uint32_t n; } *prof_pcs;  /* key = pc | (thread index + 1) << 48 */
static uint32_t prof_pcs_used, prof_pcs_lost;

static void prof_pc_add( int t, uintptr_t pc )
{
    uint64_t key = ((uint64_t)(t + 1) << 48) | (pc & (((uint64_t)1 << 48) - 1));
    unsigned i = (unsigned)(((key ^ (key >> 41)) * 0x9e3779b97f4a7c15ull) >> 48) % PROF_PCS;
    while (prof_pcs[i].n && prof_pcs[i].key != key) i = (i + 1) % PROF_PCS;
    if (!prof_pcs[i].n)
    {
        if (prof_pcs_used >= PROF_PCS / 4 * 3) { prof_pcs_lost++; return; }  /* keeps the probes short */
        prof_pcs_used++;
        prof_pcs[i].key = key;
    }
    prof_pcs[i].n++;
}

static void prof_pcs_report(void)
{
    char line[512];
    int t, len = 0;
    unsigned i;
    for (t = 0; t < PROF_THREADS && prof_thr[t].tid; t++)
    {
        if (!prof_thr[t].run) continue;
        for (i = 0; i < PROF_PCS; i++)
        {
            if (!prof_pcs[i].n || (prof_pcs[i].key >> 48) != (uint64_t)t + 1) continue;
            if (!len) len = snprintf( line, sizeof(line), "nro: profile: pcs %llu", (unsigned long long)prof_thr[t].tid );
            len += snprintf( line + len, sizeof(line) - len, " %llx:%u",
                             (unsigned long long)(prof_pcs[i].key & (((uint64_t)1 << 48) - 1)), prof_pcs[i].n );
            if (len > 460) { fprintf( stderr, "%s\n", line ); len = 0; }
        }
        if (len) { fprintf( stderr, "%s\n", line ); len = 0; }
    }
    fprintf( stderr, "nro: profile: pcs end, %u different, %u samples lost\n", prof_pcs_used, prof_pcs_lost );
    memset( prof_pcs, 0, PROF_PCS * sizeof(*prof_pcs) );
    prof_pcs_used = prof_pcs_lost = 0;
}

static void prof_sample( uint64_t tid, const uintptr_t regs[4], void *arg )
{
    uintptr_t pc = regs[0], lr = regs[1], fp = regs[2], x18 = regs[3];
    int svc = -1, i;
    (void)arg;
    if (pc >= prof_text_lo && pc + 4 <= prof_text_hi)
    {
        uint32_t insn = *(const uint32_t *)pc;
        if ((insn & 0xffe0001f) == 0xd4000001) svc = (insn >> 5) & 0x7f;
    }
    for (i = 0; i < PROF_THREADS && prof_thr[i].tid && prof_thr[i].tid != tid; i++);
    if (i < PROF_THREADS && !prof_thr[i].tid)
    {
        prof_thr[i].tid = tid;
        prof_thr[i].wtid = prof_readable( x18 + 0x48, 8 ) ? ((unsigned long *)x18)[9] : 0;
    }
    prof_total++;
    if (svc < 0)
    {
        if (i < PROF_THREADS) prof_thr[i].run++;
        prof_add( prof_spot, PROF_SPOTS, pc >> 8, pc, lr, 0, 0 );
        if (i < PROF_THREADS) prof_add( prof_tspot, PROF_SPOTS, ((uintptr_t)(i + 1) << 48) ^ (pc >> 8), pc, lr, i, 0 );
        prof_jit_insn( i, pc );
        if (prof_pcs && i < PROF_THREADS) prof_pc_add( i, pc );
        return;
    }
    prof_svc[svc]++;
    /* where this thread waits: first caller, then the first two frames outside the NRO */
    if (i < PROF_THREADS)
    {
        uintptr_t c[3] = { 0, 0, 0 }, f = fp;
        int k, n = 0;
        for (k = 0; k < 16 && n < 3 && prof_readable( f, 16 ); k++)
        {
            uintptr_t ret = ((uintptr_t *)f)[1];
            if (!n || ret < prof_text_lo || ret >= prof_text_hi) c[n++] = ret;
            f = ((uintptr_t *)f)[0];
        }
        prof_add( prof_twait, PROF_SPOTS, ((uintptr_t)(i + 1) << 48) ^ (uintptr_t)svc ^ (c[0] << 7) ^ (c[1] << 13) ^ (c[2] << 19),
                  c[0] | ((uintptr_t)svc << 56), c[1], c[2], i );
    }
    if (svc != 0x1a)
    {
        if (i < PROF_THREADS) prof_thr[i].wait++;
        return;
    }
    if (i < PROF_THREADS) prof_thr[i].mutex++;
    {
        uintptr_t c[3] = { 0, 0, 0 };
        int k;
        for (k = 0; k < 3 && prof_readable( fp, 16 ); k++)
        {
            c[k] = ((uintptr_t *)fp)[1];
            fp = ((uintptr_t *)fp)[0];
        }
        prof_add( prof_lock, 1024, c[0] ^ (c[1] << 7) ^ (c[2] << 13), pc, c[0], c[1], c[2] );
    }
}

static void prof_top( typeof(prof_spot[0]) *tab, unsigned size, int count, const char *what )
{
    int k;
    unsigned i;
    for (k = 0; k < count; k++)
    {
        int best = -1;
        for (i = 0; i < size; i++)
            if (tab[i].n && (best < 0 || tab[i].n > tab[best].n)) best = i;
        if (best < 0) break;
        fprintf( stderr, "nro: profile: %s %5u at %p (lr/callers %p %p %p)\n", what, tab[best].n, (void *)tab[best].pc,
                 (void *)tab[best].lr, (void *)tab[best].c2, (void *)tab[best].c3 );
        tab[best].n = 0;
    }
    memset( tab, 0, size * sizeof(*tab) );
}

void hz_profile_report(void)
{
    int i;
    uint64_t now = armGetSystemTick(), mask = 0, cpu_total = 0;
    for (i = 0; i < 256; i++) prof_cpu[i].delta = 0;
    hz_thread_ticks_all( prof_ticks, NULL );
    for (i = 0; i < 256 && prof_cpu[i].tid; i++) cpu_total += prof_cpu[i].delta;
    svcGetInfo( &mask, InfoType_CoreMask, CUR_PROCESS_HANDLE, 0 );
    if (prof_report_tick)
        fprintf( stderr, "nro: profile: cpu: %llu ms in %llu ms over all threads (%.2f cores busy); process core mask %#llx\n",
                 (unsigned long long)(armTicksToNs( cpu_total ) / 1000000),
                 (unsigned long long)(armTicksToNs( now - prof_report_tick ) / 1000000),
                 (double)cpu_total / (double)(now - prof_report_tick), (unsigned long long)mask );
    prof_report_tick = now;
    {
        /* check the frequency QueryPerformanceCounter assumes (31.25 MHz) against cntfrq_el0 and the system clock */
        struct timespec mono, real;
        uint64_t frq, pct;
        __asm__ __volatile__( "mrs %0, cntfrq_el0" : "=r" (frq) );
        __asm__ __volatile__( "isb; mrs %0, cntpct_el0" : "=r" (pct) :: "memory" );
        clock_gettime( CLOCK_MONOTONIC, &mono );
        clock_gettime( CLOCK_REALTIME, &real );
        fprintf( stderr, "nro: clock: cntfrq %llu cntpct %llu mono %lld.%09ld real %lld.%09ld\n", (unsigned long long)frq,
                 (unsigned long long)pct, (long long)mono.tv_sec, mono.tv_nsec, (long long)real.tv_sec, real.tv_nsec );
    }
    fprintf( stderr, "nro: profile: at %llu s: %u samples; profiler at %p; waits by svc: 0x1a mutex %u, 0x1c condvar %u, "
             "0x18 wait %u, 0x0b sleep %u\n", (unsigned long long)(armTicksToNs( armGetSystemTick() ) / 1000000000ULL),
             prof_total, (void *)hz_profile_report, prof_svc[0x1a], prof_svc[0x1c],
             prof_svc[0x18], prof_svc[0x0b] );
    for (i = 0; i < PROF_THREADS && prof_thr[i].tid; i++)
        if (prof_thr[i].run || prof_thr[i].mutex)
            fprintf( stderr, "nro: profile: thread %llu (wine %04lx): %u running, %u on a mutex, %u waiting, cpu %u ms\n",
                     (unsigned long long)prof_thr[i].tid, prof_thr[i].wtid, prof_thr[i].run, prof_thr[i].mutex,
                     prof_thr[i].wait, prof_cpu_ms( prof_thr[i].tid ) );
    if (prof_pcs) prof_pcs_report();
    /* hottest spots of the four busiest threads (at least 1/4 of their samples running) */
    for (int t = 0; t < 4; t++)
    {
        int best = -1, k;
        for (i = 0; i < PROF_THREADS && prof_thr[i].tid; i++)
            if (prof_thr[i].run * 4 >= prof_thr[i].run + prof_thr[i].mutex + prof_thr[i].wait && prof_thr[i].run > 100 &&
                (best < 0 || prof_thr[i].run > prof_thr[best].run))
                best = i;
        if (best < 0) break;
        fprintf( stderr, "nro: profile: busiest thread %llu (wine %04lx), %u running:\n",
                 (unsigned long long)prof_thr[best].tid, prof_thr[best].wtid, prof_thr[best].run );
        for (k = 0; k < 10; k++)
        {
            unsigned j, top = PROF_SPOTS;
            for (j = 0; j < PROF_SPOTS; j++)
                if (prof_tspot[j].n && prof_tspot[j].c2 == (uintptr_t)best && (top == PROF_SPOTS || prof_tspot[j].n > prof_tspot[top].n))
                    top = j;
            if (top == PROF_SPOTS) break;
            {
                /* region and type tell FEX's JIT alias from a PE image when no logged image matches */
                MemoryInfo mi = {0};
                u32 page = 0;
                if (R_FAILED( svcQueryMemory( &mi, &page, prof_tspot[top].pc ) )) memset( &mi, 0, sizeof(mi) );
                fprintf( stderr, "nro: profile:   %5u at %p (lr %p) [mem type 0x%x perm %x region %p + %llu KB]\n",
                         prof_tspot[top].n, (void *)prof_tspot[top].pc, (void *)prof_tspot[top].lr,
                         (unsigned)(mi.type & 0xff), (unsigned)mi.perm, (void *)mi.addr, (unsigned long long)(mi.size >> 10) );
            }
            prof_tspot[top].n = 0;
        }
        /* HZ_PROFILE_SPOTS=1: the other spots of the busiest thread too, FEX's JIT spreads over many */
        if (!t && prof_spot_dump)
        {
            unsigned j, col = 0;
            for (j = 0; j < PROF_SPOTS; j++)
            {
                if (prof_tspot[j].n < 2 || prof_tspot[j].c2 != (uintptr_t)best) continue;
                if (!col) fprintf( stderr, "nro: profile: spots" );
                fprintf( stderr, " %lx:%u", (unsigned long)prof_tspot[j].pc, prof_tspot[j].n );
                if (++col == 12) { fprintf( stderr, "\n" ); col = 0; }
            }
            if (col) fprintf( stderr, "\n" );
        }
        if (!t && prof_spot_dump && prof_ijit[best])
        {
            int c;
            fprintf( stderr, "nro: profile: jit insn of %u samples in JIT code, at pc / before pc:", prof_ijit[best] );
            for (c = 0; c < IC_COUNT; c++)
                fprintf( stderr, " %s %u/%u", prof_icname[c], prof_icls[best][c][0], prof_icls[best][c][1] );
            fprintf( stderr, "\n" );
        }
        fprintf( stderr, "nro: profile:   waits (%u on a mutex, %u otherwise):\n", prof_thr[best].mutex, prof_thr[best].wait );
        for (k = 0; k < 8; k++)
        {
            unsigned j, top = PROF_SPOTS;
            for (j = 0; j < PROF_SPOTS; j++)
                if (prof_twait[j].n && prof_twait[j].c3 == (uintptr_t)best && (top == PROF_SPOTS || prof_twait[j].n > prof_twait[top].n))
                    top = j;
            if (top == PROF_SPOTS) break;
            fprintf( stderr, "nro: profile:   %5u wait svc 0x%02x from %p, outside the NRO %p %p\n", prof_twait[top].n,
                     (unsigned)(prof_twait[top].pc >> 56), (void *)(prof_twait[top].pc & (((uintptr_t)1 << 56) - 1)),
                     (void *)prof_twait[top].lr, (void *)prof_twait[top].c2 );
            prof_twait[top].n = 0;
        }
        prof_thr[best].run = 0;  /* not picked again, the table is cleared below */
    }
    memset( prof_tspot, 0, sizeof(prof_tspot) );
    memset( prof_twait, 0, sizeof(prof_twait) );
    prof_top( prof_spot, PROF_SPOTS, 30, "run" );
    prof_top( prof_lock, 1024, 15, "mutex" );
    srv_report();
    memset( prof_thr, 0, sizeof(prof_thr) );
    memset( prof_icls, 0, sizeof(prof_icls) );
    memset( prof_ijit, 0, sizeof(prof_ijit) );
    memset( prof_svc, 0, sizeof(prof_svc) );
    prof_total = 0;
}

static void profiler( void *arg )
{
    MemoryInfo mi;
    u32 pi;
    if (R_SUCCEEDED( svcQueryMemory( &mi, &pi, (uintptr_t)prof_sample ) ))
    {
        prof_text_lo = mi.addr;
        prof_text_hi = mi.addr + mi.size;
    }
    svcSleepThread( (s64)(uintptr_t)arg * 1000000000LL );
    hz_thread_ticks_all( prof_ticks, NULL );  /* the first report's base */
    prof_report_tick = armGetSystemTick();
    for (;;)
    {
        int i;
        for (i = 0; i < 2000; i++)
        {
            hz_thread_sample_all( prof_sample, NULL );
            svcSleepThread( 10000000LL );
        }
        hz_profile_report();
    }
}

static void start_profiler(void)
{
    const char *s = getenv( "HZ_PROFILE" );
    prof_spot_dump = getenv( "HZ_PROFILE_SPOTS" ) ? atoi( getenv( "HZ_PROFILE_SPOTS" ) ) : 0;
    long secs = s ? strtol( s, NULL, 10 ) : 0;
    Result rc;
    if (secs <= 0) return;
    if (prof_spot_dump >= 2 && !(prof_pcs = calloc( PROF_PCS, sizeof(*prof_pcs) )))
        fprintf( stderr, "nro: profiler: no memory for the pc table\n" );
    rc = threadCreate( &profile_thread, profiler, (void *)(uintptr_t)secs, NULL, 0x10000, 0x2b, -2 );
    if (R_SUCCEEDED( rc )) rc = threadStart( &profile_thread );
    fprintf( stderr, "nro: profiler in %ld s: %#x\n", secs, rc );
}

static void start_watchdog(void)
{
    const char *s = getenv( "HZ_WATCHDOG" );
    long secs = s ? strtol( s, NULL, 10 ) : 0;
    Result rc;
    if (secs <= 0) return;
    rc = threadCreate( &watchdog_thread, watchdog, (void *)(uintptr_t)secs, NULL, 0x10000, 0x2b, -2 );
    if (R_SUCCEEDED( rc )) rc = threadStart( &watchdog_thread );
    fprintf( stderr, "nro: watchdog in %ld s: %#x\n", secs, rc );
}

/* DirectShow's filter mapper data. quartz's and devenum's DllRegisterServer write it, but wineboot never runs
 * here.
 * Tables from quartz/main.c and winegstreamer/main.c, blob format from FM2_WriteFilterData in
 * quartz/filtermapper.c. */
#define DS_PIN_ZERO      0x1
#define DS_PIN_RENDERER  0x2
#define DS_PIN_OUTPUT    0x8
#define DS_GUID_NULL     "{00000000-0000-0000-0000-000000000000}"
#define DS_MT_STREAM     "{e436eb83-524f-11ce-9f53-0020af0ba770}"
#define DS_MT_VIDEO      "{73646976-0000-0010-8000-00aa00389b71}"
#define DS_MT_AUDIO      "{73647561-0000-0010-8000-00aa00389b71}"
#define DS_ST_MPEG1PACKET  "{e436eb80-524f-11ce-9f53-0020af0ba770}"
#define DS_ST_MPEG1PAYLOAD "{e436eb81-524f-11ce-9f53-0020af0ba770}"

struct ds_type { const char *major, *minor; };
struct ds_pin { unsigned int flags, ntypes; const struct ds_type *types; };
struct ds_filter { const char *clsid, *name; unsigned int merit, npins; const struct ds_pin *pins; };

static const struct ds_type ds_video_any[] = { { DS_MT_VIDEO, DS_GUID_NULL } };
static const struct ds_type ds_audio_any[] = { { DS_MT_AUDIO, DS_GUID_NULL } };
static const struct ds_type ds_stream_any[] = { { DS_MT_STREAM, DS_GUID_NULL } };
static const struct ds_type ds_avi_in[] = { { DS_MT_STREAM, "{e436eb88-524f-11ce-9f53-0020af0ba770}" } };
static const struct ds_type ds_mpeg_split_in[] =
{
    { DS_MT_STREAM, "{e436eb87-524f-11ce-9f53-0020af0ba770}" },  /* MPEG1Audio */
    { DS_MT_STREAM, "{e436eb86-524f-11ce-9f53-0020af0ba770}" },  /* MPEG1Video */
    { DS_MT_STREAM, "{e436eb84-524f-11ce-9f53-0020af0ba770}" },  /* MPEG1System */
    { DS_MT_STREAM, "{e436eb85-524f-11ce-9f53-0020af0ba770}" },  /* MPEG1VideoCD */
};
static const struct ds_type ds_mpeg_split_audio[] =
    { { DS_MT_AUDIO, DS_ST_MPEG1PACKET }, { DS_MT_AUDIO, "{00000050-0000-0010-8000-00aa00389b71}" } };
static const struct ds_type ds_mpeg_split_video[] = { { DS_MT_VIDEO, DS_ST_MPEG1PACKET }, { DS_MT_VIDEO, DS_ST_MPEG1PAYLOAD } };
static const struct ds_type ds_wave_in[] =
{
    { DS_MT_STREAM, "{e436eb8b-524f-11ce-9f53-0020af0ba770}" },  /* WAVE */
    { DS_MT_STREAM, "{e436eb8c-524f-11ce-9f53-0020af0ba770}" },  /* AU */
    { DS_MT_STREAM, "{e436eb8d-524f-11ce-9f53-0020af0ba770}" },  /* AIFF */
};
static const struct ds_type ds_mpeg_audio_in[] =
{
    { DS_MT_AUDIO, DS_ST_MPEG1PACKET }, { DS_MT_AUDIO, DS_ST_MPEG1PAYLOAD },
    { DS_MT_AUDIO, "{00000050-0000-0010-8000-00aa00389b71}" },   /* MPEG1AudioPayload */
};
static const struct ds_type ds_mp3[] = { { DS_MT_AUDIO, "{00000055-0000-0010-8000-00aa00389b71}" } };
static const struct ds_type ds_pcm[] = { { DS_MT_AUDIO, "{00000001-0000-0010-8000-00aa00389b71}" } };

#define DS_PINS(...) sizeof((const struct ds_pin[]){ __VA_ARGS__ }) / sizeof(struct ds_pin), (const struct ds_pin[]){ __VA_ARGS__ }
#define DS_PIN(flags, types) { flags, sizeof(types) / sizeof(types[0]), types }

static const struct ds_filter ds_filters[] =
{
    { "{70E102B0-5556-11CE-97C0-00AA0055595A}", "Video Renderer", 0x800000, DS_PINS( DS_PIN( DS_PIN_RENDERER, ds_video_any ) ) },
    { "{6BC1CFFA-8FC1-4261-AC22-CFB4CC38DB50}", "Video Renderer", 0x800001, DS_PINS( DS_PIN( DS_PIN_RENDERER, ds_video_any ) ) },
    { "{51B4ABF3-748F-4E3B-A276-C828330E926A}", "Video Mixing Renderer 9", 0x200000, DS_PINS( DS_PIN( DS_PIN_RENDERER, ds_video_any ) ) },
    { "{CF49D4E0-1115-11CE-B03A-0020AF0BA770}", "AVI Decompressor", 0x600000 - 16,
      DS_PINS( DS_PIN( 0, ds_video_any ), DS_PIN( DS_PIN_OUTPUT, ds_video_any ) ) },
    { "{E436EBB5-524F-11CE-9F53-0020AF0BA770}", "File Source (Async.)", 0x400000, DS_PINS( DS_PIN( DS_PIN_OUTPUT, ds_stream_any ) ) },
    { "{6A08CF80-0E18-11CF-A24D-0020AFD79767}", "ACM Wrapper", 0x600000 - 16,
      DS_PINS( DS_PIN( 0, ds_audio_any ), DS_PIN( DS_PIN_OUTPUT, ds_audio_any ) ) },
    { "{1B544C20-FD0B-11CE-8C63-00AA0044B51E}", "AVI Splitter", 0x600000,
      DS_PINS( DS_PIN( 0, ds_avi_in ), DS_PIN( DS_PIN_OUTPUT, ds_video_any ) ) },
    { "{336475D0-942A-11CE-A870-00AA002FEAB5}", "MPEG-I Stream Splitter", 0x600000,
      DS_PINS( DS_PIN( 0, ds_mpeg_split_in ), DS_PIN( DS_PIN_ZERO | DS_PIN_OUTPUT, ds_mpeg_split_audio ),
               DS_PIN( DS_PIN_ZERO | DS_PIN_OUTPUT, ds_mpeg_split_video ) ) },
    { "{D51BD5A1-7548-11CF-A520-0080C77EF58A}", "Wave Parser", 0x400000,
      DS_PINS( DS_PIN( 0, ds_wave_in ), DS_PIN( DS_PIN_OUTPUT, ds_audio_any ) ) },
    { "{4A2286E0-7BEF-11CE-9BD9-0000E202599C}", "MPEG Audio Decoder", 0x03680001,
      DS_PINS( DS_PIN( 0, ds_mpeg_audio_in ), DS_PIN( DS_PIN_OUTPUT, ds_pcm ) ) },
    { "{FEB50740-7BEF-11CE-9BD9-0000E202599C}", "MPEG Video Decoder", 0x40000001,
      DS_PINS( DS_PIN( 0, ds_mpeg_split_video ), DS_PIN( DS_PIN_OUTPUT, ds_video_any ) ) },
    { "{38BE3000-DBF4-11D0-860E-00A024CFEF6D}", "MPEG Layer-3 Decoder", 0x00810000,
      DS_PINS( DS_PIN( 0, ds_mp3 ), DS_PIN( DS_PIN_OUTPUT, ds_pcm ) ) },
    /* winegstreamer's CLSID_decodebin_parser */
    { "{F9D8D64E-A144-47DC-8EE0-F53498372C29}", "GStreamer splitter filter", 0x800000,
      DS_PINS( DS_PIN( 0, ds_stream_any ), DS_PIN( DS_PIN_OUTPUT, ds_audio_any ), DS_PIN( DS_PIN_OUTPUT, ds_video_any ) ) },
};

/* the categories EnumMatchingFilters walks (merit >= MERIT_NORMAL) */
static const struct { const char *clsid, *name; } ds_categories[] =
{
    { "{083863F1-70DE-11D0-BD40-00A0C911CE86}", "DirectShow Filters" },
    { "{E0F158E1-CB04-11D0-BD4E-00A0C911CE86}", "Audio Renderers" },
};

static int ds_parse_guid( const char *s, unsigned char out[16] )
{
    unsigned int d1, d2, d3, b[8], i;

    if (sscanf( s, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &d1, &d2, &d3,
                &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &b[6], &b[7] ) != 11) return 0;
    out[0] = d1; out[1] = d1 >> 8; out[2] = d1 >> 16; out[3] = d1 >> 24;
    out[4] = d2; out[5] = d2 >> 8; out[6] = d3; out[7] = d3 >> 8;
    for (i = 0; i < 8; i++) out[8 + i] = b[i];
    return 1;
}

static void ds_put32( unsigned char *p, unsigned int v )
{
    p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

/* like FM2_WriteFilterData. Returns the blob's size, 0 if it doesn't fit */
static unsigned int ds_filter_data( const struct ds_filter *flt, unsigned char *out, unsigned int max )
{
    unsigned char guids[32][16];
    unsigned int nguids = 0, size = 16, pos = 0, i, j, k;

    for (i = 0; i < flt->npins; i++) size += 24 + flt->pins[i].ntypes * 16;
    if (size > max) return 0;
    ds_put32( out, 2 );
    ds_put32( out + 4, flt->merit );
    ds_put32( out + 8, flt->npins );
    ds_put32( out + 12, 0 );
    pos = 16;
    for (i = 0; i < flt->npins; i++)
    {
        const struct ds_pin *pin = &flt->pins[i];

        ds_put32( out + pos, ('0' + i) | ('p' << 8) | ('i' << 16) | ('3' << 24) );
        ds_put32( out + pos + 4, pin->flags );
        ds_put32( out + pos + 8, 0 );           /* cInstances, 0 in quartz's tables */
        ds_put32( out + pos + 12, pin->ntypes );
        ds_put32( out + pos + 16, 0 );          /* no mediums */
        ds_put32( out + pos + 20, 0 );          /* no pin category */
        pos += 24;
        for (j = 0; j < pin->ntypes; j++)
        {
            const char *g[2] = { pin->types[j].major, pin->types[j].minor };
            unsigned int off[2];

            for (k = 0; k < 2; k++)
            {
                unsigned char bin[16];
                unsigned int n;

                if (!ds_parse_guid( g[k], bin )) return 0;
                for (n = 0; n < nguids; n++) if (!memcmp( guids[n], bin, 16 )) break;
                if (n == nguids)
                {
                    if (nguids == 32) return 0;
                    memcpy( guids[nguids++], bin, 16 );
                }
                off[k] = size + n * 16;
            }
            ds_put32( out + pos, ('0' + j) | ('t' << 8) | ('y' << 16) | ('3' << 24) );
            ds_put32( out + pos + 4, 0 );
            ds_put32( out + pos + 8, off[0] );
            ds_put32( out + pos + 12, off[1] );
            pos += 16;
        }
    }
    if (size + nguids * 16 > max) return 0;
    memcpy( out + size, guids, nguids * 16 );
    return size + nguids * 16;
}

/* text = system.reg's contents. Both 32 and 64-bit views */
static unsigned int seed_directshow( FILE *f, const char *text, const char *const views[2] )
{
    unsigned char blob[1024];
    char key[256];
    unsigned int i, v, n, len, added = 0;

    for (i = 0; i < sizeof(ds_categories) / sizeof(ds_categories[0]); i++)
    {
        snprintf( key, sizeof(key), "\\\\Instance\\\\%s]", ds_categories[i].clsid );
        if (text && strstr( text, key )) continue;
        for (v = 0; v < 2; v++)
            fprintf( f, "\n[%s\\\\{DA4E3DA0-D07D-11D0-BD50-00A0C911CE86}\\\\Instance\\\\%s] 1797183057\n"
                     "\"CLSID\"=\"%s\"\n\"FriendlyName\"=\"%s\"\n\"Merit\"=dword:00600000\n",
                     views[v], ds_categories[i].clsid, ds_categories[i].clsid, ds_categories[i].name );
        added++;
    }
    for (i = 0; i < sizeof(ds_filters) / sizeof(ds_filters[0]); i++)
    {
        snprintf( key, sizeof(key), "{083863F1-70DE-11D0-BD40-00A0C911CE86}\\\\Instance\\\\%s]", ds_filters[i].clsid );
        if (text && strstr( text, key )) continue;
        if (!(len = ds_filter_data( &ds_filters[i], blob, sizeof(blob) )))
        {
            fprintf( stderr, "nro: registry seed: bad filter data for %s\n", ds_filters[i].name );
            continue;
        }
        for (v = 0; v < 2; v++)
        {
            fprintf( f, "\n[%s\\\\{083863F1-70DE-11D0-BD40-00A0C911CE86}\\\\Instance\\\\%s] 1797183057\n"
                     "\"CLSID\"=\"%s\"\n\"FriendlyName\"=\"%s\"\n\"FilterData\"=hex:",
                     views[v], ds_filters[i].clsid, ds_filters[i].clsid, ds_filters[i].name );
            for (n = 0; n < len; n++) fprintf( f, n ? ",%02x" : "%02x", blob[n] );
            fputc( '\n', f );
        }
        added++;
    }
    return added;
}

/* COM classes games create by CLSID. wineboot would register them but never runs here.
 * Appended to system.reg before the wineserver loads it, for both views. */
/* rsaenh's CSPs, also normally registered by wineboot. Without them CryptGenRandom fails, and TLS with it. */
static unsigned int seed_crypto( FILE *f, const char *text )
{
    static const struct { const char *name; unsigned int type; } provs[] =
    {
        { "Microsoft Base Cryptographic Provider v1.0", 1 },
        { "Microsoft Enhanced Cryptographic Provider v1.0", 1 },
        { "Microsoft Enhanced RSA and AES Cryptographic Provider", 24 },
        { "Microsoft Enhanced RSA and AES Cryptographic Provider (Prototype)", 24 },
        { "Microsoft RSA SChannel Cryptographic Provider", 12 },
        { "Microsoft Strong Cryptographic Provider", 1 },
    };
    static const struct { const char *type, *name, *type_name; } types[] =
    {
        { "001", "Microsoft Enhanced Cryptographic Provider v1.0", "RSA Full (Signature and Key Exchange)" },
        { "012", "Microsoft RSA SChannel Cryptographic Provider", "RSA SChannel" },
        { "024", "Microsoft Enhanced RSA and AES Cryptographic Provider", "RSA Full and AES" },
    };
    static const char *const views[] = { "Software\\\\Microsoft", "Software\\\\Wow6432Node\\\\Microsoft" };
    unsigned int i, v;

    /* must be a bare name: system32 has no file and a full path doesn't fall back to the builtin.
     * A later key overrides an old full path. */
    if (text && strstr( text, "\"Image Path\"=\"rsaenh.dll\"" )) return 0;
    for (v = 0; v < 2; v++)
    {
        for (i = 0; i < sizeof(provs) / sizeof(provs[0]); i++)
            fprintf( f, "\n[%s\\\\Cryptography\\\\Defaults\\\\Provider\\\\%s] 1797183057\n"
                        "\"Image Path\"=\"rsaenh.dll\"\n"
                        "\"Signature\"=hex:de,ad,be,ef\n\"Type\"=dword:%08x\n",
                     views[v], provs[i].name, provs[i].type );
        for (i = 0; i < sizeof(types) / sizeof(types[0]); i++)
            fprintf( f, "\n[%s\\\\Cryptography\\\\Defaults\\\\Provider Types\\\\Type %s] 1797183057\n"
                        "\"Name\"=\"%s\"\n\"TypeName\"=\"%s\"\n",
                     views[v], types[i].type, types[i].name, types[i].type_name );
    }
    return sizeof(provs) / sizeof(provs[0]);
}

/* Say the VC++ runtime is installed, else Unreal's launcher runs vc_redist.x64.exe, which can't work here.
 * It checks the arm64 key and the DLL versions. Keep the version equal to those DLLs' version.rc. */
static unsigned int seed_vcruntime( FILE *f, const char *text )
{
    static const char *const views[] = { "Software\\\\Microsoft", "Software\\\\Wow6432Node\\\\Microsoft" };
    static const char *const archs[] = { "x64", "x86", "arm64" };
    unsigned int i, v;

    if (text && strstr( text, "\"Version\"=\"v14.50.35719.00\"" )) return 0;
    for (v = 0; v < 2; v++)
        for (i = 0; i < sizeof(archs) / sizeof(archs[0]); i++)
            fprintf( f, "\n[%s\\\\VisualStudio\\\\14.0\\\\VC\\\\Runtimes\\\\%s] 1797183057\n"
                        "\"Bld\"=dword:00008b87\n\"Installed\"=dword:00000001\n\"Major\"=dword:0000000e\n"
                        "\"Minor\"=dword:00000032\n\"Rbld\"=dword:00000000\n\"Version\"=\"v14.50.35719.00\"\n",
                     views[v], archs[i] );
    fprintf( stderr, "nro: registry seed: Visual C++ 2015-2022 runtime 14.50.35719\n" );
    return 1;
}

/* through a temp file, so a cut copy never looks finished */
static int copy_file( const char *src, const char *dst )
{
    static char buf[256 * 1024];
    char tmp[560];
    FILE *in, *out;
    size_t n;
    int ok = 1;

    snprintf( tmp, sizeof(tmp), "%s.tmp", dst );
    if (!(in = fopen( src, "rb" ))) return 0;
    if (!(out = fopen( tmp, "wb" )))
    {
        fclose( in );
        return 0;
    }
    while (ok && (n = fread( buf, 1, sizeof(buf), in ))) ok = fwrite( buf, 1, n, out ) == n;
    if (ferror( in )) ok = 0;
    fclose( in );
    if (fclose( out )) ok = 0;
    if (ok)
    {
        remove( dst );  /* Horizon's rename doesn't replace */
        ok = !rename( tmp, dst );
    }
    if (!ok) remove( tmp );
    return ok;
}

/* Unreal's launcher asks for these by full path, which doesn't fall back to the builtin */
static void seed_vcruntime_files( const char *prefix, const char *lib )
{
    static const char *const names[] =
    {
        "concrt140", "msvcp140", "msvcp140_1", "msvcp140_2", "msvcp140_atomic_wait", "msvcp140_codecvt_ids",
        "vccorlib140", "vcomp140", "vcruntime140", "vcruntime140_1",
    };
    static const char *const dirs[2][2] = { { "aarch64-windows", "system32" }, { "i386-windows", "syswow64" } };
    char src[512], dst[512];
    unsigned int i, d, copied = 0;
    struct stat from, to;

    snprintf( dst, sizeof(dst), "%s/drive_c/windows", prefix );
    if (stat( dst, &to )) return;  /* no windows directory yet, the next start does it */
    for (d = 0; d < 2; d++)
    {
        snprintf( dst, sizeof(dst), "%s/drive_c/windows/%s", prefix, dirs[d][1] );
        mkdir( dst, 0777 );
        for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        {
            snprintf( src, sizeof(src), "%s/%s/%s.dll", lib, dirs[d][0], names[i] );
            snprintf( dst, sizeof(dst), "%s/drive_c/windows/%s/%s.dll", prefix, dirs[d][1], names[i] );
            if (stat( src, &from )) continue;  /* vcruntime140_1 has no i386 version */
            /* a rebuilt DLL often keeps its size, so compare the date too */
            if (!stat( dst, &to ) && to.st_size == from.st_size && to.st_mtime >= from.st_mtime) continue;
            if (copy_file( src, dst )) copied++;
            else fprintf( stderr, "nro: can't copy %s to %s: %s\n", src, dst, strerror( errno ) );
        }
    }
    if (copied) fprintf( stderr, "nro: %u Visual C++ runtime DLLs copied to the prefix\n", copied );
}

/* Media Foundation transforms, normally written by each DLL's DllRegisterServer. MFTEnumEx only looks here.
 * A type is a FOURCC, "#<D3DFORMAT or wave format tag>" or a whole GUID. */
#define MF_VIDEO "73646976"
#define MF_AUDIO "73647561"
#define MF_BASE  "-0000-0010-8000-00aa00389b71}"
/* MF's own ids and DirectShow's MEDIASUBTYPE_RGB* */
#define MF_RGB(d3dfmt) "{000000" #d3dfmt "-524f-11ce-9f53-0020af0ba770}"
#define DS_RGB(n) "{e436eb" #n "-524f-11ce-9f53-0020af0ba770}"

static const struct mf_transform
{
    const char *clsid, *category, *name, *major;  /* key names: no braces, lower case */
    const char *in[24], *out[24];
} mf_transforms[] =
{
    { "62ce7e72-4c71-4d20-b15d-452831a87d9d", "d6c02d4b-6833-45b4-971a-05a4b04bab91" /* video decoder */,
      "Microsoft H264 Video Decoder MFT", MF_VIDEO,
      { "H264", "{3f40f4f0-5622-4ff8-b6d8-a17a584bee5e}" }, { "NV12", "YV12", "IYUV", "I420", "YUY2" } },
    { "32d186a7-218f-4c75-8876-dd77273a8999", "9ea73fb4-ef7a-4559-8d5d-719d8f0426c7" /* audio decoder */,
      "Microsoft AAC Audio Decoder MFT", MF_AUDIO, { "#5648", "#255", "#5632" }, { "#3", "#1" } },
    { "480b1517-c8e9-4eaf-b006-e6300718d85d", "9ea73fb4-ef7a-4559-8d5d-719d8f0426c7",
      "Wine Audio Decoder", MF_AUDIO, { "{8d2fd10b-5841-4a6b-8905-588fec1aded9}", "#28751" }, { "#3", "#1" } },
    { "88753b26-5b24-49bd-b2e7-0c445c78c982", "302ea3fc-aa5f-47f9-9f7a-c2188bb16302" /* video processor */,
      "Microsoft Video Processor MFT", MF_VIDEO,
      { "IYUV", "YV12", "NV12", "YUY2", "#21", "#22", "NV11", "AYUV", "UYVY", "P208", "#20", "#24", "#23", "#41",
        "I420", "Y216", "v410", "Y41P", "Y41T", "Y42T", "YVYU", "420O" },
      { "IYUV", "YV12", "NV12", "YUY2", "#21", "#22", "NV11", "AYUV", "UYVY", "P208", "#20", "#24", "#23", "#41",
        "I420", "Y216", "v410", "Y41P", "Y41T", "Y42T", "YVYU" } },
    { "f447b69e-1884-4a7e-8055-346f74d6edb3", "11064c48-3648-4ed0-932e-05ce8ac811b7" /* audio effect */,
      "Resampler MFT", MF_AUDIO, { "#1", "#3" }, { "#1", "#3" } },
    /* Media Foundation side of wmvdecod, wmadmod, mp3dmod and colorcnv */
    { "82d353df-90bd-4382-8bc2-3f6192b76e34", "d6c02d4b-6833-45b4-971a-05a4b04bab91",
      "WMVideo Decoder MFT", MF_VIDEO, { "WMV1", "WMV2", "WMV3", "WMVP", "WVP2", "WMVR", "WMVA", "WVC1", "VC1S", "theo", "AV01", "VP90" },
      { "YV12", "YUY2", "UYVY", "YVYU", "NV11", "NV12", MF_RGB( 16 ), MF_RGB( 14 ), MF_RGB( 17 ), MF_RGB( 18 ), MF_RGB( 29 ) } },
    { "2eeb4adf-4578-4d10-bca7-bb955f56320a", "9ea73fb4-ef7a-4559-8d5d-719d8f0426c7",
      "WMAudio Decoder MFT", MF_AUDIO, { "#352", "#353", "#354", "#355" }, { "#1", "#3" } },
    { "bbeea841-0a63-4f52-a7ab-a9b3a84ed38a", "9ea73fb4-ef7a-4559-8d5d-719d8f0426c7",
      "MP3 Decoder MFT", MF_AUDIO, { "#85" }, { "#1" } },
    { "98230571-0087-4204-b020-3282538e57d3", "12e17c21-532c-4a6e-8a1c-40825a736397" /* video effect */,
      "Color Converter MFT", MF_VIDEO,
      { "YV12", "YUY2", "UYVY", "AYUV", "NV12", MF_RGB( 16 ), MF_RGB( 17 ), "I420", "IYUV", "YVYU", MF_RGB( 14 ), MF_RGB( 18 ), MF_RGB( 29 ),
        "V216", "V410", "NV11", "Y41P", "Y41T", "Y42T", "YVU9" },
      { "YV12", "YUY2", "UYVY", "AYUV", "NV12", MF_RGB( 16 ), MF_RGB( 17 ), "I420", "IYUV", "YVYU", MF_RGB( 14 ), MF_RGB( 18 ), MF_RGB( 29 ),
        "V216", "V410", "NV11" } },
};

/* same DMOs for DirectShow, devenum lists them among the decoders */
static const struct mf_transform dmos[] =
{
    { "82D353DF-90BD-4382-8BC2-3F6192B76E34", "4A69B442-28BE-4991-969C-B500ADF5D8A8" /* video decoder */,
      "WMVideo Decoder DMO", MF_VIDEO, { "WMV1", "WMV2", "WMV3", "WMVA", "WVC1", "WMVP", "WVP2", "VC1S", "theo", "AV01", "VP90" },
      { "YV12", "YUY2", "UYVY", "YVYU", "NV11", "NV12", DS_RGB( 7e ), DS_RGB( 7d ), DS_RGB( 7b ), DS_RGB( 7c ), DS_RGB( 7a ) } },
    { "2EEB4ADF-4578-4D10-BCA7-BB955F56320A", "57F2DB8B-E6BB-4513-9D43-DCD2A6593125" /* audio decoder */,
      "WMAudio Decoder DMO", MF_AUDIO, { "#352", "#353", "#354", "#355" }, { "#1", "#3" } },
    { "BBEEA841-0A63-4F52-A7AB-A9B3A84ED38A", "57F2DB8B-E6BB-4513-9D43-DCD2A6593125",
      "MP3 Decoder DMO", MF_AUDIO, { "#85" }, { "#1" } },
    { "98230571-0087-4204-B020-3282538E57D3", "D990EE14-776C-4723-BE46-3DA2F56F10B9" /* video effect */,
      "Color Converter DMO", MF_VIDEO,
      { "YV12", "YUY2", "UYVY", "AYUV", "NV12", DS_RGB( 7e ), DS_RGB( 7b ), "I420", "IYUV", "YVYU", DS_RGB( 7d ), DS_RGB( 7c ), DS_RGB( 7a ),
        "V216", "V410", "NV11", "Y41P", "Y41T", "Y42T", "YVU9" },
      { "YV12", "YUY2", "UYVY", "AYUV", "NV12", DS_RGB( 7e ), DS_RGB( 7b ), "I420", "IYUV", "YVYU", DS_RGB( 7d ), DS_RGB( 7c ), DS_RGB( 7a ),
        "V216", "V410", "NV11" } },
    { "F447B69E-1884-4A7E-8055-346F74D6EDB3", "F3602B3F-0592-48DF-A4CD-674721E7EBEB" /* audio effect */,
      "Resampler DMO", MF_AUDIO, { "#1", "#3" }, { "#1", "#3" } },
};

/* value is an array of MFT_REGISTER_TYPE_INFO */
static int seed_mf_types( FILE *f, const char *value, const char *major, const char *const types[24] )
{
    unsigned char bin[32];
    char guid[64];
    unsigned int i, n;

    fprintf( f, "\"%s\"=hex:", value );
    for (i = 0; i < 24 && types[i]; i++)
    {
        const char *t = types[i];

        snprintf( guid, sizeof(guid), "{%s" MF_BASE, major );
        if (!ds_parse_guid( guid, bin )) return 0;
        if (*t == '{') snprintf( guid, sizeof(guid), "%s", t );
        else snprintf( guid, sizeof(guid), "{%08x" MF_BASE, *t == '#' ? (unsigned int)atoi( t + 1 )
                       : (unsigned int)t[0] | (unsigned int)t[1] << 8 | (unsigned int)t[2] << 16 | (unsigned int)t[3] << 24 );
        if (!ds_parse_guid( guid, bin + 16 )) return 0;
        for (n = 0; n < 32; n++) fprintf( f, "%s%02x", i || n ? "," : "", bin[n] );
    }
    fputc( '\n', f );
    return 1;
}

static unsigned int seed_mf_transforms( FILE *f, const char *text )
{
    static const char *const roots[] = { "Software\\\\Classes", "Software\\\\Classes\\\\Wow6432Node" };
    unsigned int i, v, added = 0;
    char key[256];

    for (i = 0; i < sizeof(mf_transforms) / sizeof(mf_transforms[0]); i++)
    {
        const struct mf_transform *t = &mf_transforms[i];

        snprintf( key, sizeof(key), "MediaFoundation\\\\Transforms\\\\%s]", t->clsid );
        if (text && strstr( text, key )) continue;
        for (v = 0; v < 2; v++)
        {
            fprintf( f, "\n[%s\\\\MediaFoundation\\\\Transforms\\\\%s] 1797183057\n@=\"%s\"\n", roots[v], t->clsid, t->name );
            if (!seed_mf_types( f, "InputTypes", t->major, t->in ) || !seed_mf_types( f, "OutputTypes", t->major, t->out ))
                fprintf( stderr, "nro: registry seed: bad types for %s\n", t->name );
            fprintf( f, "\"MFTFlags\"=dword:00000001\n" );  /* MFT_ENUM_FLAG_SYNCMFT */
            fprintf( f, "\n[%s\\\\MediaFoundation\\\\Transforms\\\\Categories\\\\%s\\\\%s] 1797183057\n",
                     roots[v], t->category, t->clsid );
        }
        added++;
    }
    return added;
}

/* msdmo's keys, for DirectShow. Types are laid out like Media Foundation's pairs */
static unsigned int seed_dmos( FILE *f, const char *text )
{
    static const char *const roots[] = { "Software\\\\Classes", "Software\\\\Classes\\\\Wow6432Node" };
    unsigned int i, v, added = 0;
    char key[256];

    for (i = 0; i < sizeof(dmos) / sizeof(dmos[0]); i++)
    {
        const struct mf_transform *t = &dmos[i];

        snprintf( key, sizeof(key), "DirectShow\\\\MediaObjects\\\\%s]", t->clsid );
        if (text && strstr( text, key )) continue;
        for (v = 0; v < 2; v++)
        {
            fprintf( f, "\n[%s\\\\DirectShow\\\\MediaObjects\\\\%s] 1797183057\n@=\"%s\"\n", roots[v], t->clsid, t->name );
            if (!seed_mf_types( f, "InputTypes", t->major, t->in ) || !seed_mf_types( f, "OutputTypes", t->major, t->out ))
                fprintf( stderr, "nro: registry seed: bad types for %s\n", t->name );
            fprintf( f, "\n[%s\\\\DirectShow\\\\MediaObjects\\\\Categories\\\\%s\\\\%s] 1797183057\n",
                     roots[v], t->category, t->clsid );
        }
        added++;
    }
    return added;
}

/* wine.inf's [MCI]. Old games play music and movies with mciSendString. No cdaudio: there is no CD drive. */
static unsigned int seed_mci( FILE *f, const char *text )
{
    static const char *const roots[] = { "Software", "Software\\\\Wow6432Node" };
    static const struct { const char *name, *dll; } drivers[] =
    {
        { "AVIVideo", "mciavi32.dll" }, { "MPEGVideo", "mciqtz32.dll" }, { "Sequencer", "mciseq.dll" }, { "WaveAudio", "mciwave.dll" },
    };
    static const char *const mpegvideo[] =
    {
        "aifc", "asf", "asx", "au", "lsf", "lsx", "m1v", "m3u", "mp2", "mp2v", "mp3", "mpa", "mpe", "mpeg", "mpg", "mpv",
        "mpv2", "snd", "wax", "wm", "wma", "wmv", "wmp", "wmx", "wvx",
    };
    unsigned int i, v;

    if (text && strstr( text, "CurrentVersion\\\\MCI Extensions]" )) return 0;
    for (v = 0; v < 2; v++)
    {
        fprintf( f, "\n[%s\\\\Microsoft\\\\Windows NT\\\\CurrentVersion\\\\MCI32] 1797183057\n", roots[v] );
        for (i = 0; i < sizeof(drivers) / sizeof(drivers[0]); i++) fprintf( f, "\"%s\"=\"%s\"\n", drivers[i].name, drivers[i].dll );
        fprintf( f, "\n[%s\\\\Microsoft\\\\Windows NT\\\\CurrentVersion\\\\MCI Extensions] 1797183057\n", roots[v] );
        for (i = 0; i < sizeof(mpegvideo) / sizeof(mpegvideo[0]); i++) fprintf( f, "\"%s\"=\"MPEGVideo\"\n", mpegvideo[i] );
        fputs( "\"avi\"=\"AVIVideo\"\n\"mid\"=\"Sequencer\"\n\"midi\"=\"Sequencer\"\n\"rmi\"=\"Sequencer\"\n\"wav\"=\"WaveAudio\"\n", f );
    }
    return 1;
}

/* Codecs for msacm32 and msvfw32, from wine.inf. In system.ini because msacm32's Drivers32 loop
 * stops at the first longer value name. No vidc.IV50, ir50_32 isn't built. */
static int seed_system_ini( const char *prefix )
{
    static const char ini[] =
        "[mci]\r\nMPEGVideo=mciqtz32.dll\r\nMPEGVideo2=mciqtz32.dll\r\navivideo=mciavi32.dll\r\nsequencer=mciseq.dll\r\n"
        "waveaudio=mciwave.dll\r\n\r\n[drivers32]\r\nmsacm.imaadpcm=imaadp32.acm\r\nmsacm.msadpcm=msadp32.acm\r\n"
        "msacm.msg711=msg711.acm\r\nmsacm.l3acm=l3codeca.acm\r\nmsacm.msgsm610=msgsm32.acm\r\nvidc.mrle=msrle32.dll\r\n"
        "vidc.msvc=msvidc32.dll\r\nvidc.cvid=iccvid.dll\r\nvidc.i420=iyuv_32.dll\r\nvidc.iyuv=iyuv_32.dll\r\n";
    char path[512];
    struct stat st;
    FILE *f;
    int ok;

    snprintf( path, sizeof(path), "%s/drive_c/windows/system.ini", prefix );
    if (!stat( path, &st ) && st.st_size) return 0;
    if (!(f = fopen( path, "wb" )))  /* no windows directory yet, the next start writes it */
    {
        fprintf( stderr, "nro: can't write %s\n", path );
        return 0;
    }
    ok = fwrite( ini, 1, sizeof(ini) - 1, f ) == sizeof(ini) - 1;
    if (fclose( f )) ok = 0;
    if (!ok) remove( path );
    return ok;
}

/* Link to Software\Classes\Wow6432Node, normally made by wine.inf. Without it 32-bit games find no classes.
 * A second section for the same key sets #link on it when the server loads the file. */
static void seed_wow64_classes_link( FILE *f, const char *text )
{
    static const char key[] = "[Software\\\\Wow6432Node\\\\Classes]";
    static const char target[] = "\\Registry\\Machine\\Software\\Classes\\Wow6432Node";
    const char *p = text;
    unsigned int i;

    while (p && (p = strstr( p, key )))
    {
        const char *line = strchr( p, '\n' );
        while (line && line[1] == '#' && strncmp( line + 1, "#link", 5 )) line = strchr( line + 1, '\n' );
        if (line && !strncmp( line + 1, "#link", 5 )) return; /* already a link */
        p += sizeof(key) - 1;
    }
    fprintf( f, "\n%s 1797183057\n#link\n\"SymbolicLinkValue\"=hex(6):", key );
    for (i = 0; i < sizeof(target) - 1; i++) fprintf( f, "%s%02x,00", i ? "," : "", (unsigned char)target[i] );
    fputs( "\n", f );
    fprintf( stderr, "nro: registry seed: Software\\Wow6432Node\\Classes linked to Software\\Classes\\Wow6432Node\n" );
}

/* Folders wineboot would make. Games write under Documents without creating it, NieR hangs without it.
 * The user is "steamuser", as in Proton. */
static void create_profile_folders( const char *prefix )
{
    static const char *const dirs[] =
    {
        "drive_c", "drive_c/users", "drive_c/users/steamuser",
        "drive_c/users/steamuser/AppData", "drive_c/users/steamuser/AppData/Local",
        "drive_c/users/steamuser/AppData/Local/Temp", "drive_c/users/steamuser/AppData/LocalLow",
        "drive_c/users/steamuser/AppData/Roaming", "drive_c/users/steamuser/Contacts",
        "drive_c/users/steamuser/Desktop", "drive_c/users/steamuser/Documents",
        "drive_c/users/steamuser/Downloads", "drive_c/users/steamuser/Favorites",
        "drive_c/users/steamuser/Links", "drive_c/users/steamuser/Music",
        "drive_c/users/steamuser/Pictures", "drive_c/users/steamuser/Saved Games",
        "drive_c/users/steamuser/Searches", "drive_c/users/steamuser/Videos",
        "drive_c/users/Public", "drive_c/users/Public/Desktop", "drive_c/users/Public/Documents",
        "drive_c/users/Public/Downloads", "drive_c/users/Public/Music", "drive_c/users/Public/Pictures",
        "drive_c/users/Public/Videos", "drive_c/ProgramData",
    };
    char path[512];
    unsigned int i, made = 0;

    for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++)
    {
        snprintf( path, sizeof(path), "%s/%s", prefix, dirs[i] );
        if (!mkdir( path, 0777 )) made++;
        else if (errno != EEXIST) fprintf( stderr, "nro: profile folder %s: %s\n", path, strerror( errno ) );
    }
    if (made) fprintf( stderr, "nro: %u profile folders made\n", made );
}

/* Keys plug and play would make for a wired Xbox 360 pad, read by setupapi and win32u.
 * The device only opens with WINE_HORIZON_HID_PAD=1. */
static void seed_hidpad( FILE *f, const char *text )
{
#define HIDPAD_INSTANCE "VID_045E&PID_028E&IG_00\\\\7&HORIZON&0&0000"
#define HIDPAD_IFACE "HID#VID_045E&PID_028E&IG_00#7&HORIZON&0&0000#{4d1e55b2-f16f-11cf-88cb-001111000030}"
#define HIDPAD_CLASS "System\\\\CurrentControlSet\\\\Control\\\\DeviceClasses\\\\{4d1e55b2-f16f-11cf-88cb-001111000030}"

    if (text && strstr( text, "IG_00#7&HORIZON&0&0000" )) return;
    fprintf( f, "\n[System\\\\CurrentControlSet\\\\Enum\\\\HID\\\\" HIDPAD_INSTANCE "] 1797183057\n"
                "\"Class\"=\"HIDClass\"\n"
                "\"ClassGUID\"=\"{745a17a0-74d3-11d0-b6fe-00a0c90f57da}\"\n"
                "\"DeviceDesc\"=\"HID-compliant game controller\"\n" );
    fprintf( f, "\n[" HIDPAD_CLASS "\\\\##?#" HIDPAD_IFACE "] 1797183057\n"
                "\"DeviceInstance\"=\"HID\\\\" HIDPAD_INSTANCE "\"\n" );
    fprintf( f, "\n[" HIDPAD_CLASS "\\\\##?#" HIDPAD_IFACE "\\\\#] 1797183057\n"
                "\"SymbolicLink\"=\"\\\\\\\\?\\\\" HIDPAD_IFACE "\"\n" );
    fprintf( f, "\n[" HIDPAD_CLASS "\\\\##?#" HIDPAD_IFACE "\\\\#\\\\Control] 1797183057\n"
                "\"Linked\"=dword:00000001\n" );
    fprintf( stderr, "nro: registry seed: the console pad's HID device (Xbox 360, IG_00)\n" );
#undef HIDPAD_INSTANCE
#undef HIDPAD_IFACE
#undef HIDPAD_CLASS
}

/* The Documents folder's attributes, normally set by shell32's set_folder_attributes. Without WantsFORPARSING
 * SHGetPathFromIDList gives "::{450D8FBA-...}" instead of its path, and games can't create their saves there. */
static void seed_documents( FILE *f, const char *text, const char *const views[2] )
{
    static const char clsid[] = "{450D8FBA-AD25-11D0-98A8-0800361B1103}";
    unsigned int v, added = 0;

    for (v = 0; v < 2; v++)
    {
        char key[256];

        snprintf( key, sizeof(key), "[%s\\\\%s\\\\ShellFolder]", views[v], clsid );
        if (text && strstr( text, key )) continue;
        /* SFGAO_HASSUBFOLDER | SFGAO_FOLDER | SFGAO_FILESYSANCESTOR, and SFGAO_FILESYSTEM */
        fprintf( f, "\n%s 1797183057\n\"Attributes\"=dword:b0000000\n\"CallForAttributes\"=dword:40000000\n"
                 "\"WantsFORPARSING\"=\"\"\n", key );
        added++;
    }
    if (added) fprintf( stderr, "nro: registry seed: the Documents folder's attributes\n" );
}

static void seed_registry( const char *prefix )
{
    static const struct { const char *clsid, *name, *dll; } classes[] =
    {
        { "{BCDE0395-E52F-467C-8E3D-C4579291692E}", "MMDeviceEnumerator class", "mmdevapi.dll" },
        { "{47D4D946-62E8-11CF-93BC-444553540000}", "DirectSound Object", "dsound.dll" },
        { "{3901CC3F-84B5-4FA4-BA35-AA8172B8A09B}", "DirectSound 8.0 Object", "dsound.dll" },
        { "{B0210780-89CD-11D0-AF08-00A0C925CD16}", "DirectSoundCapture Object", "dsound.dll" },
        { "{E4BCAC13-7F99-4908-9A8E-74E3BF24B6E1}", "DirectSoundCapture 8.0 Object", "dsound.dll" },
        { "{4BDBF1F6-6B67-11D2-A4A0-00C04F72BC2B}", "DirectSoundFullDuplex Object", "dsound.dll" },
        { "{25E609E0-B259-11CF-BFC7-444553540000}", "DirectInput Object", "dinput.dll" },
        { "{25E609E1-B259-11CF-BFC7-444553540000}", "DirectInputDevice Object", "dinput.dll" },
        { "{25E609E4-B259-11CF-BFC7-444553540000}", "DirectInput8 Object", "dinput8.dll" },
        { "{25E609E5-B259-11CF-BFC7-444553540000}", "DirectInputDevice8 Object", "dinput8.dll" },
        { "{5A508685-A254-4FBA-9B82-9A24B00306AF}", "XAudio2.7 Class", "xaudio2_7.dll" },
        { "{DB05EA35-0329-4D4B-A53A-6DEAD03D3852}", "XAudio2.7 Debug Class", "xaudio2_7.dll" },
        /* older XAudio2 (2.0 to 2.6) and XACT engines */
        { "{FAC23F48-31F5-45A8-B49B-5225D61401AA}", "XAudio2.0 Class", "xaudio2_0.dll" },
        { "{FAC23F48-31F5-45A8-B49B-5225D61401DB}", "XAudio2.0 Debug Class", "xaudio2_0.dll" },
        { "{E21A7345-EB21-468E-BE50-804DB97CF708}", "XAudio2.1 Class", "xaudio2_1.dll" },
        { "{F7A76C21-53D4-46BB-AC53-8B459CAE46BD}", "XAudio2.1 Debug Class", "xaudio2_1.dll" },
        { "{B802058A-464A-42DB-BC10-B650D6F2586A}", "XAudio2.2 Class", "xaudio2_2.dll" },
        { "{97DFB7E7-5161-4015-87A9-C79E6A1952CC}", "XAudio2.2 Debug Class", "xaudio2_2.dll" },
        { "{4C5E637A-16C7-4DE3-9C46-5ED22181962D}", "XAudio2.3 Class", "xaudio2_3.dll" },
        { "{EF0AA05D-8075-4E5D-BEAD-45BE0C3CCBB3}", "XAudio2.3 Debug Class", "xaudio2_3.dll" },
        { "{03219E78-5BC3-44D1-B92E-F63D89CC6526}", "XAudio2.4 Class", "xaudio2_4.dll" },
        { "{4256535C-1EA4-4D4B-8AD5-F9DB762ECA9E}", "XAudio2.4 Debug Class", "xaudio2_4.dll" },
        { "{4C9B6DDE-6809-46E6-A278-9B6A97588670}", "XAudio2.5 Class", "xaudio2_5.dll" },
        { "{715BDD1A-AA82-436B-B0FA-6ACEA39BD0A1}", "XAudio2.5 Debug Class", "xaudio2_5.dll" },
        { "{3EDA9B49-2085-498B-9BB2-39A6778493DE}", "XAudio2.6 Class", "xaudio2_6.dll" },
        { "{47199894-7CC2-444D-9873-CED2562CC60E}", "XAudio2.6 Debug Class", "xaudio2_6.dll" },
        { "{0AA000AA-F404-11D9-BD7A-0010DC4F8F81}", "XACT Engine 2.0", "xactengine2_0.dll" },
        { "{BC3E0FC6-2E0D-4C45-BC61-D9C328319BD8}", "XACT Engine 2.4", "xactengine2_4.dll" },
        { "{CD0D66EC-8057-43F5-ACBD-66DFB36FD78C}", "XACT Engine 2.7", "xactengine2_7.dll" },
        { "{343E68E6-8F82-4A8D-A2DA-6E9A944B378C}", "XACT Engine 2.9", "xactengine2_9.dll" },
        { "{3B80EE2A-B0F5-4780-9E30-90CB39685B03}", "XACT Engine 3.0", "xactengine3_0.dll" },
        { "{962F5027-99BE-4692-A468-85802CF8DE61}", "XACT Engine 3.1", "xactengine3_1.dll" },
        { "{D3332F02-3DD0-4DE9-9AEC-20D85C4111B6}", "XACT Engine 3.2", "xactengine3_2.dll" },
        { "{94C1AFFA-66E7-4961-9521-CFDEF3128D4F}", "XACT Engine 3.3", "xactengine3_3.dll" },
        { "{0977D092-2D95-4E43-8D42-9DDCC2545ED5}", "XACT Engine 3.4", "xactengine3_4.dll" },
        { "{074B110F-7F58-4743-AEA5-12F15B5074ED}", "XACT Engine 3.5", "xactengine3_5.dll" },
        { "{248D8A3B-6256-44D3-A018-2AC96C459F47}", "XACT Engine 3.6", "xactengine3_6.dll" },
        { "{BCC782BC-6492-4C22-8C35-F5D72FE73C6E}", "XACT Engine 3.7", "xactengine3_7.dll" },
        /* DirectShow. Some games don't check CoCreateInstance(FilterGraph) and crash on NULL. */
        { "{E436EBB3-524F-11CE-9F53-0020AF0BA770}", "Filter Graph", "quartz.dll" },
        { "{E436EBB8-524F-11CE-9F53-0020AF0BA770}", "Filter Graph no thread", "quartz.dll" },
        { "{E436EBB2-524F-11CE-9F53-0020AF0BA770}", "Filter Mapper", "quartz.dll" },
        { "{CDA42200-BD88-11D0-BD4E-00A0C911CE86}", "Filter Mapper2", "quartz.dll" },
        { "{E436EBB1-524F-11CE-9F53-0020AF0BA770}", "System Reference Clock", "quartz.dll" },
        { "{1E651CC0-B199-11D0-8212-00C04FC32C45}", "Memory Allocator", "quartz.dll" },
        { "{E436EBB5-524F-11CE-9F53-0020AF0BA770}", "File Source (Async.)", "quartz.dll" },
        { "{CF49D4E0-1115-11CE-B03A-0020AF0BA770}", "AVI Decompressor", "quartz.dll" },
        { "{79376820-07D0-11CF-A24D-0020AFD79767}", "DirectSound Audio Renderer", "quartz.dll" },
        { "{E30629D1-27E5-11CE-875D-00608CB78066}", "Audio Renderer", "quartz.dll" },
        { "{70E102B0-5556-11CE-97C0-00AA0055595A}", "Video Renderer", "quartz.dll" },
        { "{6BC1CFFA-8FC1-4261-AC22-CFB4CC38DB50}", "Default Video Renderer", "quartz.dll" },
        { "{6A08CF80-0E18-11CF-A24D-0020AFD79767}", "ACM Wrapper", "quartz.dll" },
        { "{B87BEB7B-8D29-423F-AE4D-6582C10175AC}", "Video Mixing Renderer", "quartz.dll" },
        { "{51B4ABF3-748F-4E3B-A276-C828330E926A}", "Video Mixing Renderer 9", "quartz.dll" },
        { "{62BE5D10-60EB-11D0-BD3B-00A0C911CE86}", "System Device Enum", "devenum.dll" },
        /* the graph asks for it to parse "@device:..." monikers */
        { "{4315D437-5B8C-11D0-BD3B-00A0C911CE86}", "Device Moniker", "devenum.dll" },
        /* parsers and decoders, all end up in winegstreamer */
        { "{1B544C20-FD0B-11CE-8C63-00AA0044B51E}", "AVI Splitter", "quartz.dll" },
        { "{336475D0-942A-11CE-A870-00AA002FEAB5}", "MPEG-I Stream Splitter", "quartz.dll" },
        { "{D51BD5A1-7548-11CF-A520-0080C77EF58A}", "Wave Parser", "quartz.dll" },
        { "{4A2286E0-7BEF-11CE-9BD9-0000E202599C}", "MPEG Audio Decoder", "quartz.dll" },
        { "{FEB50740-7BEF-11CE-9BD9-0000E202599C}", "MPEG Video Decoder", "quartz.dll" },
        /* quartz/parser.c colour_create, some games insert it themselves */
        { "{1643E180-90F5-11CE-97D5-00AA0055595A}", "Color Space Converter", "quartz.dll" },
        { "{060AF76C-68DD-11D0-8FC1-00C04FD9189D}", "Seeking", "quartz.dll" },
        { "{99D54F63-1A69-41AE-AA4D-C976EB3F0713}", "Allocator / Presenter", "quartz.dll" },
        { "{187463A0-5BB7-11D3-ACBE-0080C75E246E}", "WM ASF Reader", "qasf.dll" },
        { "{94297043-BD82-4DFD-B0DE-8177739C6D20}", "DMO Wrapper Filter", "qasf.dll" },
        /* DMOs the wrapper loads, each forwards to its winegstreamer transform */
        { "{2EEB4ADF-4578-4D10-BCA7-BB955F56320A}", "WMA Decoder DMO", "wmadmod.dll" },
        { "{82D353DF-90BD-4382-8BC2-3F6192B76E34}", "WMV Decoder MFT", "wmvdecod.dll" },
        { "{98230571-0087-4204-B020-3282538E57D3}", "Color Converter DMO", "colorcnv.dll" },
        { "{F447B69E-1884-4A7E-8055-346F74D6EDB3}", "Resampler DMO", "resampledmo.dll" },
        { "{BBEEA841-0A63-4F52-A7AB-A9B3A84ED38A}", "MP3 Decoder DMO", "mp3dmod.dll" },
        { "{88753B26-5B24-49BD-B2E7-0C445C78C982}", "Video Processor MFT", "msvproc.dll" },
        { "{62CE7E72-4C71-4D20-B15D-452831A87D9D}", "H264 Decoder MFT", "msmpeg2vdec.dll" },
        /* .mp4 source, mfplat asks for it by CLSID. Without it Unity's VideoPlayer retries forever and leaks
         * files. */
        { "{271C3902-6095-4C45-A22F-20091816EE9E}", "MPEG4 Byte Stream Handler", "mfmp4srcsnk.dll" },
        /* mfmp4srcsnk falls back to this one, winedmo has no unix side here */
        { "{317DF618-5E5A-468A-9F15-D827A9A08162}", "Generic Decodebin Byte Stream Handler", "winegstreamer.dll" },
        { "{587EEB6A-7336-4EBD-A4F2-91C948DE622C}", "GStreamer scheme handler", "winegstreamer.dll" },
        { "{480B1517-C8E9-4EAE-B006-E6300718D85D}", "GStreamer audio decoder", "winegstreamer.dll" },
        { "{E7889A8A-2083-4844-8370-5EE349B14503}", "Wine AAC decoder", "winegstreamer.dll" },
        { "{1F1E273D-12C0-4B3A-8E9B-1933C2498AEA}", "Wine H264 decoder", "winegstreamer.dll" },
        { "{32D186A7-218F-4C75-8876-DD77273A8999}", "AAC Decoder MFT", "msauddecmft.dll" },
        { "{480B1517-C8E9-4EAF-B006-E6300718D85D}", "Wine Audio Decoder MFT", "msauddecmft.dll" },
        /* IMFMediaEngine, source reader by CLSID, WMP control, MP3 decoder filter */
        { "{B44392DA-499B-446B-A4CB-005FEAD0E6D5}", "MediaEngineClassFactory", "mfmediaengine.dll" },
        { "{48E2ED0F-98C2-4A37-BED5-166312DDD83F}", "MFReadWrite Class Factory", "mfreadwrite.dll" },
        { "{6BF52A52-394A-11D3-B153-00C04F79FAA6}", "Windows Media Player", "wmp.dll" },
        { "{38BE3000-DBF4-11D0-860E-00A024CFEF6D}", "MPEG Layer-3 Decoder", "l3codecx.ax" },
        { "{272BFBFB-50D0-4078-B600-1E959C301337}", "Wine AVI splitter", "winegstreamer.dll" },
        { "{C9F285F8-4380-4121-971F-49A95316C27B}", "Wine MPEG audio decoder", "winegstreamer.dll" },
        { "{5ED2E5F6-BF3E-4180-83A4-4847CC5B4EA3}", "Wine MPEG video decoder", "winegstreamer.dll" },
        { "{1D81A5A2-7F3E-4C2B-9A51-6C0A5D3E8B17}", "Wine quartz color space converter", "winegstreamer.dll" },
        { "{84CD8E3E-B221-434A-8882-9D6C8DF490E1}", "Wine MP3 decoder", "winegstreamer.dll" },
        { "{A8EDBF98-2442-42C5-85A1-AB05A580DF53}", "Wine MPEG-1 splitter", "winegstreamer.dll" },
        { "{3F839EC7-5EA6-49E1-80C2-1EA300F8B0E0}", "Wine WAVE parser", "winegstreamer.dll" },
        { "{F9D8D64E-A144-47DC-8EE0-F53498372C29}", "GStreamer splitter filter", "winegstreamer.dll" },
        { "{D527607F-89CB-4E94-9571-BCFE62175613}", "Wine video processor", "winegstreamer.dll" },
        { "{5B4D4E54-0620-4CF9-94AE-7823965C28B6}", "Wine WMA decoder", "winegstreamer.dll" },
        { "{62EE5DDB-4F52-48E2-8928-787B0253A0BC}", "Wine WMV decoder", "winegstreamer.dll" },
        { "{92F35E78-15A5-486B-888E-575F99651CE2}", "Wine resampler", "winegstreamer.dll" },
        { "{F47E2DA5-E370-47B7-903A-078DDD45A5CC}", "Wine color converter", "winegstreamer.dll" },
        /* Text Services Framework. NieR's name entry takes no text without it. */
        { "{529A9E6B-6587-4F23-AB9E-9C7D683E3C50}", "TF_ThreadMgr", "msctf.dll" },
        { "{33C53A50-F456-4884-B049-85FD643ECFED}", "TF_InputProcessorProfiles", "msctf.dll" },
        { "{A4B544A1-438D-4B41-9325-869523E2D6C7}", "TF_CategoryMgr", "msctf.dll" },
        { "{EBB08C45-6C4A-4FDC-AE53-4EB8C4C7DB8E}", "TF_LangBarMgr", "msctf.dll" },
        { "{3CE74DE4-53D3-4D74-8B83-431B3828BA53}", "TF_DisplayAttributeMgr", "msctf.dll" },
        /* Factories only, windowscodecs registers its codecs on first use. Some games don't check for NULL. */
        { "{CACAF262-9370-4615-A13B-9F5539DA4C0A}", "WIC Imaging Factory", "windowscodecs.dll" },
        { "{317D06E8-5F24-433D-BDF7-79CE68D8ABC2}", "WIC Imaging Factory 2", "windowscodecs.dll" },
        { "{56FDF344-FD6D-11D0-958A-006097C9A090}", "Task Bar Communication", "explorerframe.dll" },
        /* WMI. Games ask it which DirectInput pads are Xbox ones (Microsoft's IsXInputDevice sample). Without it
         * a game can read the right stick from an axis the pad doesn't have and see it held up. */
        { "{4590F811-1D3A-11D0-891F-00AA004B2E24}", "WBEM Locator", "wbemprox.dll" },
    };
    static const char *const views[] = { "Software\\\\Classes\\\\CLSID", "Software\\\\Classes\\\\Wow6432Node\\\\CLSID" };
    char path[512], *text = NULL;
    FILE *f;
    long size = 0;
    unsigned int i, v, added = 0, ds_added, mf_added, dmo_added, mci_added, crypto_added;

    if (!prefix) return;
    snprintf( path, sizeof(path), "%s/system.reg", prefix );
    if ((f = fopen( path, "rb" )))
    {
        fseek( f, 0, SEEK_END );
        size = ftell( f );
        fseek( f, 0, SEEK_SET );
        if (size > 0 && (text = malloc( size + 1 )) && fread( text, 1, size, f ) == (size_t)size) text[size] = 0;
        else { free( text ); text = NULL; size = 0; }
        fclose( f );
    }
    if (!(f = fopen( path, size ? "ab" : "wb" )))
    {
        fprintf( stderr, "nro: registry seed: can't open %s\n", path );
        free( text );
        return;
    }
    if (!size) fputs( "WINE REGISTRY Version 2\n;; All keys relative to REGISTRY\\\\Machine\n\n#arch=win64\n", f );
    for (i = 0; i < sizeof(classes) / sizeof(classes[0]); i++)
    {
        int wrote = 0;

        for (v = 0; v < 2; v++)
        {
            char key[256];

            /* Check each view on its own: a 32-bit game's DllRegisterServer fills only Wow6432Node */
            snprintf( key, sizeof(key), "[%s\\\\%s\\\\InprocServer32]", views[v], classes[i].clsid );
            if (text && strstr( text, key )) continue;
            fprintf( f, "\n[%s\\\\%s] 1797183057\n@=\"%s\"\n", views[v], classes[i].clsid, classes[i].name );
            fprintf( f, "\n[%s\\\\%s\\\\InprocServer32] 1797183057\n@=\"%s\"\n\"ThreadingModel\"=\"Both\"\n",
                     views[v], classes[i].clsid, classes[i].dll );
            wrote = 1;
        }
        if (wrote) added++;
    }
    ds_added = seed_directshow( f, text, views );
    mf_added = seed_mf_transforms( f, text );
    dmo_added = seed_dmos( f, text );
    mci_added = seed_mci( f, text );
    crypto_added = seed_crypto( f, text );
    seed_vcruntime( f, text );
    seed_wow64_classes_link( f, text );
    seed_documents( f, text, views );
    seed_hidpad( f, text );
    fclose( f );
    free( text );
    fprintf( stderr, "nro: registry seed: %u COM classes, %u DirectShow filters/categories, %u Media Foundation transforms, "
             "%u DMOs, %u MCI tables, %u crypto providers added to %s\n", added, ds_added, mf_added, dmo_added, mci_added,
             crypto_added, path );
    if (seed_system_ini( prefix )) fprintf( stderr, "nro: system.ini written (ACM and Video for Windows codecs)\n" );
}

/* fsdev keeps the file offset unlocked, so two threads writing at once corrupt the log.
 * Wrap _write_r (--wrap in build.sh) to write one at a time; pwrite to the log appends. */
_ssize_t __real__write_r( struct _reent *r, int fd, const void *buf, size_t len );

static Mutex log_write_lock;  /* libnx one: usable before any thread is attached */
static void *log_file;  /* the newlib file behind fds 1 and 2, Wine's std handles are dups of them */

/* horizon_posix.c: pwrite to the log becomes an append */
int horizon_is_log_fd( int fd )
{
    __handle *handle;

    if (fd == 1 || fd == 2) return 1;
    if (fd < 0 || !log_file || !(handle = __get_handle( fd ))) return 0;
    return handle->fileStruct == log_file;
}

extern volatile int horizon_trace_on;
extern void horizon_video_splash_start(void);

_ssize_t __wrap__write_r( struct _reent *r, int fd, const void *buf, size_t len )
{
    __handle *handle = fd > 2 ? __get_handle( fd ) : NULL;
    _ssize_t ret;

    if (fd != 1 && fd != 2 && (!log_file || !handle || handle->fileStruct != log_file))
        return __real__write_r( r, fd, buf, len );
    /* dropped unless R3 turned the trace on, writing every syscall to the SD makes games unplayable */
    if (!horizon_trace_on && len >= 5 && !memcmp( buf, "fex: ", 5 )) return len;
    mutexLock( &log_write_lock );
    ret = __real__write_r( r, fd, buf, len );
    mutexUnlock( &log_write_lock );
    return ret;
}

/* The wineserver creates the Unix side of every socket, without this ws2_32 gives WSAESOCKTNOSUPPORT.
 * Call before the server starts: atexit is reversed, so the server stops before socketExit. */
static void start_sockets( int remote )
{
    SocketInitConfig config = *socketGetDefaultInitConfig();
    Result rc = 1;

    if (remote)  /* reads from the PC (horizon_remote.c) wait in calls of their own */
    {
        config.num_bsd_sessions += 3;
        if (R_FAILED( rc = socketInitialize( &config ) ))
            fprintf( stderr, "nro: socketInitialize with %u sessions failed: %#x\n", config.num_bsd_sessions, rc );
    }
    if (R_FAILED( rc )) rc = socketInitializeDefault();
    if (R_FAILED( rc )) fprintf( stderr, "nro: socketInitializeDefault failed: %#x\n", rc );
    else atexit( socketExit );
}

int main( int argc, char *argv[] )
{
    static char arg0[] = "wine";
    char **wargv, *program;
    int i, n = 0, remote;

    /* open once only: Horizon refuses a second write handle on the same file */
    /* keep the previous run's log, it may have a crash */
    remove( "sdmc:/steamgrator/wine.prev.log" );
    rename( "sdmc:/steamgrator/wine.log", "sdmc:/steamgrator/wine.prev.log" );
    int log = open( "sdmc:/steamgrator/wine.log", O_WRONLY | O_CREAT | O_TRUNC, 0644 );
    if (log >= 0)
    {
        dup2( log, 1 );
        dup2( log, 2 );
        if (log > 2) close( log );
        {
            __handle *handle = __get_handle( 2 );
            if (handle) log_file = handle->fileStruct;
        }
    }
    setvbuf( stdout, NULL, _IONBF, 0 );
    setvbuf( stderr, NULL, _IONBF, 0 );
    fprintf( stderr, "nro: start (log fd %d)\n", log );

    if (hz_thread_attach()) fprintf( stderr, "nro: hz_thread_attach failed\n" );
    atexit( release_process_memory );  /* first: runs last */
    log_address_space();
    load_env_file();
    set_return_nro();
    load_launch_env();
    for (i = 0; i < argc; i++) fprintf( stderr, "nro: argv[%d] %s\n", i, argv[i] );
    program = argc > 1 ? argv[1] : default_program();
    horizon_chain_init( argc > 0 ? argv[0] : NULL, program );
    remote = getenv( "SG_REMOTE" ) && getenv( "SG_REMOTE" )[0];
    if (remote)  /* game files are on the PC: before anything looks at them */
    {
        start_sockets( 1 );
        if (horizon_identity_init() || horizon_remote_start() != 1) return 1;
        atexit( horizon_remote_shutdown );
    }
    make_reloc_sidecar( program );
    setup_wow64_arena( program );
    probe_low_memory();
    start_watchdog();
    start_profiler();
    start_heap_sampler();
    if (!remote) start_sockets( 0 );
    /* no exec here: argv[0] "wine" + WINELOADERNOEXEC skip reexec_loader */
    setenv( "WINELOADERNOEXEC", "1", 1 );
    setenv( "WINEPREFIX", "/steamgrator/prefix", 0 );
    setenv( "HOME", "/steamgrator", 0 );
    setenv( "USER", "steamgrator", 0 );
    /* wineboot would set these. Some games build the save path from LOCALAPPDATA.
     * Same folders as create_profile_folders. */
    setenv( "USERPROFILE", "C:\\users\\steamuser", 0 );
    setenv( "HOMEDRIVE", "C:", 0 );
    setenv( "HOMEPATH", "\\users\\steamuser", 0 );
    setenv( "USERNAME", "steamuser", 0 );
    setenv( "APPDATA", "C:\\users\\steamuser\\AppData\\Roaming", 0 );
    setenv( "LOCALAPPDATA", "C:\\users\\steamuser\\AppData\\Local", 0 );
    /* wineboot never runs, so system32 is empty: makes the loader take builtins from lib/wine */
    setenv( "WINEBOOTSTRAPMODE", "1", 1 );
    setenv( "WINEDEBUG", "err+all,warn+module,+loaddll,+process", 0 );
    /* Horizon can't catch faults: FEX's default SMC mode relies on write faults, and a null read would kill the
     * process. */
    /* the app's FEX options first, SMCChecks among them, so they win over the default below */
    horizon_accel_startup();
    setenv( "FEX_SMCCHECKS", "wxfull", 0 );
    setenv( "FEX_GUESTNULLCHECKS", "1", 0 );
    setenv( "FEX_COOPERATIVESUSPEND", "1", 0 );
    /* each x86 thread costs ~70 MiB in FEX and DXVK starts one compiler per core */
    setenv( "DXVK_CONFIG", "dxvk.numCompilerThreads = 2", 0 );
    /* win32u uses EGL only when asked. WINE_USE_EGL=0 turns GL off */
    setenv( "WINE_USE_EGL", "1", 0 );
    /* DXVK is in system32 and syswow64 of the prefix. Without this wined3d would run instead. */
    setenv( "WINEDLLOVERRIDES", "dxgi,d3d11,d3d10core,d3d9,d3d8=n", 0 );
    setenv( "WINE_CPU_TOPOLOGY", "4", 0 );
    /* without the cache every shader is converted again on each run. Z: is the SD card */
    mkdir( "sdmc:/steamgrator/dxvk-cache", 0777 );
    setenv( "DXVK_SHADER_CACHE_PATH", "Z:\\steamgrator\\dxvk-cache", 0 );
    /* warnings and errors */
    setenv( "GST_DEBUG", "2", 0 );
    /* after the setenvs (the GPU driver reads the environment) and the arena checks above */
    horizon_video_splash_start();

    /* opengl32 is here because wined3d imports it */
    if (hz_dl_register( "win32u.so", win32u_syms ) || hz_dl_register( "winevulkan.so", winevulkan_syms ) ||
        hz_dl_register( "libvulkan.so.1", libvulkan_syms ) || hz_dl_register( "opengl32.so", opengl32_syms ) ||
        hz_dl_register( "libEGL.so.1", libegl_syms ) ||
        hz_dl_register( "libfreetype.so.6", libfreetype_syms ) || hz_dl_register( "wineoss.so", wineoss_syms ) ||
        hz_dl_register( "winegstreamer.so", winegstreamer_syms ))
    {
        fprintf( stderr, "nro: hz_dl_register win32u/winevulkan/libvulkan failed\n" );
        return 1;
    }
    if (horizon_register_crypto_unixlibs())   /* crypt32.so, bcrypt.so, secur32.so over mbedTLS */
    {
        fprintf( stderr, "nro: hz_dl_register crypt32/bcrypt/secur32 failed\n" );
        return 1;
    }
    if (horizon_register_net_unixlibs())   /* dnsapi.so, nsiproxy.so (horizon_unixlibs_net.c) */
    {
        fprintf( stderr, "nro: hz_dl_register dnsapi/nsiproxy failed\n" );
        return 1;
    }
    if (hz_dl_register( "ws2_32.so", ws2_32_syms ))
    {
        fprintf( stderr, "nro: hz_dl_register ws2_32 failed\n" );
        return 1;
    }
    /* same unix side for the 32-bit frontend */
    if (hz_dl_register( "libarm64ecfex.so", fex_syms ) || hz_dl_register( "libwow64fex.so", fex_syms ))
    {
        fprintf( stderr, "nro: hz_dl_register failed\n" );
        return 1;
    }
    /* identity first: the drive devices copy the replaced sdmc device */
    if (!remote && horizon_identity_init())
    {
        fprintf( stderr, "nro: horizon_identity_init failed\n" );
        return 1;
    }
    if (horizon_dosdevices_init( getenv( "WINEPREFIX" ) ))
    {
        fprintf( stderr, "nro: horizon_dosdevices_init failed\n" );
        return 1;
    }
    create_profile_folders( getenv( "WINEPREFIX" ) );
    seed_registry( getenv( "WINEPREFIX" ) );
    seed_vcruntime_files( getenv( "WINEPREFIX" ), "/steamgrator/wine/lib/wine" );
    seed_steam( getenv( "WINEPREFIX" ) );
    /* the wineserver thread starts on ntdll's first server_connect, once the prefix exists */
    fprintf( stderr, "nro: registered libarm64ecfex.so, libwow64fex.so and the C:/Z: devices\n" );

    if (!(wargv = calloc( argc + 2, sizeof(*wargv) ))) return 1;
    wargv[n++] = arg0;
    if (argc > 1) for (i = 1; i < argc; i++) wargv[n++] = argv[i];
    else wargv[n++] = program;
    wargv[n] = NULL;

    /* Steam starts a game in its own folder */
    if (wargv[1][0] == '/')
    {
        char dir[512], *slash;
        snprintf( dir, sizeof(dir), "%s", wargv[1] );
        if ((slash = strrchr( dir, '/' )) && slash != dir)
        {
            *slash = 0;
            if (chdir( dir )) fprintf( stderr, "nro: chdir %s failed: errno %d\n", dir, errno );
            setenv( "PWD", dir, 1 );  /* the cwd moves to the prefix next, ntdll takes the initial directory from PWD */
        }
    }
    /* also a HID device: input.hid_pad, on by default for Unity, whose legacy input finds pads only that way */
    if (!getenv( "WINE_HORIZON_HID_PAD" ))
    {
        struct stat st;
        setenv( "WINE_HORIZON_HID_PAD", stat( "UnityPlayer.dll", &st ) ? "0" : "1", 0 );
        fprintf( stderr, "nro: HID pad %s (auto: %s)\n", getenv( "WINE_HORIZON_HID_PAD" )[0] == '1' ? "on" : "off",
                 getenv( "WINE_HORIZON_HID_PAD" )[0] == '1' ? "a Unity game" : "not a Unity game" );
    }
    else fprintf( stderr, "nro: HID pad %s (input.hid_pad / env.txt)\n",
                  getenv( "WINE_HORIZON_HID_PAD" )[0] == '1' ? "on" : "off" );
    fprintf( stderr, "nro: __wine_main %s\n", wargv[1] );
    __wine_main( n, wargv );
    return 0;
}
