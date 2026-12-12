#ifndef KYS_SRC_ENGINE_H
#define KYS_SRC_ENGINE_H

#include "Color.h"
#include "PointerInput.h"
#include "SpriteAtlas.h"

#include "SDL3/SDL.h"
#include "SDL3_image/SDL_image.h"
#include "SDL3_ttf/SDL_ttf.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <span>
#include <map>
#include <memory>
#include <print>
#include <string>
#include <thread>
#include <unordered_map>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#ifndef NOMINMAX
#define NOMINMAX
#endif

#ifndef M_PI
#define M_PI 3.1415926535897
#endif

// Low-level wrapper layer encapsulating SDL functions.
// Replacing the backend requires reimplementing everything below and redefining all constants and types.

// Each SDL function or struct typically appears once; everything else uses aliases.

using AudioCallback = std::function<void(uint8_t*, int)>;
using Renderer = SDL_Renderer;
using Window = SDL_Window;
using Texture = SDL_Texture;
using Rect = SDL_Rect;
using FRect = SDL_FRect;
using Keycode = SDL_Keycode;
using Surface = SDL_Surface;
using Gamepad = SDL_Gamepad;
using Haptic = SDL_Haptic;
using PixelFormat = SDL_PixelFormat;
using FPoint = SDL_FPoint;
using EventFilter = SDL_EventFilter;

enum Align
{
    ALIGN_LEFT,
    ALIGN_MIDDLE,
    ALIGN_RIGHT
};

#define WINDOWPOS_CENTERED SDL_WINDOWPOS_CENTERED

// Audio spec type is unused in other files.
using AudioSpec = SDL_AudioSpec;
// Use SDL's event struct directly.
using EngineEvent = SDL_Event;

// Copied directly from SDL.
// Redefine these when switching backends.
// Probably over-abstracted.
enum EngineEventType
{
    EVENT_FIRST = SDL_EVENT_FIRST,
    // Quit / close button
    EVENT_QUIT = SDL_EVENT_QUIT,
    // App events
    EVENT_WILL_ENTER_BACKGROUND = SDL_EVENT_WILL_ENTER_BACKGROUND,
    EVENT_DID_ENTER_BACKGROUND = SDL_EVENT_DID_ENTER_BACKGROUND,
    EVENT_WILL_ENTER_FOREGROUND = SDL_EVENT_WILL_ENTER_FOREGROUND,
    EVENT_DID_ENTER_FOREGROUND = SDL_EVENT_DID_ENTER_FOREGROUND,
    EVENT_TERMINATING = SDL_EVENT_TERMINATING,
    //window
    //BP_WINDOWEVENT = SDL_WINDOWEVENT,
    //BP_SYSWMEVENT = SDL_SYSWMEVENT,
    // Keyboard
    EVENT_KEY_DOWN = SDL_EVENT_KEY_DOWN,
    EVENT_KEY_UP = SDL_EVENT_KEY_UP,
    EVENT_TEXT_EDITING = SDL_EVENT_TEXT_EDITING,
    EVENT_TEXT_INPUT = SDL_EVENT_TEXT_INPUT,
    // Mouse
    EVENT_MOUSE_MOTION = SDL_EVENT_MOUSE_MOTION,
    EVENT_MOUSE_BUTTON_DOWN = SDL_EVENT_MOUSE_BUTTON_DOWN,
    EVENT_MOUSE_BUTTON_UP = SDL_EVENT_MOUSE_BUTTON_UP,
    EVENT_MOUSE_WHEEL = SDL_EVENT_MOUSE_WHEEL,
    // Joystick
    EVENT_JOYSTICK_AXIS_MOTION = SDL_EVENT_JOYSTICK_AXIS_MOTION,
    EVENT_JOYSTICK_BALL_MOTION = SDL_EVENT_JOYSTICK_BALL_MOTION,
    EVENT_JOYSTICK_HAT_MOTION = SDL_EVENT_JOYSTICK_HAT_MOTION,
    EVENT_JOYSTICK_BUTTON_DOWN = SDL_EVENT_JOYSTICK_BUTTON_DOWN,
    EVENT_JOYSTICK_BUTTON_UP = SDL_EVENT_JOYSTICK_BUTTON_UP,
    EVENT_JOYSTICK_ADDED = SDL_EVENT_JOYSTICK_ADDED,
    EVENT_JOYSTICK_REMOVED = SDL_EVENT_JOYSTICK_REMOVED,
    // Gamepad
    EVENT_GAMEPAD_AXIS_MOTION = SDL_EVENT_GAMEPAD_AXIS_MOTION,
    EVENT_GAMEPAD_BUTTON_DOWN = SDL_EVENT_GAMEPAD_BUTTON_DOWN,
    EVENT_GAMEPAD_BUTTON_UP = SDL_EVENT_GAMEPAD_BUTTON_UP,
    EVENT_GAMEPAD_ADDED = SDL_EVENT_GAMEPAD_ADDED,
    EVENT_GAMEPAD_REMOVED = SDL_EVENT_GAMEPAD_REMOVED,
    EVENT_GAMEPAD_REMAPPED = SDL_EVENT_GAMEPAD_REMAPPED,
    // Touch
    EVENT_FINGER_DOWN = SDL_EVENT_FINGER_DOWN,
    EVENT_FINGER_UP = SDL_EVENT_FINGER_UP,
    EVENT_FINGER_MOTION = SDL_EVENT_FINGER_MOTION,
    EVENT_FINGER_CANCELED = SDL_EVENT_FINGER_CANCELED,

