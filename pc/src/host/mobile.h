/* The Android and iOS apps' native side (RECVX_MOBILE): what both share is mobile.c, what only one has android.c / ios.m
   (docs/ANDROID.md, docs/BUILDING.md "iOS"). */
#ifndef RECVX_MOBILE_H
#define RECVX_MOBILE_H
#ifdef RECVX_MOBILE
#include <SDL3/SDL.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
const char* mobile_home(void);            /* the app's folder made the current directory, NULL none (android.c, ios.m) */
void mobile_init(void);                   /* main(), before SDL_Init: the hints SDL reads at start */
void mobile_start(void);                  /* main(), after SDL_Init */
void mobile_event(const SDL_Event* e);    /* main thread, every event host_pump_events takes; iOS: returns only in the foreground */
void mobile_pause_gate(void);             /* game thread, at each vblank wait (kernel.c): held while the app is in the background */
int  mobile_in_background(void);           /* any thread */
uint32_t mobile_pad_bits(void);           /* game thread (pad.c): the DS2 bits the back button and the corner tap hold */
#ifdef __ANDROID__
void android_big_cores(void), android_big_cores_game(void), android_big_cores_again(void);
void android_context_lost(void);
#endif
#ifdef RECVX_IOS
void ios_frame(void);                     /* main thread, each turn: the picture in the screen's own pixels, also after a change of screens */
void ios_gl_finish(void);                 /* the GPU done with everything sent (nothing may reach it from the background) */
void ios_haptic(float k, int ms);         /* the phone's vibration, 0..1 (0: off); any thread */
int  ios_haptic_available(void);
/* the system's document picker (SDL has no file dialog on iOS), answering as SDL's dialogs do, on the main thread. copy: the
   file goes into the app's folder disc/ and the copy's path is the answer; else it is read where it is, for this run */
extern int ios_file_copied;               /* the last answer is such a copy */
void ios_open_file(SDL_DialogFileCallback cb, void* ud, int copy);
#define SDL_ShowOpenFileDialog(cb, ud, win, filters, n, def, many) ((void)(filters), ios_open_file(cb, ud, 0))
#endif
#ifdef __cplusplus
}
#endif
#endif
#endif
