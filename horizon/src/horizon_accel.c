/* Reads the app's settings for the game. env.txt wins over them. Options that need memory faults are left out
 * on purpose. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <hzposix.h>

void horizon_audio_load_chime(void);

#define PRESET_FILE "sdmc:/steamgrator/wine/fex-preset.txt"

enum { ACCEL_SAFE, ACCEL_FAST, ACCEL_FASTEST, ACCEL_UNSAFE, ACCEL_COUNT };
static const char *const preset_names[ACCEL_COUNT] = { "safe", "fast", "fastest", "unsafe" };
/* only for files without a "lender=" line (the app always writes one) */
static const int preset_lender[ACCEL_COUNT] = { 0, 1, 1, 1 };

static const struct
{
    const char *name;
    const char *values[ACCEL_COUNT];  /* per preset; for CallRetStackKB only when the file has no line for it */
    const char *allowed;              /* '|' separated; NULL: a number */
} options[] =
{
    { "TSOEnabled",            { "1", "1", "1", "0" },                         "0|1" },
    { "VectorTSOEnabled",      { "1", "0", "0", "0" },                         "0|1" },
    { "MemcpySetTSOEnabled",   { "1", "0", "0", "0" },                         "0|1" },
    /* not in the app, only for older files */
    { "HalfBarrierTSOEnabled", { "1", "1", "1", "1" },                         "0|1" },
    { "TSOBackpatchPadding",   { "0", "0", "0", "0" },                         "0|1" },
    { "VolatileMetadata",      { "1", "1", "1", "1" },                         "0|1" },
    { "X87ReducedPrecision",   { "0", "0", "1", "1" },                         "0|1" },
    { "Multiblock",            { "1", "1", "1", "1" },                         "0|1" },
    { "MaxInst",               { "5000", "5000", "5000", "5000" },             NULL },
    { "SMCChecks",             { "wxfull", "wximage", "wximage", "wximage" },  "wximage|wxfull|full|none" },
    /* 0: a null access ends the game */
    { "GuestNullChecks",       { "1", "1", "1", "0" },                         "0|1" },
    { "DisableL2Cache",        { "1", "1", "1", "1" },                         "0|1" },
    { "DynamicL1Cache",        { "1", "1", "1", "1" },                         "0|1" },
    { "ABILocalFlags",         { "0", "1", "1", "1" },                         "0|1" },
    { "CallRetStackKB",        { "4096", "2048", "2048", "2048" },             "256|512|1024|2048|4096" },
    { "CallRetRing",           { "1", "1", "1", "1" },                         "0|1" },
    { "RetMissDispatch",       { "1", "1", "1", "1" },                         "0|1" },
    { "BlockHeaderLookup",     { "1", "1", "1", "1" },                         "0|1" },
};
#define NUM_OPTIONS (sizeof(options) / sizeof(options[0]))

static int allowed( int i, const char *v )
{
    const char *a = options[i].allowed;
    size_t n = strlen( v );

    if (!a)
    {
        long x;
        char *end;
        if (!n) return 0;
        x = strtol( v, &end, 10 );
        return !*end && x >= 100 && x <= 100000;
    }
    while (*a)
    {
        const char *bar = strchr( a, '|' );
        size_t len = bar ? (size_t)(bar - a) : strlen( a );
        if (len == n && !strncmp( a, v, n )) return 1;
        if (!bar) break;
        a = bar + 1;
    }
    return 0;
}

static void env_name( char *out, size_t size, const char *option )
{
    size_t i = snprintf( out, size, "FEX_" );
    for (; *option && i + 1 < size; option++) out[i++] = toupper( (unsigned char)*option );
    out[i] = 0;
}

