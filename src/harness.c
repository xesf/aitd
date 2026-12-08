/*
 * harness.c - staged bring-up driver.
 *
 * The engine is reconstructed incrementally, so it is useful to run it up to
 * a chosen point and stop there. game_main (main.c) stays a faithful
 * transcription of 0x4078b7; everything scaffolding-shaped lives here.
 *
 *   --stage=init     run engine_init, report what came up, shut down
 *   --stage=video    init, then present a test pattern for a few seconds
 *   --stage=font     init, then draw the font glyph sheet from ITD_RESS entry 1
 *   --stage=intro    init, then game_run(1, 0, 0) - the intro
 *   --stage=menu     init, then one pass of main_menu_run
 *   --stage=life-check  list every life script with the editor, fail on any
 *                    that does not end at its length
 *   --stage=install  copy the game folder out of the disc image
 *
 * AITD_FRAMES caps how long the presenting stages run, so a scripted check
 * never blocks.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aitd.h"
#include "picture.h"
#include "cdimage.h"
#include "game.h"
#include "harness.h"
#include "draw.h"
#include "menu.h"
#include "editor/editor.h"
#include "editor/writer.h"
#include "editor/project.h"
#include "exe_tables.h"
#include "pak.h"
#include "savegame.h"
#include "platform.h"
#include "subsystems.h"

static int frame_budget(void)
{
    const char *env = getenv("AITD_FRAMES");
    int frames = (env != NULL) ? atoi(env) : 0;

    return (frames > 0) ? frames : 180;  /* ~3 seconds at 60 Hz */
}

static void report_state(void)
{
    const struct game_profile *profile = game_current();

    printf("game            : %s%s\n",
           profile != NULL ? profile->name : "(none)",
           "");
    printf("screen          : %dx%d\n", g_screen_width, g_screen_height);
    printf("front/back      : %p / %p\n",
           (void *)g_front_buffer, (void *)g_back_buffer);
    printf("font blob       : %p\n", g_font_data);
    printf("cd audio ready  : %d (option %d)\n",
           g_cdaudio_ready, g_opt_cdaudio_enabled);
    printf("sound ready     : %d (option %d)\n",
           g_sound_ready, g_opt_sound_enabled);
    printf("voice.cfg       : %d\n", g_voice_cfg_value);
    printf("caches          : body=%p anim=%p life=%p samp=%p\n",
           (void *)g_cache_body, (void *)g_cache_anim,
           (void *)g_cache_life, (void *)g_cache_sample);
}

/* Drains the event queue and reports whether a quit was requested. */
static int pump_events(void)
{
    struct platform_event event;

    while (platform_poll_event(&event)) {
        if (event.kind == PLATFORM_EVENT_QUIT) {
            return 1;
        }
        if (event.kind == PLATFORM_EVENT_KEY_DOWN && event.code == 53) {
            return 1;  /* Escape */
        }
    }

    return 0;
}

/*
 * A palette and a pattern that exercise the whole video path: an indexed
 * plane, a 6 bit VGA palette, and the present call.
 */
static void draw_test_pattern(void)
{
    u8 *palette = g_back_buffer + (size_t)g_screen_width * (size_t)g_screen_height;
    int x, y, i;

    for (i = 0; i < 256; i++) {
        palette[i * 3 + 0] = (u8)i;
        palette[i * 3 + 1] = (u8)(255 - i);
        palette[i * 3 + 2] = (u8)((i * 3) & 0xff);
    }

    for (y = 0; y < g_screen_height; y++) {
        for (x = 0; x < g_screen_width; x++) {
            g_back_buffer[y * g_screen_width + x] = (u8)((x ^ y) & 0xff);
        }
    }

    /*
     * Orientation marker: a solid bar across rows 4..11 only. Index 1 is
     * (1, 254, 3) in the ramp above, which nothing else in the pattern
     * produces over a whole row. If the presented window shows this bar near
     * the bottom, the display path is flipped.
     */
    for (y = 4; y < 12; y++) {
        for (x = 0; x < g_screen_width; x++) {
            g_back_buffer[y * g_screen_width + x] = 1;
        }
    }

    platform_video_set_palette(palette);
}

/*
 * Writes what the engine is about to present as a PPM: the indexed plane
 * resolved through the palette that sits in the frame buffer tail. Lets a
 * scripted run check pixels without capturing a window.
 */