    // Clipboard
    EVENT_CLIPBOARD_UPDATE = SDL_EVENT_CLIPBOARD_UPDATE,
    // Drag and drop
    EVENT_DROP_FILE = SDL_EVENT_DROP_FILE,
    // Render events
    EVENT_RENDER_TARGETS_RESET = SDL_EVENT_RENDER_TARGETS_RESET,

    // Window events
    EVENT_WINDOW_SHOWN = SDL_EVENT_WINDOW_SHOWN,
    EVENT_WINDOW_HIDDEN = SDL_EVENT_WINDOW_HIDDEN,
    EVENT_WINDOW_EXPOSED = SDL_EVENT_WINDOW_EXPOSED,

    EVENT_WINDOW_MOVED = SDL_EVENT_WINDOW_MOVED,

    EVENT_WINDOW_RESIZED = SDL_EVENT_WINDOW_RESIZED,
    EVENT_WINDOW_PIXEL_SIZE_CHANGED = SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED,
    EVENT_WINDOW_MINIMIZED = SDL_EVENT_WINDOW_MINIMIZED,
    EVENT_WINDOW_MAXIMIZED = SDL_EVENT_WINDOW_MAXIMIZED,
    EVENT_WINDOW_RESTORED = SDL_EVENT_WINDOW_RESTORED,

    EVENT_WINDOW_MOUSE_ENTER = SDL_EVENT_WINDOW_MOUSE_ENTER,
    EVENT_WINDOW_MOUSE_LEAVE = SDL_EVENT_WINDOW_MOUSE_LEAVE,
    EVENT_WINDOW_FOCUS_GAINED = SDL_EVENT_WINDOW_FOCUS_GAINED,
    EVENT_WINDOW_FOCUS_LOST = SDL_EVENT_WINDOW_FOCUS_LOST,
    EVENT_WINDOW_CLOSE_REQUESTED = SDL_EVENT_WINDOW_CLOSE_REQUESTED,

    EVENT_LAST = SDL_EVENT_LAST
};

enum KeyBoard
{
    K_UNKNOWN = SDLK_UNKNOWN,
    K_LEFT = SDLK_LEFT,
    K_RIGHT = SDLK_RIGHT,
    K_UP = SDLK_UP,
    K_DOWN = SDLK_DOWN,
    K_SPACE = SDLK_SPACE,
    K_ESCAPE = SDLK_ESCAPE,
    K_RETURN = SDLK_RETURN,
    K_DELETE = SDLK_DELETE,
    K_BACKSPACE = SDLK_BACKSPACE,
    K_TAB = SDLK_TAB,
    K_0 = SDLK_0,
    K_1 = SDLK_1,
    K_2 = SDLK_2,
    K_3 = SDLK_3,
    K_4 = SDLK_4,
    K_PLUS = SDLK_PLUS,
    K_COMMA = SDLK_COMMA,
    K_MINUS = SDLK_MINUS,
    K_PERIOD = SDLK_PERIOD,
    K_EQUALS = SDLK_EQUALS,
    K_A = SDLK_A,
    K_B = SDLK_B,
    K_C = SDLK_C,
    K_D = SDLK_D,
    K_E = SDLK_E,
    K_F = SDLK_F,
    K_G = SDLK_G,
    K_H = SDLK_H,
    K_I = SDLK_I,
    K_J = SDLK_J,
    K_K = SDLK_K,
    K_L = SDLK_L,
    K_M = SDLK_M,
    K_N = SDLK_N,
    K_O = SDLK_O,
    K_P = SDLK_P,
    K_Q = SDLK_Q,
    K_R = SDLK_R,
    K_S = SDLK_S,
    K_T = SDLK_T,
    K_U = SDLK_U,
    K_V = SDLK_V,
    K_W = SDLK_W,
    K_X = SDLK_X,
    K_Y = SDLK_Y,
    K_Z = SDLK_Z,
    K_PAGEUP = SDLK_PAGEUP,
    K_PAGEDOWN = SDLK_PAGEDOWN,
};

