package de.cvxenhanced.recvx;

import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;

import org.libsdl.app.SDLActivity;

/** The game's activity (docs/ANDROID.md): SDL's, with SDL3 linked into libmain.so, and the disc images the file picker
 *  gives kept readable across starts (recvx.ini remembers their content:// URIs; pc/src/host/android.c reads them). */
public class RecvxActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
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

    private void keep(Uri uri) {
        if (uri == null) return;
        try {
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            // (a provider without persistable grants: readable for this run only)
        }
    }
}