static void dump_frame(const char *path)
{
    const u8 *palette = g_blit_source
                      + (size_t)g_screen_width * (size_t)g_screen_height;
    FILE *fp = fopen(path, "wb");
    int i;
    int count = g_blit_width * g_blit_height;

    if (fp == NULL) {
        fprintf(stderr, "cannot write %s\n", path);
        return;
    }

    fprintf(fp, "P6\n%d %d\n255\n", g_blit_width, g_blit_height);

    for (i = 0; i < count; i++) {
        u8 index = g_blit_source[i];

        /* Palettes are 8 bit per channel here, matching the backend. */
        fwrite(palette + index * 3, 1, 3, fp);
    }

    fclose(fp);
    printf("wrote %s (%dx%d)\n", path, g_blit_width, g_blit_height);
}

static int run_presenting_loop(const char *label);

static int run_presenting_stage(const char *label)
{
    const char *dump = getenv("AITD_DUMP_FRAME");

    if (dump != NULL) {
        dump_frame(dump);
    }

    return run_presenting_loop(label);
}

static int run_presenting_loop(const char *label)
{
    int frames = frame_budget();
    int i;

    printf("stage %s: presenting %d frames\n", label, frames);

    for (i = 0; i < frames; i++) {
        if (pump_events()) {
            printf("stage %s: quit after %d frames\n", label, i);
            break;
        }

        platform_video_present(g_blit_source, g_blit_width, g_blit_height);

        if (i == 0) {
            const char *capture = getenv("AITD_CAPTURE");

            if (capture != NULL && platform_video_capture(capture)) {
                printf("captured %s\n", capture);
            }
        }

        platform_delay(16);
    }

    return 0;
}

static void check_line(int error, const char *where, const char *what, void *user)
{
    (void)user;
    printf("%s: %s: %s\n", error ? "error" : "warning", where, what);
}