enum MouseButton
{
    BUTTON_LEFT = SDL_BUTTON_LEFT,
    BUTTON_MIDDLE = SDL_BUTTON_MIDDLE,
    BUTTON_RIGHT = SDL_BUTTON_RIGHT
};

enum BP_GameControllerButton
{
    GAMEPAD_BUTTON_INVALID = SDL_GAMEPAD_BUTTON_INVALID,
    GAMEPAD_BUTTON_SOUTH = SDL_GAMEPAD_BUTTON_SOUTH,
    GAMEPAD_BUTTON_EAST = SDL_GAMEPAD_BUTTON_EAST,
    GAMEPAD_BUTTON_WEST = SDL_GAMEPAD_BUTTON_WEST,
    GAMEPAD_BUTTON_NORTH = SDL_GAMEPAD_BUTTON_NORTH,
    GAMEPAD_BUTTON_BACK = SDL_GAMEPAD_BUTTON_BACK,
    GAMEPAD_BUTTON_GUIDE = SDL_GAMEPAD_BUTTON_GUIDE,
    GAMEPAD_BUTTON_START = SDL_GAMEPAD_BUTTON_START,
    GAMEPAD_BUTTON_LEFT_STICK = SDL_GAMEPAD_BUTTON_LEFT_STICK,
    GAMEPAD_BUTTON_RIGHT_STICK = SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    GAMEPAD_BUTTON_LEFT_SHOULDER = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
    GAMEPAD_BUTTON_RIGHT_SHOULDER = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    GAMEPAD_BUTTON_DPAD_UP = SDL_GAMEPAD_BUTTON_DPAD_UP,
    GAMEPAD_BUTTON_DPAD_DOWN = SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    GAMEPAD_BUTTON_DPAD_LEFT = SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    GAMEPAD_BUTTON_DPAD_RIGHT = SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
    GAMEPAD_BUTTON_MISC1 = SDL_GAMEPAD_BUTTON_MISC1,
    GAMEPAD_BUTTON_RIGHT_PADDLE1 = SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1,
    GAMEPAD_BUTTON_LEFT_PADDLE1 = SDL_GAMEPAD_BUTTON_LEFT_PADDLE1,
    GAMEPAD_BUTTON_RIGHT_PADDLE2 = SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,
    GAMEPAD_BUTTON_LEFT_PADDLE2 = SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,
    GAMEPAD_BUTTON_TOUCHPAD = SDL_GAMEPAD_BUTTON_TOUCHPAD,
    GAMEPAD_BUTTON_COUNT = SDL_GAMEPAD_BUTTON_COUNT,
};

enum GameControllerAxis
{
    GAMEPAD_AXIS_INVALID = SDL_GAMEPAD_AXIS_INVALID,
    GAMEPAD_AXIS_LEFTX = SDL_GAMEPAD_AXIS_LEFTX,
    GAMEPAD_AXIS_LEFTY = SDL_GAMEPAD_AXIS_LEFTY,
    GAMEPAD_AXIS_RIGHTX = SDL_GAMEPAD_AXIS_RIGHTX,
    GAMEPAD_AXIS_RIGHTY = SDL_GAMEPAD_AXIS_RIGHTY,
    GAMEPAD_AXIS_LEFT_TRIGGER = SDL_GAMEPAD_AXIS_LEFT_TRIGGER,
    GAMEPAD_AXIS_RIGHT_TRIGGER = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
    GAMEPAD_AXIS_COUNT = SDL_GAMEPAD_AXIS_COUNT,
};