/* call after env.txt, before the port's FEX_* defaults and Wine */
void horizon_accel_startup(void)
{
    char line[160], var[48], summary[512], dxvk_config[160];
    char values[NUM_OPTIONS][16];
    char hud[8] = "off", gpu_memory[8] = "2048", corner[4] = "br";
    int preset = ACCEL_FAST, custom = 0, lender = -1, from_file = 0, lender_pos = HZ_LEND_POS_END, compilers = 2;
    int lazy_reserve = 1, extended_reserve = 0, video_pool = 1, video_sysmem = -1, parallel_wake = -1, lender_max_mb = 3072, kernel_stack_kb = 0, old_stacks = 1, old_lender_pos = 1;
    size_t i, len;
    const char *path = getenv( "SG_GAME_SETTINGS" );
    FILE *f = path && *path ? fopen( path, "r" ) : NULL;

    if (path && *path && !f) fprintf( stderr, "nro: game settings %s missing, using the global ones\n", path );
    if (!f)
    {
        path = PRESET_FILE;
        f = fopen( path, "r" );
    }

    memset( values, 0, sizeof(values) );
    if (f)
    {
        while (fgets( line, sizeof(line), f ))
        {
            len = strlen( line );
            while (len && (line[len - 1] == '\n' || line[len - 1] == '\r' || line[len - 1] == ' ')) line[--len] = 0;
            if (!strncmp( line, "preset=", 7 ))
            {
                int p;
                for (p = 0; p < ACCEL_COUNT; p++) if (!strcmp( line + 7, preset_names[p] )) break;
                if (p < ACCEL_COUNT) preset = p;
                else if (!strcmp( line + 7, "custom" )) custom = 1;
                else fprintf( stderr, "nro: %s: unknown preset \"%s\", using fast\n", path, line + 7 );
            }
            else if (!strncmp( line, "stack_defaults=", 15 )) old_stacks = 0;
            else if (!strncmp( line, "lender_defaults=", 16 )) old_lender_pos = 0;
            else if (!strncmp( line, "lender=", 7 )) lender = strcmp( line + 7, "off" ) != 0;
            else if (!strncmp( line, "lender_pos=", 11 ))
            {
                if (!strcmp( line + 11, "start" )) lender_pos = HZ_LEND_POS_START;
                else if (!strcmp( line + 11, "middle" )) lender_pos = HZ_LEND_POS_MIDDLE;
                else if (!strcmp( line + 11, "end" )) lender_pos = HZ_LEND_POS_END;
                else
                {
                    lender_pos = HZ_LEND_POS_END;
                    fprintf( stderr, "nro: %s: WARNING lender_pos=%s is not start|middle|end, using end\n", path, line + 11 );
                }
            }
            else if (!strncmp( line, "lender_max_mb=", 14 ))
            {
                int mb = atoi( line + 14 );
                mb = (mb + 64) / 128 * 128;  /* the app's steps, 128 MB to 3 GB */
                lender_max_mb = mb < 128 ? 128 : mb > 3072 ? 3072 : mb;
            }
            else if (!strncmp( line, "mem.kernel_stack_kb=", 20 ))
            {
                int kb = atoi( line + 20 );
                if (kb == 256 || kb == 512 || kb == 1024) kernel_stack_kb = kb;
                else fprintf( stderr, "nro: %s: mem.kernel_stack_kb=%s is not 256|512|1024\n", path, line + 20 );
            }
            else if (!strncmp( line, "mem.lazy_reserve=", 17 )) lazy_reserve = strcmp( line + 17, "0" ) != 0;
            else if (!strncmp( line, "mem.extended_reserve=", 21 )) extended_reserve = !strcmp( line + 21, "1" );
            else if (!strcmp( line, "launch.parallel_programs=1" )) setenv( "SG_PROCESSES", "1", 0 );  /* env.txt wins */
            else if (!strncmp( line, "mem.video_pool=", 15 )) video_pool = strcmp( line + 15, "0" ) != 0;
            else if (!strncmp( line, "video.system_memory=", 20 )) video_sysmem = !strcmp( line + 20, "1" );
            else if (!strncmp( line, "video.resolution=", 17 ))
            {
                if (!strcmp( line + 17, "720" ) || !strcmp( line + 17, "1080" )) setenv( "HZ_SCREEN", line + 17, 0 );  /* env.txt wins */
                else fprintf( stderr, "nro: %s: video.resolution=%s is not 720|1080\n", path, line + 17 );
            }
            else if (!strncmp( line, "sync.parallel_wake=", 19 )) parallel_wake = !strcmp( line + 19, "1" );
            else if (!strncmp( line, "input.hid_pad=", 14 ))
            {
                /* auto: nro_main.c decides (on for Unity games) */
                if (!strcmp( line + 14, "on" )) setenv( "WINE_HORIZON_HID_PAD", "1", 0 );  /* env.txt wins */
                else if (!strcmp( line + 14, "off" )) setenv( "WINE_HORIZON_HID_PAD", "0", 0 );
                else if (strcmp( line + 14, "auto" ))
                    fprintf( stderr, "nro: %s: input.hid_pad=%s is not auto|on|off\n", path, line + 14 );
            }
            else if (!strncmp( line, "overlay.corner=", 15 ))
            {
                const char *v = line + 15;
                if (strlen( v ) == 2 && strchr( "tb", v[0] ) && strchr( "lr", v[1] )) strcpy( corner, v );
            }
            else if (!strncmp( line, "dxvk.hud=", 9 ))
            {
                if (!strcmp( line + 9, "off" ) || !strcmp( line + 9, "fps" ) || !strcmp( line + 9, "full" )) strcpy( hud, line + 9 );
            }
            else if (!strncmp( line, "dxvk.compilers=", 15 ))
            {
                int n = atoi( line + 15 );
                if (n >= 1 && n <= 4) compilers = n;
            }
            else if (!strncmp( line, "dxvk.gpu_memory=", 16 ))
            {
                int n = atoi( line + 16 );
                if (!strcmp( line + 16, "auto" ) || (n >= 256 && n <= 8192 && strlen( line + 16 ) < sizeof(gpu_memory)))
                    strcpy( gpu_memory, line + 16 );
            }
            else if (!strncmp( line, "fex.", 4 ))
            {
                char *eq = strchr( line, '=' );
                if (!eq) continue;
                *eq = 0;
                for (i = 0; i < NUM_OPTIONS; i++) if (!strcmp( line + 4, options[i].name )) break;
                if (i == NUM_OPTIONS) fprintf( stderr, "nro: %s: option %s is not settable here\n", path, line + 4 );
                else if (!allowed( i, eq + 1 ) || strlen( eq + 1 ) >= sizeof(values[i]))
                    fprintf( stderr, "nro: %s: %s=%s is not a valid value\n", path, line + 4, eq + 1 );
                else
                {
                    strcpy( values[i], eq + 1 );
                    from_file++;
                }
            }
        }
        fclose( f );
    }
    /* Older files hold every value, so the old defaults mean "default". Same in the app. */
    if (old_stacks)
    {
        for (i = 0; i < NUM_OPTIONS; i++)
            if (!strcmp( options[i].name, "CallRetStackKB" ) && !strcmp( values[i], "4096" )) values[i][0] = 0;
        if (kernel_stack_kb == 1024) kernel_stack_kb = 0;
    }
    if (old_lender_pos && lender_pos == HZ_LEND_POS_MIDDLE) lender_pos = HZ_LEND_POS_END;
    if (!kernel_stack_kb) kernel_stack_kb = preset == ACCEL_SAFE ? 1024 : 512;
    if (lender < 0) lender = preset_lender[preset];
    if (video_sysmem < 0) video_sysmem = preset == ACCEL_SAFE;
    if (parallel_wake < 0) parallel_wake = preset >= ACCEL_FASTEST;

    summary[0] = 0;
    for (i = 0; i < NUM_OPTIONS; i++)
    {
        const char *value = values[i][0] ? values[i] : options[i].values[preset];
        const char *cur;

        env_name( var, sizeof(var), options[i].name );
        cur = getenv( var );
        if (cur && strcmp( cur, value ))
            fprintf( stderr, "nro: %s=%s from env.txt overrides the settings' %s\n", var, cur, value );
        setenv( var, value, 0 );
        len = strlen( summary );
        snprintf( summary + len, sizeof(summary) - len, "%s%s=%s", i ? " " : "", options[i].name, getenv( var ) );
    }
    /* no overwrite: env.txt wins */
    if (strcmp( hud, "off" )) setenv( "DXVK_HUD", strcmp( hud, "fps" ) ? "fps,frametimes,gpuload,compiler,memory" : "fps", 0 );
    /* OpenGL goes through Zink, which has its own HUD */
    if (strcmp( hud, "off" )) setenv( "GALLIUM_HUD", strcmp( hud, "fps" ) ? "fps,frametime" : "fps", 0 );
    if (!strcmp( gpu_memory, "auto" ))
        snprintf( dxvk_config, sizeof(dxvk_config), "dxvk.numCompilerThreads = %d", compilers );
    else
        snprintf( dxvk_config, sizeof(dxvk_config), "dxvk.numCompilerThreads = %d; dxgi.maxDeviceMemory = %s; dxgi.maxSharedMemory = %s",
                  compilers, gpu_memory, gpu_memory );
    setenv( "DXVK_CONFIG", dxvk_config, 0 );
    setenv( "STEAMGRATOR_OVERLAY_CORNER", corner, 0 );  /* always: our steamclient does nothing without it */
    horizon_audio_load_chime();
    setenv( "WINE_HORIZON_LAZY_RESERVE", lazy_reserve ? "1" : "0", 0 );  /* env.txt wins */
    setenv( "HZ_MEDIA_LAZY", video_pool ? "1" : "0", 0 );  /* env.txt wins */
    setenv( "WINE_HORIZON_VIDEO_SYSMEM", video_sysmem ? "1" : "0", 0 );  /* env.txt wins */
    if (video_sysmem) fprintf( stderr, "nro: compatible video mode on (video.system_memory=1)\n" );
    setenv( "WINE_HORIZON_PARALLEL_WAKE", parallel_wake ? "1" : "0", 0 );  /* env.txt wins */
    parallel_wake = !strcmp( getenv( "WINE_HORIZON_PARALLEL_WAKE" ), "1" );
    hz_ntsync_set_parallel_wake( parallel_wake );
    fprintf( stderr, "nro: parallel thread wake %s\n", parallel_wake ? "on" : "off" );
    if (extended_reserve) setenv( "HZ_LAZY_VA_GB", "96", 0 );  /* before the first mmap; env.txt wins */
    {
        char kb[16];
        snprintf( kb, sizeof(kb), "%d", kernel_stack_kb );
        setenv( "WINE_KERNEL_STACK_SIZE", kb, 0 );  /* env.txt wins */
    }
    hz_lend_set_enabled( lender );
    hz_lend_set_position( lender_pos );
    hz_lend_set_limit( (size_t)lender_max_mb << 20 );
    fprintf( stderr, "nro: FEX settings (%s, %s%s, %d set by hand): %s; memory lender %s%s, position %s%s; kernel stack %s KB; DXVK %s, HUD %s\n",
             f ? path : "no file: defaults", custom ? "custom on " : "preset ", preset_names[preset], from_file,
             summary, lender ? "on" : "off", lender && !hz_lend_enabled() ? " (but HZ_LEND_MIN_MB=0 keeps it off)" : "",
             hz_lend_position_name( hz_lend_position() ),
             hz_lend_position() != lender_pos ? " (HZ_LEND_POS overrides the setting)" : "",
             getenv( "WINE_KERNEL_STACK_SIZE" ), getenv( "DXVK_CONFIG" ), getenv( "DXVK_HUD" ) ? getenv( "DXVK_HUD" ) : "off" );
}
