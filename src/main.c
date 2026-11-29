#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <psp2/avplayer.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <vita2d.h>

#define SCREEN_W 960
#define SCREEN_H 544
#define CDRAM_ALIGNMENT 0x40000u
#define AUDIO_PORT_FRAMES 1024
#define AUDIO_THREAD_PRIORITY 0x10000100
#define AUDIO_THREAD_STACK 0x4000

static SceUID g_runtime_module = -1;
static SceAvPlayerHandle g_player = (SceAvPlayerHandle)-1;
static SceUID g_audio_thread = -1;
static int g_audio_port = -1;
static volatile int g_audio_running = 0;
static volatile int g_audio_error = 0;

static int audio_output_thread(SceSize args, void *argp);

/* These two exports are present in the official SceAvPlayer stub library,
 * although current public VitaSDK headers omit their prototypes. */
extern int sceAvPlayerStreamCount(SceAvPlayerHandle handle);
extern int sceAvPlayerEnableStream(SceAvPlayerHandle handle, uint32_t stream_id);

static uint32_t align_up_u32(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

static uint32_t safe_alignment(uint32_t alignment) {
    uint32_t result = 8;
    if (alignment <= result) return result;
    while (result < alignment && result < 0x10000000u) result <<= 1;
    return result;
}

static void *av_allocate(void *arg, uint32_t alignment, uint32_t size) {
    (void)arg;
    if (size == 0) return NULL;
    void *memory = memalign(safe_alignment(alignment), size);
    if (memory) memset(memory, 0, size);
    return memory;
}

static void av_deallocate(void *arg, void *memory) {
    (void)arg;
    free(memory);
}

static void *av_allocate_texture(void *arg, uint32_t alignment, uint32_t size) {
    (void)arg;
    if (size == 0) return NULL;
    if (alignment < CDRAM_ALIGNMENT) alignment = CDRAM_ALIGNMENT;
    alignment = safe_alignment(alignment);
    size = align_up_u32(size, alignment);

    SceKernelAllocMemBlockOpt options;
    memset(&options, 0, sizeof(options));
    options.size = sizeof(options);
    options.attr = SCE_KERNEL_ALLOC_MEMBLOCK_ATTR_HAS_ALIGNMENT;
    options.alignment = alignment;

    SceUID block = sceKernelAllocMemBlock(
        "HivemindVitaFrame", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,
        size, &options
    );
    if (block < 0) return NULL;

    void *memory = NULL;
    if (sceKernelGetMemBlockBase(block, &memory) < 0 || !memory) {
        sceKernelFreeMemBlock(block);
        return NULL;
    }

    int result = sceGxmMapMemory(
        memory, size,
        SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE
    );
    if (result < 0) {
        sceKernelFreeMemBlock(block);
        return NULL;
    }

    memset(memory, 0, size);
    return memory;
}

static void av_deallocate_texture(void *arg, void *memory) {
    (void)arg;
    if (!memory) return;
    vita2d_wait_rendering_done();
    SceUID block = sceKernelFindMemBlockByAddr(memory, 0);
    if (block >= 0) {
        sceGxmUnmapMemory(memory);
        sceKernelFreeMemBlock(block);
    }
}

static int load_avplayer_runtime(void) {
    if (g_runtime_module >= 0) return 0;
    int status = 0;
    SceUID module = sceKernelLoadStartModule(
        "app0:modules/reAvPlayer.suprx", 0, NULL, 0, NULL, &status
    );
    if (module < 0) {
        printf("reAvPlayer load failed: 0x%08X\n", (unsigned)module);
        return module;
    }
    g_runtime_module = module;
    return 0;
}

/* AvPlayer handles are opaque pointers stored in an int on real hardware.
 * Valid handles can have bit 31 set, so do not use handle < 0 as the test. */
static int avplayer_handle_is_error(SceAvPlayerHandle handle) {
    uint32_t value = (uint32_t)handle;
    return value == 0 || (value & 0xFFFF0000u) == 0x806A0000u;
}

static int open_video_player(const char *path) {
    int result = load_avplayer_runtime();
    if (result < 0) return result;

    SceAvPlayerInitData init_data;
    memset(&init_data, 0, sizeof(init_data));
    init_data.memoryReplacement.allocate = av_allocate;
    init_data.memoryReplacement.deallocate = av_deallocate;
    init_data.memoryReplacement.allocateTexture = av_allocate_texture;
    init_data.memoryReplacement.deallocateTexture = av_deallocate_texture;
    init_data.basePriority = 0xA0;
    /* Match the working Vita-Media-Player configuration: allow six
       decoded frames and explicitly start after enabling the streams. */
    init_data.numOutputVideoFrameBuffers = 6;
    init_data.autoStart = SCE_FALSE;
    init_data.debugLevel = 0;

    g_player = sceAvPlayerInit(&init_data);
    if (avplayer_handle_is_error(g_player)) {
        result = g_player ? (int)g_player : -1;
        g_player = (SceAvPlayerHandle)-1;
        return result;
    }

    result = sceAvPlayerAddSource(g_player, path);
    if (result < 0) {
        sceAvPlayerClose(g_player);
        g_player = (SceAvPlayerHandle)-1;
        return result;
    }

    /* AddSource is asynchronous. Wait for stream metadata, then explicitly
       enable both the video and audio streams before starting playback.
       Without this, some MP4s play audio while GetVideoData never yields
       displayable frames. */
    int stream_count = 0;
    for (int attempt = 0; attempt < 1500; ++attempt) {
        stream_count = sceAvPlayerStreamCount(g_player);
        if (stream_count > 0) break;
        sceKernelDelayThread(10000);
    }
    if (stream_count <= 0) {
        sceAvPlayerClose(g_player);
        g_player = (SceAvPlayerHandle)-1;
        return stream_count < 0 ? stream_count : -2;
    }

    int video_enabled = 0;
    for (uint32_t i = 0; i < (uint32_t)stream_count; ++i) {
        SceAvPlayerStreamInfo stream_info;
        memset(&stream_info, 0, sizeof(stream_info));
        result = sceAvPlayerGetStreamInfo(g_player, i, &stream_info);
        if (result < 0) continue;

        if (stream_info.type == SCE_AVPLAYER_VIDEO ||
            stream_info.type == SCE_AVPLAYER_AUDIO) {
            result = sceAvPlayerEnableStream(g_player, i);
            if (result < 0) {
                sceAvPlayerClose(g_player);
                g_player = (SceAvPlayerHandle)-1;
                return result;
            }
            if (stream_info.type == SCE_AVPLAYER_VIDEO)
                video_enabled = 1;
        }
    }

    if (!video_enabled) {
        sceAvPlayerClose(g_player);
        g_player = (SceAvPlayerHandle)-1;
        return -3;
    }

    result = sceAvPlayerStart(g_player);
    if (result < 0) {
        sceAvPlayerClose(g_player);
        g_player = (SceAvPlayerHandle)-1;
        return result;
    }
    return 0;
}

static int start_audio_output(void) {
    g_audio_port = sceAudioOutOpenPort(
        SCE_AUDIO_OUT_PORT_TYPE_BGM,
        AUDIO_PORT_FRAMES,
        48000,
        SCE_AUDIO_OUT_MODE_STEREO
    );
    if (g_audio_port < 0) return g_audio_port;

    g_audio_error = 0;
    g_audio_running = 1;
    g_audio_thread = sceKernelCreateThread(
        "HivemindVitaAudio", audio_output_thread,
        AUDIO_THREAD_PRIORITY, AUDIO_THREAD_STACK, 0, 0, NULL
    );
    if (g_audio_thread < 0) {
        g_audio_running = 0;
        sceAudioOutReleasePort(g_audio_port);
        g_audio_port = -1;
        return g_audio_thread;
    }

    int result = sceKernelStartThread(g_audio_thread, 0, NULL);
    if (result < 0) {
        g_audio_running = 0;
        sceKernelDeleteThread(g_audio_thread);
        g_audio_thread = -1;
        sceAudioOutReleasePort(g_audio_port);
        g_audio_port = -1;
        return result;
    }
    return 0;
}

static int audio_output_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    int current_rate = 48000;
    int current_channels = 2;

    while (g_audio_running && sceAvPlayerIsActive(g_player)) {
        SceAvPlayerFrameInfo frame;
        memset(&frame, 0, sizeof(frame));
        if (!sceAvPlayerGetAudioData(g_player, &frame)) {
            sceKernelDelayThread(1000);
            continue;
        }
        if (!frame.pData || frame.details.audio.size == 0) continue;

        int rate = (int)frame.details.audio.sampleRate;
        int channels = (int)frame.details.audio.channelCount;
        if (rate <= 0 || (channels != 1 && channels != 2)) {
            g_audio_error = -1;
            continue;
        }

        if (rate != current_rate || channels != current_channels) {
            int mode = channels == 1
                ? SCE_AUDIO_OUT_MODE_MONO : SCE_AUDIO_OUT_MODE_STEREO;
            int result = sceAudioOutSetConfig(g_audio_port, -1, rate, mode);
            if (result < 0) {
                g_audio_error = result;
                continue;
            }
            current_rate = rate;
            current_channels = channels;
        }

        int result = sceAudioOutOutput(g_audio_port, frame.pData);
        if (result < 0) {
            g_audio_error = result;
            break;
        }
    }

    sceAudioOutOutput(g_audio_port, NULL);
    g_audio_running = 0;
    sceKernelExitDeleteThread(0);
    return 0;
}