enum TextureAccess
{
    TEXTUREACCESS_STATIC = SDL_TEXTUREACCESS_STATIC,       /**< Changes rarely, not lockable */
    TEXTUREACCESS_STREAMING = SDL_TEXTUREACCESS_STREAMING, /**< Changes frequently, lockable */
    TEXTUREACCESS_TARGET = SDL_TEXTUREACCESS_TARGET        /**< Texture can be used as a render target */
};

enum BlendMode
{
    BLENDMODE_NONE = SDL_BLENDMODE_NONE,
    BLENDMODE_BLEND = SDL_BLENDMODE_BLEND,
    BLENDMODE_BLEND_PREMULTIPLIED = SDL_BLENDMODE_BLEND_PREMULTIPLIED,
    BLENDMODE_ADD = SDL_BLENDMODE_ADD,
    BLENDMODE_ADD_PREMULTIPLIED = SDL_BLENDMODE_ADD_PREMULTIPLIED,
    BLENDMODE_MOD = SDL_BLENDMODE_MOD,
    BLENDMODE_MUL = SDL_BLENDMODE_MUL,
    BLENDMODE_INVALID = SDL_BLENDMODE_INVALID
};


class Engine
{
public:
    static Engine* getInstance()
    {
        static Engine e;
        return &e;
    }

    // Graphics
    int init(void* handle = nullptr, int handle_type = 0, int maximized = 0, const std::string& str = "");

    Window* getWindow() const { return window_; }

    void getWindowSize(int& w, int& h) const { SDL_GetWindowSize(window_, &w, &h); }

    void getWindowMaxSize(int& w, int& h) const { SDL_GetWindowMaximumSize(window_, &w, &h); }

    int getWindowWidth() const;
    int getWindowHeight() const;
    int getMaxTextureSize() const;

    int getUIWidth() const { return ui_w_; }

    int getUIHeight() const { return ui_h_; }

    int getMaxWindowWidth() const { return max_x_ - min_x_; }

    int getMaxWindowHeight() const { return max_y_ - min_y_; }

    void getWindowPosition(int& x, int& y) const { SDL_GetWindowPosition(window_, &x, &y); }

    bool getWindowIsMaximized() const { return SDL_GetWindowFlags(window_) & SDL_WINDOW_MAXIMIZED; }

    void setWindowIsMaximized(bool b) const;
    void setWindowSize(int w, int h);

    void setUISize(int w, int h);

    void getUISize(int& w, int& h) const
    {
        w = ui_w_;
        h = ui_h_;
    }

    void setWindowPosition(int x, int y) const;

    void setWindowTitle(const std::string& str) const { SDL_SetWindowTitle(window_, str.c_str()); }

    Renderer* getRenderer() const { return renderer_; }
    SpriteAtlas& spriteAtlas() { return sprite_atlas_; }

    void createMainTexture(int w, int h);
    void createAssistTexture(const std::string& name, int w, int h);
    Texture* cloneTexture(Texture* source) const;
    void setPresentPosition(Texture* tex);    // Set presentation position for texture
    void commitPresentPosition(Texture* tex, const EngineEvent& event);

    //void getPresentSize(int& w, int& h) { w = rect_.w; h = rect_.h; }
    int getPresentWidth() const { return rect_.w; }

    int getPresentHeight() const { return rect_.h; }

    float getDisplayScale() const
    {
        if (ui_w_ == 0)
        {
            return 1.0f;
        }
        return (std::max)(1.0f, float(rect_.w) / ui_w_);
    }

    void getPresentRect(int& x, int& y, int& w, int& h) const
    {
        x = rect_.x;
        y = rect_.y;
        w = rect_.w;
        h = rect_.h;
    }

    Texture* getMainTexture() const { return tex_; }

    void getAssistTextureSize(const std::string& name, int& w, int& h) { getTextureSize(tex_map_[name], w, h); }

    static void destroyTexture(Texture* t);

    //void showLogo() { renderTexture(logo_, nullptr, nullptr); }

    void renderPresent();

    double presentedTicks() const { return presented_ticks_; }
    double presentedFps() const { return presented_fps_; }