int harness_run(int argc, char **argv)
{
    const char *stage = NULL;
    int i;

    for (i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--stage=", 8) == 0) {
            stage = argv[i] + 8;
        }
    }

    if (stage == NULL) {
        stage = getenv("AITD_STAGE");
    }

    if (stage == NULL) {
        return 0;  /* not a harness run; game_main takes over */
    }

    game_detect();

    if (strcmp(stage, "init") == 0) {
        engine_init();
        report_state();
        engine_shutdown();
        return 1;
    }

    if (strcmp(stage, "video") == 0) {
        engine_init();
        report_state();
        draw_test_pattern();
        run_presenting_stage("video");
        engine_shutdown();
        return 1;
    }

    if (strcmp(stage, "intro") == 0) {
        engine_init();
        g_transition_flag = 1;
        game_run(1, 0, 0);           /* 0x4079af */
        run_presenting_stage("intro");
        engine_shutdown();
        return 1;
    }

    if (strcmp(stage, "game") == 0) {
        extern int g_frame_limit;
        extern const char *g_frame_dump_path;
        const char *floor = getenv("AITD_FLOOR");
        const char *room = getenv("AITD_ROOM");

        engine_init();
        g_frame_limit = frame_budget();
        g_frame_dump_path = getenv("AITD_DUMP_FRAME");
        if (getenv("AITD_LOAD") != NULL) {
            /* A saved game instead of the start: AITD_LOAD=dir,slot. */
            int dir = 0, slot = 0;

            sscanf(getenv("AITD_LOAD"), "%d,%d", &dir, &slot);
            draw_init();
            g_present_buffer = g_screen;
            if (!savegame_read_slot(dir, slot)) {
                fprintf(stderr, "AITD_LOAD: no save %d,%d\n", dir, slot);
            } else {
                g_init_view = 2;
                game_scene_loop(1);
            }
            engine_shutdown();
            return 1;
        }
        game_run(floor ? (s16)atoi(floor) : (s16)game_current()->start_floor,
                 room ? (s16)atoi(room) : (s16)game_current()->start_room, 1);
        engine_shutdown();
        return 1;
    }

    if (strcmp(stage, "install") == 0) {
        /* Copy the game folder out of the disc image in AITD_DATA_DIR. */
        char path[1024];
        int count;

        platform_resolve_path("ITD_RESS.PAK", path, sizeof(path));
        count = cdimage_extract_all();
        printf("installed %d files from the disc image\n", count);
        return 1;
    }

    if (strcmp(stage, "pictures") == 0) {
        /* Every full screen picture of ITD_RESS.PAK as <prefix>_<entry>.ppm
         * (AITD_DUMP_FRAME is the prefix); the packaging art comes from
         * these. */
        const char *prefix = getenv("AITD_DUMP_FRAME") != NULL ? getenv("AITD_DUMP_FRAME") : "picture";
        static u8 pixels[640 * 400];
        u8 palette[AITD_PALETTE_BYTES];
        int entry, count = 0;

        engine_init();
        for (entry = 0; entry < 256; entry++) {
            char path[1024];
            FILE *fp;
            int i;

            memcpy(palette, g_palette_buffer, sizeof(palette));
            memset(pixels, 0, sizeof(pixels));
            if (picture_load(entry, pixels, palette) < 0) {
                continue;
            }
            for (i = 0; i < g_screen_width * g_screen_height && pixels[i] == 0; i++) {
            }
            if (i == g_screen_width * g_screen_height) {
                continue;       /* not a picture */
            }
            snprintf(path, sizeof(path), "%s_%03d.ppm", prefix, entry);
            if ((fp = fopen(path, "wb")) == NULL) {
                continue;
            }
            fprintf(fp, "P6\n%d %d\n255\n", g_screen_width, g_screen_height);
            for (i = 0; i < g_screen_width * g_screen_height; i++) {
                fwrite(palette + pixels[i] * 3, 1, 3, fp);
            }
            fclose(fp);
            count++;
        }
        printf("stage pictures: %d written\n", count);
        engine_shutdown();
        return 1;
    }

    if (strcmp(stage, "life-check") == 0) {
        /* The editor's life listing over every script of the title. */
        int bad;

        engine_init();
        bad = ed_life_check(1);
        engine_shutdown();
        return bad == 0 ? 1 : (exit(1), 1);
    }

    if (strcmp(stage, "life-text") == 0) {
        /* AITD_LIFE=<n>: script n of LISTLIFE.PAK as text (writer.h), or
         * AITD_LIFE=all for every script. */
        const char *env = getenv("AITD_LIFE");
        u32 size = 0;
        u8 *script;
        char *text;

        engine_init();
        if (getenv("AITD_TRACK") != NULL) {
            /* AITD_TRACK=<n>: track n of LISTTRAK.PAK instead */
            script = pak_load("LISTTRAK.PAK", atoi(getenv("AITD_TRACK")), &size);
            text = script != NULL ? track_disassemble(script, size) : NULL;
        } else if (env != NULL && strcmp(env, "all") == 0) {
            /* AITD_LIFE=all: every script, each after a "# script n" line */
            int n;

            for (n = 0; (script = pak_load("LISTLIFE.PAK", n, &size)) != NULL; n++) {
                text = life_disassemble(script, size);
                printf("# script %d\n%s", n, text != NULL ? text : "");
                free(text);
                mem_free(script);
            }
            text = NULL;
        } else {
            script = pak_load("LISTLIFE.PAK", env != NULL ? atoi(env) : 0, &size);
            text = script != NULL ? life_disassemble(script, size) : NULL;
        }
        if (text != NULL) {
            fputs(text, stdout);
        }
        free(text);
        mem_free(script);
        engine_shutdown();
        return 1;
    }

    if (strcmp(stage, "project-check") == 0) {
        /* AITD_PROJECT=<folder>: the project's sources checked
         * (editor/project_check.c); fails on errors. */
        const char *dir = getenv("AITD_PROJECT");
        int errors, warnings = 0;

        if (dir == NULL || dir[0] == '\0') {
            fprintf(stderr, "set AITD_PROJECT to the project's folder\n");
            exit(1);
        }
        errors = project_check(dir, check_line, NULL, &warnings);
        printf("project-check: %d error%s, %d warning%s\n", errors, errors == 1 ? "" : "s",
               warnings, warnings == 1 ? "" : "s");
        return errors == 0 ? 1 : (exit(1), 1);
    }

    if (strcmp(stage, "new") == 0 || strcmp(stage, "pack") == 0) {
        /* AITD_PROJECT=<folder>: a new game from the starter kit, or the
         * engine's files built from a project (editor/project.c). */
        const char *dir = getenv("AITD_PROJECT");
        int ok;

        if (dir == NULL || dir[0] == '\0') {
            fprintf(stderr, "set AITD_PROJECT to the project's folder\n");
            exit(1);
        }
        exe_tables_init();
        ok = stage[0] == 'n' ? project_new(dir) : project_pack(dir);
        if (!ok) {
            fprintf(stderr, "%s\n", project_error());
            exit(1);
        }
        printf("stage %s: %s\n", stage, dir);
        return 1;
    }

    if (strcmp(stage, "roundtrip") == 0) {
        /* The writers over every file of the title they cover. */
        int bad;

        engine_init();
        bad = roundtrip_check();
        engine_shutdown();
        return bad == 0 ? 1 : (exit(1), 1);
    }

    if (strcmp(stage, "menu") == 0) {
        int choice;

        engine_init();
        choice = main_menu_run();    /* 0x4079bd */
        printf("stage menu: main_menu_run returned %d\n", choice);
        run_presenting_stage("menu");
        engine_shutdown();
        return 1;
    }

    fprintf(stderr, "unknown stage '%s'\n", stage);
    return 1;
}
