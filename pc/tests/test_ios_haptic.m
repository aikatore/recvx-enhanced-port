/* The iPhone's vibration (src/host/ios_haptic.m, the real file) with a CoreHaptics made here that throws as the real one does when a
   player is used while its engine does not run: the app comes back from the background, the engine stopped by itself (its
   handler came, not yet, or never), the start fails, an exception where none is expected. macOS only (Objective-C). */
#import <Foundation/Foundation.h>
#include <stdio.h>
static int running, can_start = 1, throws_, background, started, stopped, logs, fails;
static void need_engine(void) { if (!running || throws_) [NSException raise:@"CoreHaptics" format:@"the engine is not running"]; }
typedef long CHHapticEngineStoppedReason;
#define CHHapticTimeImmediate 0
#define CHHapticEventTypeHapticContinuous @"c"
#define CHHapticEventParameterIDHapticIntensity @"i"
@protocol CHHapticPatternPlayer - (BOOL)startAtTime:(double)t error:(NSError**)e; - (BOOL)stopAtTime:(double)t error:(NSError**)e; @end
@interface Player : NSObject <CHHapticPatternPlayer> @end
@implementation Player
- (BOOL)startAtTime:(double)t error:(NSError**)e { need_engine(); started++; return YES; }
- (BOOL)stopAtTime:(double)t error:(NSError**)e { need_engine(); stopped++; return YES; }
@end
@interface CHHapticEventParameter : NSObject - (id)initWithParameterID:(id)i value:(float)v; @end
@implementation CHHapticEventParameter - (id)initWithParameterID:(id)i value:(float)v { return [super init]; } @end
@interface CHHapticEvent : NSObject - (id)initWithEventType:(id)t parameters:(NSArray*)p relativeTime:(double)r duration:(double)d; @end
@implementation CHHapticEvent - (id)initWithEventType:(id)t parameters:(NSArray*)p relativeTime:(double)r duration:(double)d { return [super init]; } @end
@interface CHHapticPattern : NSObject - (id)initWithEvents:(NSArray*)v parameters:(NSArray*)p error:(NSError**)e; @end
@implementation CHHapticPattern - (id)initWithEvents:(NSArray*)v parameters:(NSArray*)p error:(NSError**)e { return [super init]; } @end
@interface Caps : NSObject @property BOOL supportsHaptics; @end
@implementation Caps @end
@interface CHHapticEngine : NSObject
@property BOOL playsHapticsOnly, autoShutdownEnabled;
@property(copy) void (^stoppedHandler)(CHHapticEngineStoppedReason);
@property(copy) void (^resetHandler)(void);
@end
static CHHapticEngine* the;
@implementation CHHapticEngine
+ (Caps*)capabilitiesForHardware { Caps* c = [Caps new]; c.supportsHaptics = YES; return c; }
- (id)initAndReturnError:(NSError**)e { return the = [super init]; }
- (BOOL)startAndReturnError:(NSError**)e { if (can_start) running = 1; return can_start; }
- (id<CHHapticPatternPlayer>)createPlayerWithPattern:(id)p error:(NSError**)e { need_engine(); return [Player new]; }
@end
static int mobile_in_background(void) { return background; }
static void host_log(const char* f, ...) { logs++; }
#define HAPTIC_TEST
#include "../src/host/ios_haptic.m"

static void turn(void) { for (int i = 0; i < 3; i++) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, false); }
static void expect(const char* what, int st, int sp, int lg)
{
    turn();
    if (started != st || stopped != sp || logs != lg) { fails++; printf("FAIL %s: %d started, %d stopped, %d logged (wanted %d, %d, %d)\n", what, started, stopped, logs, st, sp, lg); }
    started = stopped = logs = 0;
}
int main(void)
{
    ios_haptic(0, 0); expect("off before the first", 0, 0, 0);
    ios_haptic(1, 20); expect("a touch", 1, 0, 0);
    ios_haptic(1, 20); expect("the next one", 1, 1, 0);
    running = 0; the.stoppedHandler(1); turn();
    ios_haptic(0, 0); expect("off after the engine stopped", 0, 0, 0);
    if (running) { fails++; printf("FAIL off started the engine\n"); }
    ios_haptic(1, 20); expect("a touch after the engine stopped", 1, 0, 0);
    running = 0; ios_haptic(1, 20); expect("stopped, its handler not here yet", 1, 1, 0);
    running = 0; ios_haptic(0, 0); expect("the same, off", 0, 1, 0);
    ios_haptic(1, 20); turn(); started = 0;
    background = 1; running = 0; ios_haptic(1, 20); ios_haptic(0, 0); expect("in the background", 0, 0, 0);
    if (running) { fails++; printf("FAIL started in the background\n"); }
    background = 0; ios_haptic(1, 20); expect("back", 1, 0, 0);
    running = can_start = 0; ios_haptic(1, 20); ios_haptic(0, 0); expect("the engine does not start", 0, 0, 0);
    can_start = 1; the.resetHandler(); turn(); ios_haptic(1, 20); expect("after a reset", 1, 0, 0);
    throws_ = 1; ios_haptic(1, 20); ios_haptic(1, 20); expect("an exception all the same", 0, 0, 1);
    throws_ = 0; ios_haptic(1, 20); expect("after it", 1, 0, 0);
    printf("%s: %d failures\n", fails ? "FAILED" : "ok", fails);
    return fails != 0;
}
