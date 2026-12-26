package de.cvxenhanced.recvx;

import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.database.Cursor;
import android.provider.OpenableColumns;
import android.os.Bundle;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.net.Uri;
import android.view.DisplayCutout;
import android.view.View;
import android.view.WindowInsets;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

/** The game's activity (docs/ANDROID.md): SDL's, with SDL3 linked into libmain.so, and the disc images the file picker
 *  gives kept readable across starts (recvx.ini remembers their content:// URIs; pc/src/host/android.c reads them). */
public class RecvxActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    /** SDL's surface without its accelerometer: SDL listens to it all the time the app is in front, 50 events a second
     *  through the system, this process and Java, for a device orientation the game never asks for. */
    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override
            protected void enableSensor(int type, boolean enabled) { }

            /** The unsafe edges are the camera's cut-out alone (touch.c, upright): SDL adds the strips of the system's
             *  gestures, which are there with the bars hidden too and would only make the picture smaller. */
            @Override
            public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                WindowInsets r = super.onApplyWindowInsets(v, insets);
                DisplayCutout c = insets.getDisplayCutout();
                if (c == null) onNativeInsetsChanged(0, 0, 0, 0);
                else onNativeInsetsChanged(c.getSafeInsetLeft(), c.getSafeInsetRight(), c.getSafeInsetTop(), c.getSafeInsetBottom());
                return r;
            }
        };
    }

    /** SDL forgets the insets when it makes the window fullscreen (Android 11 to 14): asked for once more. */
    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus && mSurface != null) mSurface.requestApplyInsets();
    }

    /** Test aid, debug builds only: environment variables for the game from the start intent, as on the desktop
     *  (adb shell am start -n de.cvxenhanced.recvx/.RecvxActivity --es recvx_env "RECVX_PERF_LOG=5;RECVX_UPDATE_FAKE=v9.0.0"). */
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        // Opened by RecompLauncher (its extra RECOMPLAUNCHER "1"): it installs the updates, so no update check (update.c)
        if (!mBrokenLibraries && getIntent() != null && "1".equals(getIntent().getStringExtra("RECOMPLAUNCHER"))) nativeSetenv("RECOMPLAUNCHER", "1");
        String env = getIntent() != null ? getIntent().getStringExtra("recvx_env") : null;
        if (env == null || mBrokenLibraries || (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0) return;
        for (String kv : env.split(";")) {
            int i = kv.indexOf('=');
            if (i > 0) nativeSetenv(kv.substring(0, i), kv.substring(i + 1));
        }
    }

    /** The same for the command line (--es recvx_args "--save-dir /sdcard/Android/data/de.cvxenhanced.recvx/files/test --coop-host 7140"),
     *  separated by spaces: a test in a save folder of its own leaves the player's alone. */
    @Override
    protected String[] getArguments() {
        String args = getIntent() != null ? getIntent().getStringExtra("recvx_args") : null;
        if (args == null || args.isEmpty() || (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) == 0) return super.getArguments();
        return args.split(" ");
    }

    /** Audio focus while in front (SDL does not ask for it): other apps' music pauses as with other games; in the background
     *  the game pauses with its sound (android.c). Short sounds of others (navigation, notifications) are ducked by the system. */
    private AudioFocusRequest focus;

    @Override
    protected void onResume() {
        super.onResume();
        if (focus == null)
            focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN).setAudioAttributes(new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_GAME).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build()).build();
        AudioManager am = getSystemService(AudioManager.class);
        if (am != null) am.requestAudioFocus(focus);
    }

    @Override
    protected void onPause() {
        AudioManager am = getSystemService(AudioManager.class);
        if (am != null && focus != null) am.abandonAudioFocusRequest(focus);
        super.onPause();
    }

    /** The app's end: SDL_main returned (title EXIT: host.c quit, after the game's own exit handlers) or the system ends the
     *  activity. The process ends with it (SIGKILL: no exit() under Android's graphics threads, which aborted in hwui), so the
     *  next start is a fresh one (SDL_main cannot run twice in one process). */
    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (isFinishing() && (mSDLThread == null || !mSDLThread.isAlive())) android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (resultCode == RESULT_OK && data != null) {
            keep(data.getData());
            ClipData clips = data.getClipData();
            for (int i = 0; clips != null && i < clips.getItemCount(); i++) keep(clips.getItemAt(i).getUri());
        }
        super.onActivityResult(requestCode, resultCode, data);   // (SDL's file dialog: the URIs to SDL_main)
    }

    /** A disc image's grant is kept; a ZIP's (Import BioRand Pack, read once) only for this run: the system caps the kept
     *  grants and drops the oldest first, which would be the disc's. */
    private void keep(Uri uri) {
        if (uri == null) return;
        try {
            if (isZip(uri)) getContentResolver().releasePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);   // (one an older version kept)
            else getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // (a provider without persistable grants, or a ZIP's that was never kept: readable for this run only)
        }
    }

    private boolean isZip(Uri uri) {
        String type = getContentResolver().getType(uri), name = null;
        if (type != null && type.contains("zip")) return true;
        try (Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) name = c.getString(0);
        } catch (Exception e) {
            // (no name: kept as a disc)
        }
        return name != null && name.toLowerCase(java.util.Locale.ROOT).endsWith(".zip");
    }
}
