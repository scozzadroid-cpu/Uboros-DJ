package org.mixxx;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;

/**
 * Which storage permission model this build runs with.
 *
 * The sideloaded builds declare MANAGE_EXTERNAL_STORAGE (all files access). The Google Play build
 * does not (Play only grants it to file managers, backup apps and the like): it reads the music
 * library with READ_MEDIA_AUDIO and writes only into the public Music, Documents and Download
 * folders. The same native code serves both, so it asks the manifest.
 */
public final class StorageAccess {
    private StorageAccess() {
    }

    public static boolean declaresAllFilesAccess(Context context) {
        try {
            PackageInfo info = context.getPackageManager().getPackageInfo(
                    context.getPackageName(), PackageManager.GET_PERMISSIONS);
            if (info.requestedPermissions != null) {
                for (String permission : info.requestedPermissions) {
                    if ("android.permission.MANAGE_EXTERNAL_STORAGE".equals(permission)) {
                        return true;
                    }
                }
            }
        } catch (Exception e) {
            // Unknown: behave like the more restricted build
        }
        return false;
    }
}