    void renderClear() const { SDL_RenderClear(renderer_); }

    static void setTextureAlphaMod(Texture* t, uint8_t alpha) { SDL_SetTextureAlphaMod(t, alpha); }

    static void getTextureSize(Texture* t, int& w, int& h)
    {
        float wf{ };
        float hf{ };
        if (!t || !SDL_GetTextureSize(t, &wf, &hf))
        {
            w = 0;
            h = 0;
            return;
        }
        w = static_cast<int>(wf);
        h = static_cast<int>(hf);
    }

    void setRenderTarget(Texture* t) const { SDL_SetRenderTarget(renderer_, t); }

    Texture* getRenderTarget() const { return SDL_GetRenderTarget(renderer_); }

    void resetRenderTarget() const { setRenderTarget(nullptr); }

    static void createWindow() { }

    static void createRenderer() { }

    void renderTexture(Texture* t = nullptr, double angle = 0);
    void renderTexture(Texture* t, int x, int y, int w = 0, int h = 0, double angle = 0, int inPresent = 0);
    void renderTexture(Texture* t, Rect* rect0, Rect* rect1, double angle = 0, int inPresent = 0);
    void renderTexture(Texture* t, Rect* rect0, const std::vector<FPoint>& v, const std::vector<FPoint>& v2);
    void renderTextureMesh(Texture* t, std::span<const FPoint> v, std::span<const FPoint> v2,
        std::span<const Color> colors, std::span<const int> indices);
    void renderTextureMesh(Texture* t, std::span<const FPoint> v, std::span<const FPoint> v2,
        Color color, std::span<const int> indices);
    void renderNormalizedTextureMesh(Texture* texture, std::span<const FPoint> positions,
        std::span<const FPoint> uv, std::span<const int> indices);
    void renderTextureLight(Texture* t, Rect* rect0, Rect* rect1, std::span<const Color> colors,
        std::span<const float> brightness_v = { }, double angle = 0);
    void destroy();

    static constexpr bool supportsDesktopFullscreen()
    {
#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
        return false;
#else
        return true;
#endif
    }

    static bool isFullscreenHotkey(const EngineEvent& event)
    {
        return supportsDesktopFullscreen()
            && (event.type == EVENT_KEY_DOWN || event.type == EVENT_KEY_UP)
            && event.key.key == SDLK_F10
            && !(event.key.mod & (SDL_KMOD_SHIFT | SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI));
    }

    bool isFullScreen() const;
    bool setFullscreen(bool enabled);
    void toggleFullscreen();
    Texture* loadImage(const std::string& filename, int as_white = 0, bool trimTransparent = false,
        Rect* alphaBounds = nullptr, Texture** whiteOut = nullptr);
    Texture* loadImageFromMemory(const std::string& content, int as_white = 0, bool trimTransparent = false,
        Rect* alphaBounds = nullptr, Texture** whiteOut = nullptr) const;
    bool setKeepRatio(bool b);
    Texture* transRGBABitmapToTexture(const uint8_t* src, uint32_t color, int w, int h, int stride) const;

    double setRotation(double r);

    void resetWindowPosition();

    void setRatio(double x, double y);

    static void setColor(Texture* tex, Color c);
    void fillColor(Color color, int x, int y, int w, int h, BlendMode blend = BLENDMODE_BLEND) const;
    void drawLine(Color color, FPoint start, FPoint end, BlendMode blend = BLENDMODE_BLEND) const;
    void renderColoredMesh(std::span<const SDL_Vertex> vertices, std::span<const int> indices, BlendMode blend = BLENDMODE_BLEND);
    void renderTexturedGeometry(Texture* texture, std::span<const SDL_Vertex> vertices, std::span<const int> indices);
    void fillRoundedRect(Color color, int x, int y, int w, int h, int radius, BlendMode blend = BLENDMODE_BLEND) const;
    void drawRoundedRect(Color color, int x, int y, int w, int h, int radius, BlendMode blend = BLENDMODE_BLEND) const;
    void drawAnimatedRoundedRect(Color color, int x, int y, int w, int h, int radius, double phase, int dotCount = 2, double dotLength = 0.18, BlendMode blend = BLENDMODE_BLEND) const;

    void setRenderMainTexture() const { setRenderTarget(tex_); }

