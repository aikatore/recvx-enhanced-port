/*
 * The iOS/iPadOS app's native side (docs/BUILDING.md "iOS"; what it shares with Android: mobile.c). SDL's UIKit backend gives the
 * window, touches, controllers, the sound and the life cycle; here is what it has not.
 *
 * - Files: the app's Documents folder (the Files app and a computer show it) is the current directory: save/, mods/, disc/,
 *   the logs. Full paths, as on Android: SDL's file functions take a relative one from another folder (its pref path). The
 *   folder's path changes when the app is installed again: mobile_home puts the new one into recvx.ini.
 * - The disc image is copied into disc/ (a file of another app or of iCloud Drive can go away or need the net; on the same
 *   volume iOS clones it: no time, no space). A disc to import from is read where it is.
 */
#import <CoreHaptics/CoreHaptics.h>
#import <OpenGLES/ES3/gl.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "mobile.h"
#include <copyfile.h>
#include <sys/clonefile.h>
#include <sys/stat.h>
#include <unistd.h>

void host_log(const char* fmt, ...);
extern SDL_Window* g_window;

const char* mobile_home(void)
{
    static char d[1024];
    NSString* p = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString* ini = [p stringByAppendingPathComponent:@"save/recvx.ini"], *s, *t;
    if (!p || ![p getFileSystemRepresentation:d maxLength:sizeof(d)] || chdir(d)) { NSLog(@"recvx: cannot use the folder %@", p); return NULL; }
    if ((s = [NSString stringWithContentsOfFile:ini encoding:NSUTF8StringEncoding error:nil])) {
        t = [s stringByReplacingOccurrencesOfString:@"/[^\n]*/Application/[0-9A-F-]{36}/Documents(?=/)" withString:[NSRegularExpression escapedTemplateForString:p]
                                            options:NSRegularExpressionSearch range:NSMakeRange(0, s.length)];
        if (![t isEqual:s]) [t writeToFile:ini atomically:YES encoding:NSUTF8StringEncoding error:nil];
    }
    p = [p stringByAppendingPathComponent:@"mods"];
    setenv("RECVX_MODS", p.fileSystemRepresentation, 0);   /* (before SDL reads the environment; the test aid's stays) */
    return d;
}

/* ---------------------------------------------------------------- the picture */
/* SDL's view takes the screen's scale once, when it is made; an iPhone with two screens changes it while the game runs (and
   SDL already gives the window's size in the new screen's pixels). The layout then makes the view's buffers new */
void ios_frame(void)
{
    UIWindow* w = (__bridge UIWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    UIView* v = w.rootViewController.viewIfLoaded;
    CGFloat k = w.screen.nativeScale;
    if (!v || k <= 0 || v.contentScaleFactor == k) return;
    host_log("ios: the screen's scale is %.3f now (was %.3f)\n", (double)k, (double)v.contentScaleFactor);
    v.contentScaleFactor = k;
    [v setNeedsLayout];
    [v layoutIfNeeded];
}

void ios_gl_finish(void) { if ([EAGLContext currentContext]) glFinish(); }

/* ---------------------------------------------------------------- vibration */
static CHHapticEngine* engine;
int ios_haptic_available(void) { return CHHapticEngine.capabilitiesForHardware.supportsHaptics; }
void ios_haptic(float k, int ms)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        static id<CHHapticPatternPlayer> player;
        CHHapticEvent* e;
        CHHapticPattern* p;
        [player stopAtTime:CHHapticTimeImmediate error:nil];
        player = nil;
        if (k <= 0 || !ios_haptic_available()) return;
        if (!engine) {
            engine = [[CHHapticEngine alloc] initAndReturnError:nil];
            engine.playsHapticsOnly = YES;   /* (the sound is SDL's) */
            engine.autoShutdownEnabled = YES;
        }
        if (![engine startAndReturnError:nil]) return;   /* (it stops by itself, and in the background) */
        e = [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous
                                          parameters:@[ [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:k < 1 ? k : 1] ]
                                        relativeTime:0 duration:ms / 1000.0];
        p = [[CHHapticPattern alloc] initWithEvents:@[ e ] parameters:@[] error:nil];
        player = p ? [engine createPlayerWithPattern:p error:nil] : nil;
        [player startAtTime:CHHapticTimeImmediate error:nil];
    });
}

/* ---------------------------------------------------------------- the document picker */
static UIViewController* top(void)
{
    UIWindow* w = (__bridge UIWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, NULL);
    if (!w)   /* before the game's window (the first start's disc image): one of our own, in SDL's scene */
        for (UIScene* s in UIApplication.sharedApplication.connectedScenes)
            if ([s isKindOfClass:UIWindowScene.class]) {
                static UIWindow* own;
                if (!own) {
                    own = [[UIWindow alloc] initWithWindowScene:(UIWindowScene*)s];
                    own.rootViewController = [UIViewController new];
                }
                own.hidden = NO;
                w = own;
                break;
            }
    UIViewController* c = w.rootViewController;
    while (c.presentedViewController) c = c.presentedViewController;
    return c;
}
static void own_window_away(UIViewController* c) { if (!g_window) c.view.window.hidden = YES; }

