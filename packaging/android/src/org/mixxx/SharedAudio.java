package org.mixxx;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.provider.OpenableColumns;
import android.util.Log;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;

/**
 * A song sent by another app ("Share" or "Open with"): copied to
 * Music/UborosDJ/Requests, from where the native code adds it to the library
 * and to the playlist "Requests" (QmlLibraryProxy).
 */
public class SharedAudio {
    private static final String TAG = "MixxxSharedAudio";
    // Keep some room on the internal storage
    private static final long kReservedBytes = 300L * 1024 * 1024;
    // The name of a file has at most 255 bytes, a character up to 4
    private static final int kMaxNameLength = 55;

    /** Whether the intent brings a file. */
    public static boolean hasAudio(Intent intent) {
        return audioUri(intent) != null;
    }

    /**
     * Copies the file, on the calling thread. Returns the path of the copy, or
     * an empty string when it failed or the file is not audio.
     */
    public static synchronized String copy(Context context, Intent intent) {
        File partial = null;
        try {
            Uri uri = audioUri(intent);
            // Only what the sender can read by itself: an address of our own
            // provider, or a file path, could name a private file of this app
            if (uri == null || !ContentResolver.SCHEME_CONTENT.equals(uri.getScheme())
                    || uri.getAuthority() == null
                    || uri.getAuthority().contains(context.getPackageName())) {
                Log.w(TAG, "Not a file of another app");
                return "";
            }
            ContentResolver resolver = context.getContentResolver();
            String name = fileName(resolver, uri);
            if (name == null) {
                Log.w(TAG, "Not an audio file");
                return "";
            }
            File dir = new File(Environment.getExternalStoragePublicDirectory(
                                        Environment.DIRECTORY_MUSIC),
                    "UborosDJ/Requests");
            if (!dir.isDirectory() && !dir.mkdirs()) {
                throw new IOException("Cannot create " + dir);
            }
            // Hidden from the scan of the library; it keeps its extension because
            // without the all files access Android only accepts audio files here
            partial = new File(dir, ".part-" + name);
            try (InputStream in = resolver.openInputStream(uri);
                    FileOutputStream out = new FileOutputStream(partial)) {
                if (in == null) {
                    throw new IOException("Cannot open the file");
                }
                byte[] buffer = new byte[256 * 1024];
                int count;
                while ((count = in.read(buffer)) > 0) {
                    if (dir.getUsableSpace() < kReservedBytes) {
                        throw new IOException("Not enough space");
                    }
                    out.write(buffer, 0, count);
                }
            }
            if (partial.length() == 0) {
                throw new IOException("Empty file");
            }
            int dot = name.lastIndexOf('.');
            File destination = new File(dir, name);
            for (int n = 2; destination.exists(); n++) {
                if (destination.length() == partial.length()) {
                    // The same song sent again
                    partial.delete();
                    return destination.getPath();
                }
                destination = new File(dir,
                        name.substring(0, dot) + " (" + n + ")" + name.substring(dot));
            }
            if (!partial.renameTo(destination)) {
                throw new IOException("Cannot rename " + partial);
            }
            return destination.getPath();
        } catch (Exception e) {
            Log.w(TAG, "Cannot copy the shared file", e);
            if (partial != null) {
                partial.delete();
            }
            return "";
        }
    }

    private static Uri audioUri(Intent intent) {
        // Started again from the recent apps: Android repeats the old intent
        if (intent == null
                || (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) {
            return null;
        }
        if (Intent.ACTION_VIEW.equals(intent.getAction())) {
            return intent.getData();
        }
        if (Intent.ACTION_SEND.equals(intent.getAction())) {
            return intent.getParcelableExtra(Intent.EXTRA_STREAM, Uri.class);
        }
        return null;
    }

    /** A safe file name with the extension of a format the app plays, or null. */
    private static String fileName(ContentResolver resolver, Uri uri) {
        String name = displayName(resolver, uri)
                              .replaceAll("[\\\\/:*?\"<>|\\p{Cntrl}]", "_")
                              .replaceAll("^[. ]+", "")
                              .trim();
        String extension;
        if (UsbImporter.isAudioFile(name)) {
            int dot = name.lastIndexOf('.');
            extension = name.substring(dot + 1);
            name = name.substring(0, dot);
        } else {
            // Some apps only give a title: the extension comes from the type
            extension = MimeTypeMap.getSingleton().getExtensionFromMimeType(
                    resolver.getType(uri));
            if (extension == null || !UsbImporter.isAudioFile("x." + extension)) {
                return null;
            }
        }
        if (name.codePointCount(0, name.length()) > kMaxNameLength) {
            name = name.substring(0, name.offsetByCodePoints(0, kMaxNameLength)).trim();
        }
        return (name.isEmpty() ? "Request" : name) + "." + extension;
    }

    private static String displayName(ContentResolver resolver, Uri uri) {
        try (Cursor cursor = resolver.query(
                     uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int column = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (column >= 0 && !cursor.isNull(column)) {
                    return cursor.getString(column);
                }
            }
        } catch (Exception e) {
            // Not every app answers: the address has a name too
        }
        String last = uri.getLastPathSegment();
        return last == null ? "" : last;
    }
}
