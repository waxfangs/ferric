/* FERRIC test: just enough of SDL2 for the real app to run on a fake Brick (see test/brick.c) */
#include <stdint.h>
typedef uint8_t Uint8; typedef uint16_t Uint16; typedef uint32_t Uint32; typedef uint64_t Uint64; typedef int64_t Sint64; typedef int16_t Sint16; typedef int32_t Sint32;
typedef Uint32 SDL_AudioDeviceID; typedef Uint16 SDL_AudioFormat;
typedef void (*SDL_AudioCallback)(void*, Uint8*, int);
typedef struct { int freq; SDL_AudioFormat format; Uint8 channels, silence; Uint16 samples, padding; Uint32 size; SDL_AudioCallback callback; void *userdata; } SDL_AudioSpec;
#define AUDIO_F32SYS 0x8120
#define AUDIO_F32 0x8120
#define SDL_AUDIO_ALLOW_FREQUENCY_CHANGE 1
#define SDL_AUDIO_ALLOW_SAMPLES_CHANGE 8
#define SDL_AUDIO_ALLOW_ANY_CHANGE 15
typedef struct SDL_Window SDL_Window; typedef struct SDL_Renderer SDL_Renderer; typedef struct SDL_Texture SDL_Texture;
typedef struct _SDL_GameController SDL_GameController; typedef struct _SDL_Joystick SDL_Joystick;
typedef struct { int x, y, w, h; } SDL_Rect;

typedef union { Uint32 type; struct { Uint32 type, ts; Sint32 which; Uint8 button, state; } cbutton; struct { Uint32 type, ts; Sint32 which; Uint8 axis; Sint16 value; } caxis;
 struct { Uint32 type, ts; Sint32 which; Uint8 button, state; } jbutton; struct { Uint32 type, ts; Sint32 which; Uint8 hat, value; } jhat; struct { Uint32 type, ts; Sint32 which; Uint8 axis; Sint16 value; } jaxis;
 struct { Uint32 type, ts; Sint32 which; } jdevice; struct { Uint32 type, ts; Uint32 which; Uint8 iscapture; } adevice; Uint8 pad[56]; } SDL_Event;
enum { SDL_QUIT=0x100, SDL_JOYAXISMOTION=0x600, SDL_JOYHATMOTION=0x602, SDL_JOYBUTTONDOWN, SDL_JOYBUTTONUP, SDL_JOYDEVICEADDED, SDL_CONTROLLERAXISMOTION=0x650, SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONUP, SDL_AUDIODEVICEADDED=0x1100, SDL_AUDIODEVICEREMOVED };
enum { SDL_CONTROLLER_BUTTON_A, SDL_CONTROLLER_BUTTON_B, SDL_CONTROLLER_BUTTON_X, SDL_CONTROLLER_BUTTON_Y, SDL_CONTROLLER_BUTTON_BACK, SDL_CONTROLLER_BUTTON_GUIDE, SDL_CONTROLLER_BUTTON_START, SDL_CONTROLLER_BUTTON_LEFTSTICK, SDL_CONTROLLER_BUTTON_RIGHTSTICK, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, SDL_CONTROLLER_BUTTON_DPAD_UP, SDL_CONTROLLER_BUTTON_DPAD_DOWN, SDL_CONTROLLER_BUTTON_DPAD_LEFT, SDL_CONTROLLER_BUTTON_DPAD_RIGHT };
enum { SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT };
#define SDL_HAT_UP 1
#define SDL_HAT_RIGHT 2
#define SDL_HAT_DOWN 4
#define SDL_HAT_LEFT 8
#define SDL_INIT_AUDIO 0x10
#define SDL_INIT_VIDEO 0x20
#define SDL_INIT_JOYSTICK 0x200
#define SDL_INIT_GAMECONTROLLER 0x2000
#define SDL_DISABLE 0
#define SDL_WINDOWPOS_UNDEFINED 0x1FFF0000
#define SDL_WINDOW_FULLSCREEN_DESKTOP 0x1001
#define SDL_RENDERER_SOFTWARE 1
#define SDL_RENDERER_ACCELERATED 2
#define SDL_RENDERER_PRESENTVSYNC 4
#define SDL_PIXELFORMAT_ARGB8888 0x16362004
#define SDL_TEXTUREACCESS_STREAMING 1
#define SDL_TEXTUREACCESS_TARGET 2
#define SDL_HINT_RENDER_SCALE_QUALITY "SDL_RENDER_SCALE_QUALITY"
#define SDL_zero(x) memset(&(x), 0, sizeof(x))
typedef enum { SDL_ScaleModeNearest, SDL_ScaleModeLinear } SDL_ScaleMode;
int SDL_Init(Uint32); void SDL_Quit(void); const char *SDL_GetError(void); void SDL_Delay(Uint32);
Uint64 SDL_GetPerformanceCounter(void); Uint64 SDL_GetPerformanceFrequency(void);
SDL_Window *SDL_CreateWindow(const char*, int, int, int, int, Uint32); int SDL_ShowCursor(int);
SDL_Renderer *SDL_CreateRenderer(SDL_Window*, int, Uint32); int SDL_SetHint(const char*, const char*);
SDL_Texture *SDL_CreateTexture(SDL_Renderer*, Uint32, int, int, int); int SDL_UpdateTexture(SDL_Texture*, const SDL_Rect*, const void*, int);
int SDL_GetRendererOutputSize(SDL_Renderer*, int*, int*); int SDL_SetRenderDrawColor(SDL_Renderer*, Uint8, Uint8, Uint8, Uint8);
int SDL_RenderClear(SDL_Renderer*); int SDL_RenderCopy(SDL_Renderer*, SDL_Texture*, const SDL_Rect*, const SDL_Rect*); void SDL_RenderPresent(SDL_Renderer*);
int SDL_RenderTargetSupported(SDL_Renderer*); int SDL_SetRenderTarget(SDL_Renderer*, SDL_Texture*); void SDL_DestroyTexture(SDL_Texture*); int SDL_SetTextureScaleMode(SDL_Texture*, SDL_ScaleMode);
int SDL_PollEvent(SDL_Event*); int SDL_NumJoysticks(void); int SDL_IsGameController(int); SDL_GameController *SDL_GameControllerOpen(int); void SDL_GameControllerClose(SDL_GameController*);
SDL_Joystick *SDL_JoystickOpen(int); void SDL_JoystickClose(SDL_Joystick*);
int SDL_GetNumAudioDevices(int); const char *SDL_GetAudioDeviceName(int, int); const char *SDL_GetCurrentAudioDriver(void);
SDL_AudioDeviceID SDL_OpenAudioDevice(const char*, int, const SDL_AudioSpec*, SDL_AudioSpec*, int); void SDL_CloseAudioDevice(SDL_AudioDeviceID);
void SDL_PauseAudioDevice(SDL_AudioDeviceID, int); void SDL_LockAudioDevice(SDL_AudioDeviceID); void SDL_UnlockAudioDevice(SDL_AudioDeviceID);