    void renderMainTextureToWindow();

    static int setTextureBlendMode(Texture* t) { return SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); }

    void resetRenderTimes(int t = 0) { render_times_ = t; }

    int getRenderTimes() const { return render_times_; }

    // Classes other than TextureManager and Font should identify textures by string name to avoid leaks.
    void createRenderedTexture(const std::string& name, int w, int h);
    void destroyTexture(const std::string& name);
    void renderTextureToMain(const std::string& name);

    Texture* getTexture(const std::string& name) { return tex_map_[name]; }

    void setRenderTarget(const std::string& name) { setRenderTarget(tex_map_[name]); }

    // Audio
    void pauseAudio(int pause) const
    {
        if (pause)
        {
            SDL_PauseAudioDevice(audio_device_);
        }
        else
        {
            SDL_ResumeAudioDevice(audio_device_);
        }
    }

    void closeAudio() const { SDL_CloseAudioDevice(audio_device_); }

    static float getMaxVolume() { return 1.0; }

    void mixAudio(uint8_t* dst, const uint8_t* src, uint32_t len, float volume) const;

    void putAudioStreamData(const void* buf, int len) const { SDL_PutAudioStreamData(stream_, buf, len); }

    void clearAudioStream() const { SDL_ClearAudioStream(stream_); }

    void setAudioStreamGain(float g) const { SDL_SetAudioStreamGain(stream_, g); }

    float getAudioStreamGain() const { return SDL_GetAudioStreamGain(stream_); }

    SDL_AudioFormat getAudioFormat() const { return audio_format_; }

    int openAudio(int& freq, int& channels, int& size, int minsize, AudioCallback f);

    void setAudioCallback(AudioCallback cb = nullptr) { audio_callback_ = cb; }

    static void putAudioStreamCallback(void* userdata, SDL_AudioStream* stream, int additional_amount, int total_amount);

    // Events
    static void delay(double t)
    {
#ifdef __EMSCRIPTEN__
        if (t > 0)
        {
            emscripten_sleep((unsigned int)t);
        }
#else
        std::this_thread::sleep_for(std::chrono::nanoseconds(int64_t(t * 1e6)));
#endif
    }

    static double getTicks()
    {
        static auto start = std::chrono::time_point_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()).time_since_epoch().count();
        return 1e-6 * (std::chrono::time_point_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()).time_since_epoch().count() - start);
    }

    uint64_t tic() { return time_ = static_cast<uint64_t>(getTicks()); }

    void toc()
    {
        if (getTicks() != time_)
        {
            std::print("{}\n", getTicks() - time_);
        }
    }


    static int pushEvent(EngineEvent& e) { return SDL_PushEvent(&e); }

    static void flushEvent() { SDL_FlushEvent(0); }

    static void free(void* mem) { SDL_free(mem); }

    static bool checkKeyPress(Keycode key);

    static bool checkMouseButtonPress(int button)
    {
        return (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_MASK(button)) != 0;
    }

    static void addEventWatch(SDL_EventFilter filter, void* userdata)
    {
        SDL_AddEventWatch(filter, userdata);
    }

    bool gameControllerGetButton(int key);
    int16_t gameControllerGetAxis(int axis);
    void gameControllerRumble(int l, int h, uint32_t time) const;

    void setInterValControllerPress(double t) { interval_controller_press_ = t; }

    void checkGameControllers();

    // UI
    Surface* createTextSurface(const std::string& fontname, const std::string& text, int size, Color c);
    int showMessage(const std::string& content) const;
    struct SquareTextureDraw
    {
        Rect rectangle;
        Color color;
    };
    void renderSquareTextures(std::span<const SquareTextureDraw> draws);

    // Window title
    std::string title_;

    int saveScreen(const char* filename) const;
    int saveTexture(Texture* tex, const char* filename) const;

    // Text input
    void startTextInput() { SDL_StartTextInput(window_); }

    void stopTextInput() { SDL_StopTextInput(window_); }

    void setTextInputArea(int x, int y, int w = 0, int h = 0)
    {
        Rect r = { x, y, w, h };
        SDL_SetTextInputArea(window_, &r, 0);
    }

