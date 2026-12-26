/*
 * The iPhone's vibration (mobile.h ios_haptic). CoreHaptics stops the engine by itself: in the background, when idle (auto
 * shutdown), at an audio interruption. A player used while its engine does not run throws an NSException instead of
 * returning its error, which ended the game at the first touch after coming back. So the engine is started before anything
 * is done with a player, and the player is dropped when the engine stopped. Everything here runs on the main queue.
 * Tested with a CoreHaptics that throws as the real one: tests/test_ios_haptic.m.
 */
#ifndef HAPTIC_TEST
#import <Foundation/Foundation.h>
#import <CoreHaptics/CoreHaptics.h>
#include "mobile.h"
void host_log(const char* fmt, ...);
#endif

static CHHapticEngine* engine;
static id<CHHapticPatternPlayer> player;   /* the vibration started last; nil: none, or its engine stopped */

int ios_haptic_available(void) { return CHHapticEngine.capabilitiesForHardware.supportsHaptics; }

static void play(float k, int ms)
{
    CHHapticEvent* e;
    CHHapticPattern* p;
    if (mobile_in_background()) { player = nil; return; }   /* (the system ends the vibration) */
    if ((k <= 0 && !player) || !ios_haptic_available()) return;
    if (!engine) {
        /* (from another queue; a vibration begun between the stop and this may lose its early end: it is a second long at most) */
        void (^gone)(void) = ^{ dispatch_async(dispatch_get_main_queue(), ^{ player = nil; }); };
        engine = [[CHHapticEngine alloc] initAndReturnError:nil];
        engine.playsHapticsOnly = YES;   /* (the sound is SDL's) */
        engine.autoShutdownEnabled = YES;
        engine.stoppedHandler = ^(CHHapticEngineStoppedReason why) { gone(); };
        engine.resetHandler = gone;
    }
    if (![engine startAndReturnError:nil]) { player = nil; return; }   /* (nothing to do when it runs) */
    [player stopAtTime:CHHapticTimeImmediate error:nil];
    player = nil;
    if (k <= 0) return;
    e = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                      parameters:@[ [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:k < 1 ? k : 1] ]
                                    relativeTime:0 duration:ms / 1000.0];
    p = [[CHHapticPattern alloc] initWithEvents:@[ e ] parameters:@[] error:nil];
    player = p ? [engine createPlayerWithPattern:p error:nil] : nil;
    if (![player startAtTime:CHHapticTimeImmediate error:nil]) player = nil;
}

void ios_haptic(float k, int ms)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        @try { play(k, ms); }
        @catch (NSException* x) {   /* the engine stopped in between: no vibration is worth the game */
            static int said;
            player = nil;
            if (!said++) host_log("ios: vibration: %s: %s\n", x.name.UTF8String, x.reason.UTF8String);
        }
    });
}