/* src -> disc/<its name> in the app's folder; an error's text, nil copied. Not on the main thread */
static NSString* copy_in(NSURL* src, NSString* name)
{
    static const char tmp[] = "disc/import.iso.part";   /* (left behind by an end of the app: chd_iso_sweep) */
    NSString* to = [@"disc" stringByAppendingPathComponent:name];
    NSURL* dir = [NSURL fileURLWithPath:@"disc" isDirectory:YES];
    const char* from = src.fileSystemRepresentation;
    struct stat st;
    if (stat(from, &st)) return @"The file cannot be read.";
    [NSFileManager.defaultManager createDirectoryAtURL:dir withIntermediateDirectories:YES attributes:nil error:nil];
    [dir setResourceValue:@YES forKey:NSURLIsExcludedFromBackupKey error:nil];   /* (gigabytes the player has elsewhere) */
    unlink(tmp);
    if (clonefile(from, tmp, 0)) {
        NSNumber* room = nil;
        [dir getResourceValue:&room forKey:NSURLVolumeAvailableCapacityForImportantUsageKey error:nil];
        if (room && room.longLongValue < st.st_size + (200 << 20))
            return [NSString stringWithFormat:@"Not enough free space: the copy needs %.1f GB, %.1f GB are free.", st.st_size / 1e9, room.longLongValue / 1e9];
        if (copyfile(from, tmp, NULL, COPYFILE_DATA)) { unlink(tmp); return [NSString stringWithFormat:@"The copy failed: %s", strerror(errno)]; }
    }
    if (rename(tmp, to.fileSystemRepresentation)) { unlink(tmp); return @"The copy cannot be renamed."; }
    return nil;
}

int ios_file_copied;
@interface RecvxPicker : NSObject <UIDocumentPickerDelegate>
@property SDL_DialogFileCallback cb;
@property void* ud;
@property BOOL copy;
@property NSString* own;   /* the file chosen lies in the app's folder */
@end
@implementation RecvxPicker
- (void)answer:(NSString*)path   /* nil: none */
{
    ios_file_copied = path && self.copy && ![path isEqual:self.own];
    const char* l[2] = { path ? path.fileSystemRepresentation : NULL, NULL };
    self.cb(self.ud, l, 0);
}
- (void)documentPickerWasCancelled:(UIDocumentPickerViewController*)c { own_window_away(top()); [self answer:nil]; }
- (void)documentPicker:(UIDocumentPickerViewController*)c didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    NSURL* url = urls.firstObject;
    /* a file of the app's own folder: as it is */
    NSString* home = [NSURL fileURLWithPath:NSFileManager.defaultManager.currentDirectoryPath].URLByResolvingSymlinksInPath.path;
    NSString* path = url.URLByResolvingSymlinksInPath.path;
    if ([path hasPrefix:[home stringByAppendingString:@"/"]]) { 
        self.own = path;
        own_window_away(top());
        [self answer:self.own];
        return;
    }
    UIAlertController* a = [UIAlertController alertControllerWithTitle:@"CVX Enhanced Port" message:@"Reading the file..." preferredStyle:UIAlertControllerStyleAlert];
    UIViewController* on = top();
    BOOL copy = self.copy;
    NSTimer* t = [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer* x) {
        struct stat st;
        if (!stat("disc/import.iso.part", &st)) a.message = [NSString stringWithFormat:@"Copying the disc image: %.1f GB", st.st_size / 1e9];
    }];
    [url startAccessingSecurityScopedResource];   /* (in place: until the app ends) */
    [on presentViewController:a animated:NO completion:^{
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            __block NSString* err = nil, *got = nil;
            NSError* e = nil;
            /* coordinated: a file that is only in iCloud Drive (or another provider) is downloaded first */
            [[NSFileCoordinator new] coordinateReadingItemAtURL:url options:NSFileCoordinatorReadingWithoutChanges error:&e byAccessor:^(NSURL* u) {
                if (copy) { err = copy_in(u, url.lastPathComponent); got = [NSString pathWithComponents:@[ home, @"disc", url.lastPathComponent ]]; }
                else got = u.path;
            }];
            if (copy) [url stopAccessingSecurityScopedResource];
            if (!got) err = e.localizedDescription ?: @"The file cannot be read.";
            dispatch_async(dispatch_get_main_queue(), ^{
                [t invalidate];
                [a dismissViewControllerAnimated:NO completion:^{
                    if (!err) { own_window_away(on); [self answer:got]; return; }
                    host_log("ios: %s: %s\n", url.fileSystemRepresentation, err.UTF8String);
                    UIAlertController* b = [UIAlertController alertControllerWithTitle:@"CVX Enhanced Port" message:err preferredStyle:UIAlertControllerStyleAlert];
                    [b addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:^(UIAlertAction* x) { own_window_away(on); [self answer:nil]; }]];
                    [on presentViewController:b animated:NO completion:nil];
                }];
            });
        });
    }];
}
@end

void ios_open_file(SDL_DialogFileCallback cb, void* ud, int copy)
{
    static RecvxPicker* p;   /* (the picker's delegate is weak) */
    /* every file: the types the system has for .iso and .chd are not reliable, and the file is checked after */
    UIDocumentPickerViewController* c = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeData ] asCopy:NO];
    p = [RecvxPicker new];
    p.cb = cb; p.ud = ud; p.copy = copy != 0;
    c.delegate = p;
    c.modalPresentationStyle = UIModalPresentationFullScreen;   /* (nothing to swipe away: it always answers) */
    [top() presentViewController:c animated:YES completion:nil];
}