private:
    Engine();
    virtual ~Engine();

    bool inited_ = false;
    Window* window_ = nullptr;
    Renderer* renderer_ = nullptr;
    Texture* tex_ = nullptr;
    //Texture* tex2_ = nullptr;
    //Texture* logo_ = nullptr;
    Rect rect_;
    uint64_t present_geometry_revision_{ };
    PresentGeometrySnapshot committed_present_geometry_{ };
    bool keep_ratio_ = true;

    int ui_w_ = 1280, ui_h_ = 720;
    int win_w_, win_h_, min_x_, min_y_, max_x_, max_y_;
    double rotation_ = 0;
    double ratio_x_ = 1, ratio_y_ = 1;

    int render_times_ = 0;
    mutable std::vector<SDL_Vertex> texture_mesh_vertices_;
    std::vector<FPoint> texture_mesh_uv_;
    mutable std::vector<int> square_mesh_indices_;
    mutable std::vector<FRect> rounded_rect_fills_;
    mutable std::vector<FPoint> rounded_rect_points_;
    double presented_ticks_{ };
    double fps_sample_start_{ };
    double presented_fps_{ };
    int fps_sample_frames_{ };

    int window_mode_ = 0;    // 0: window/renderer created internally; 1: provided externally
    bool renderer_self_ = false;
    bool software_renderer_{};

    std::unordered_map<std::string, Texture*> tex_map_;
    std::map<std::pair<std::string, int>, TTF_Font*> font_cache_;
    SpriteAtlas sprite_atlas_;

    static std::unordered_map<Texture*, Color> color_cache_;


    std::optional<PresentLayoutInput> makePresentLayoutInput(Texture* tex) const;
    void commitCurrentPresentPosition(Texture* tex);
    void commitPresentLayout(PresentLayoutInput input);
    void ensureQuadIndices(std::size_t quads) const;

    Texture* createTexture(PixelFormat pix_fmt, TextureAccess a, int w, int h) const;
    Texture* createYUVTexture(int w, int h) const;
    static void updateYUVTexture(Texture* t, uint8_t* data0, int size0, uint8_t* data1, int size1, uint8_t* data2, int size2);
    Texture* createTexture(int w, int h);
    Texture* createRenderedTexture(int w, int h) const;
    static void updateTexture(Texture* t, uint8_t* buffer, int pitch);
    static int lockTexture(Texture* t, Rect* r, void** pixel, int* pitch);
    static void unlockTexture(Texture* t);

    SDL_AudioDeviceID audio_device_;
    AudioCallback audio_callback_ = nullptr;
    SDL_AudioFormat audio_format_ = SDL_AUDIO_F32LE;
    AudioSpec audio_spec_;
    SDL_AudioStream* stream_ = nullptr;

    uint64_t time_;

    std::vector<Gamepad*> game_controllers_;
    std::vector<int> nintendo_switch_;
    Gamepad* cur_game_controller_ = nullptr;
    double prev_controller_press_ = 0;
    double interval_controller_press_ = 0;

    Texture* square_ = nullptr;

    Texture* createRectTexture(int w, int h, int style) const;
};

struct Prop
{
    SDL_PropertiesID id_;

    Prop() { id_ = SDL_CreateProperties(); }

    ~Prop() { SDL_DestroyProperties(id_); }

    SDL_PropertiesID id() { return id_; }

    bool set(const char* name, void* value) { return SDL_SetPointerProperty(id_, name, value); }

    bool set(const char* name, const char* value) { return SDL_SetStringProperty(id_, name, value); }

    bool set(const char* name, int64_t value) { return SDL_SetNumberProperty(id_, name, value); }

    bool set(const char* name, int value) { return SDL_SetNumberProperty(id_, name, value); }

    bool set(const char* name, float value) { return SDL_SetFloatProperty(id_, name, value); }

    bool set(const char* name, bool value) { return SDL_SetBooleanProperty(id_, name, value); }
};

struct DisableStream
{
    DisableStream(FILE* f)
    {
        f_ = f;
        setvbuf(f, buf_, _IOFBF, BUFSIZ);
    }

    ~DisableStream()
    {
        memset(buf_, 0, BUFSIZ);
        setvbuf(f_, nullptr, _IONBF, 0);
    }

    void clear() { memset(buf_, 0, BUFSIZ); }

private:
    char buf_[BUFSIZ] = { 0 };
    FILE* f_;
};

#endif // KYS_SRC_ENGINE_H
