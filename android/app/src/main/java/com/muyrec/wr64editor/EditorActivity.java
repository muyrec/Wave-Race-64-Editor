// Wave Race 64 Map Editor - Android activity.
// Copyright (c) 2026 Muyrec. MIT License.
package com.muyrec.wr64editor;

import android.app.Activity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.widget.Toast;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import org.libsdl.app.SDLActivity;

public class EditorActivity extends SDLActivity {
    private static final int REQ_OPEN = 4101;
    private static final int REQ_SAVE = 4102;
    private static byte[] pendingSave;
    private static EditorActivity self;

    public static native void nativeOnRomPicked(byte[] data, String name);
    public static native void nativeOnSaved(boolean ok, String message);

    @Override
    protected String[] getLibraries() { return new String[] { "SDL2", "main" }; }

    @Override
    protected void onCreate(android.os.Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        self = this;
    }

    // Called from native code.
    public static void openRomPicker() {
        final EditorActivity a = self;
        if (a == null) return;
        a.runOnUiThread(new Runnable() { public void run() {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("*/*");
            try { a.startActivityForResult(i, REQ_OPEN); }
            catch (Exception e) { Toast.makeText(a, "No file picker available", Toast.LENGTH_LONG).show(); }
        }});
    }

    // Called from native code.
    public static void saveRomFile(byte[] data, final String name) {
        final EditorActivity a = self;
        if (a == null) return;
        pendingSave = data;
        a.runOnUiThread(new Runnable() { public void run() {
            Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType("application/octet-stream");
            i.putExtra(Intent.EXTRA_TITLE, name);
            try { a.startActivityForResult(i, REQ_SAVE); }
            catch (Exception e) { nativeOnSaved(false, "No file picker available"); }
        }});
    }

    private String displayName(Uri uri) {
        String name = "ROM";
        try (Cursor c = getContentResolver().query(uri, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) name = c.getString(idx);
            }
        } catch (Exception e) { }
        return name;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_OPEN) {
            if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null) return;
            final Uri uri = data.getData();
            final String name = displayName(uri);
            new Thread(new Runnable() { public void run() {
                try (InputStream in = getContentResolver().openInputStream(uri)) {
                    ByteArrayOutputStream bo = new ByteArrayOutputStream(16 << 20);
                    byte[] buf = new byte[1 << 16]; int n;
                    while ((n = in.read(buf)) > 0) bo.write(buf, 0, n);
                    nativeOnRomPicked(bo.toByteArray(), name);
                } catch (final Exception e) {
                    runOnUiThread(new Runnable() { public void run() { Toast.makeText(EditorActivity.this, "Could not read the file: " + e.getMessage(), Toast.LENGTH_LONG).show(); }});
                }
            }}).start();
        } else if (requestCode == REQ_SAVE) {
            final byte[] bytes = pendingSave; pendingSave = null;
            if (resultCode != Activity.RESULT_OK || data == null || data.getData() == null || bytes == null) { nativeOnSaved(false, "Save cancelled"); return; }
            final Uri uri = data.getData();
            final String name = displayName(uri);
            new Thread(new Runnable() { public void run() {
                try (OutputStream out = getContentResolver().openOutputStream(uri, "wt")) {
                    out.write(bytes); out.flush();
                    nativeOnSaved(true, "Saved " + name);
                } catch (Exception e) {
                    nativeOnSaved(false, "Could not save: " + e.getMessage());
                }
            }}).start();
        }
    }
}