static void stop_audio_output(void) {
    g_audio_running = 0;
    if (g_audio_thread >= 0) {
        sceKernelWaitThreadEnd(g_audio_thread, NULL, NULL);
        sceKernelDeleteThread(g_audio_thread);
        g_audio_thread = -1;
    }
    if (g_audio_port >= 0) {
        sceAudioOutReleasePort(g_audio_port);
        g_audio_port = -1;
    }
}

static void draw_video_frame(const SceAvPlayerFrameInfo *frame) {
    vita2d_texture texture;
    memset(&texture, 0, sizeof(texture));
    uint32_t width = frame->details.video.width;
    uint32_t height = frame->details.video.height;
    if (!frame->pData || width < 64 || height < 64) return;

    if (sceGxmTextureInitLinear(
            &texture.gxm_tex, frame->pData,
            SCE_GXM_TEXTURE_FORMAT_YVU420P2_CSC1,
            width, height, 0
        ) < 0) return;

    vita2d_texture_set_filters(
        &texture, SCE_GXM_TEXTURE_FILTER_LINEAR,
        SCE_GXM_TEXTURE_FILTER_LINEAR
    );

    float scale_x = (float)SCREEN_W / (float)width;
    float scale_y = (float)SCREEN_H / (float)height;
    float scale = scale_x < scale_y ? scale_x : scale_y;
    float draw_w = (float)width * scale;
    float draw_h = (float)height * scale;
    vita2d_draw_texture_scale(
        &texture,
        ((float)SCREEN_W - draw_w) * 0.5f,
        ((float)SCREEN_H - draw_h) * 0.5f,
        scale, scale
    );
}

static int play_intro(void) {
    int result = open_video_player("app0:/intro.mp4");
    if (result < 0) return result;

    result = start_audio_output();
    if (result < 0) {
        sceAvPlayerClose(g_player);
        g_player = (SceAvPlayerHandle)-1;
        return result;
    }

    SceAvPlayerFrameInfo video_frame;
    memset(&video_frame, 0, sizeof(video_frame));
    int have_frame = 0;

    while (sceAvPlayerIsActive(g_player)) {
        SceAvPlayerFrameInfo next_frame;
        memset(&next_frame, 0, sizeof(next_frame));
        if (sceAvPlayerGetVideoData(g_player, &next_frame)) {
            video_frame = next_frame;
            have_frame = 1;
        }

        vita2d_start_drawing();
        vita2d_clear_screen();
        if (have_frame) draw_video_frame(&video_frame);
        vita2d_end_drawing();
        vita2d_swap_buffers();

        /* Decoder-owned frame memory may be recycled as soon as the next
           frame is requested. Fence GXM before returning to SceAvPlayer. */
        vita2d_wait_rendering_done();
    }

    stop_audio_output();
    sceAvPlayerClose(g_player);
    g_player = (SceAvPlayerHandle)-1;
    return g_audio_error;
}

static int show_menu(int last_error) {
    vita2d_pgf *font = vita2d_load_default_pgf();
    SceCtrlData pad;

    for (;;) {
        vita2d_start_drawing();
        vita2d_clear_screen();
        if (font) {
            vita2d_pgf_draw_text(font, 64, 150,
                RGBA8(115, 238, 210, 255), 2.0f, "HIVEMIND VITA");
            vita2d_pgf_draw_text(font, 66, 205,
                RGBA8(235, 239, 245, 255), 1.0f,
                "Native H.264 / MP4 playback");
            vita2d_pgf_draw_text(font, 66, 350,
                RGBA8(235, 239, 245, 255), 1.0f,
                "CROSS  -  Play intro");
            vita2d_pgf_draw_text(font, 66, 395,
                RGBA8(235, 239, 245, 255), 1.0f,
                "CIRCLE -  Exit");
            if (last_error < 0) {
                char message[80];
                snprintf(message, sizeof(message),
                    "Playback returned: 0x%08X", (unsigned)last_error);
                vita2d_pgf_draw_text(font, 66, 465,
                    RGBA8(255, 135, 135, 255), 0.8f, message);
            }
        }
        vita2d_end_drawing();
        vita2d_swap_buffers();

        memset(&pad, 0, sizeof(pad));
        sceCtrlPeekBufferPositive(0, &pad, 1);
        if (pad.buttons & SCE_CTRL_CROSS) {
            if (font) vita2d_free_pgf(font);
            return 1;
        }
        if (pad.buttons & SCE_CTRL_CIRCLE) {
            if (font) vita2d_free_pgf(font);
            return 0;
        }
    }
}

int main(void) {
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    if (vita2d_init() < 0) {
        sceKernelExitProcess(1);
        return 1;
    }

    /* Let vita2d perform one VBlank wait in swap_buffers per frame. */
    vita2d_set_vblank_wait(1);
    vita2d_set_clear_color(RGBA8(0, 0, 0, 255));

    /* Original startup behavior: black screen before the intro. */
    sceKernelDelayThread(2 * 1000 * 1000);

    int last_error = play_intro();
    while (show_menu(last_error)) {
        last_error = play_intro();
    }

    vita2d_wait_rendering_done();
    vita2d_fini();
    sceKernelExitProcess(0);
    return 0;
}
