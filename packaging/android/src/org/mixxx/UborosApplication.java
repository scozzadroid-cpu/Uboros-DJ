package org.mixxx;

import android.app.Activity;
import android.app.Application;
import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.os.Bundle;
import android.provider.Settings;
import android.util.Log;

import org.qtproject.qt.android.bindings.QtApplication;

/**
 * Qt adds the extra "applicationArguments" of the intent that starts the app to
 * its command line, whoever sent it: another app could choose the folder of the
 * interface (--resource-path) or of the settings (--settings-path). The extra is
 * removed here, before the activity reads it, unless the build is debuggable or
 * it was allowed from a computer (a normal app cannot write this setting):
 *   adb shell settings put global uboros_arguments 1
 *   adb shell settings delete global uboros_arguments
 */
public class UborosApplication extends QtApplication {
    private static final String TAG = "MixxxApplication";
    private static final String EXTRA_ARGUMENTS = "applicationArguments";
    private static final String SETTING_ALLOWED = "uboros_arguments";

    @Override
    public void onCreate() {
        super.onCreate();
        registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
            @Override
            public void onActivityPreCreated(Activity activity, Bundle state) {
                Intent intent = activity.getIntent();
                if (intent != null && intent.hasExtra(EXTRA_ARGUMENTS) && !argumentsAllowed()) {
                    Log.w(TAG, "Command line arguments of the intent ignored");
                    intent.removeExtra(EXTRA_ARGUMENTS);
                }
                // Android closed the app and now rebuilds the activity with the intent of
                // the first time: a song shared back then is not to be added again
                if (state != null && intent != null
                        && (Intent.ACTION_SEND.equals(intent.getAction())
                                || Intent.ACTION_VIEW.equals(intent.getAction()))) {
                    activity.setIntent(new Intent(Intent.ACTION_MAIN));
                }
            }

            @Override
            public void onActivityCreated(Activity activity, Bundle state) {}

            @Override
            public void onActivityStarted(Activity activity) {}

            @Override
            public void onActivityResumed(Activity activity) {}

            @Override
            public void onActivityPaused(Activity activity) {}

            @Override
            public void onActivityStopped(Activity activity) {}

            @Override
            public void onActivitySaveInstanceState(Activity activity, Bundle state) {}

            @Override
            public void onActivityDestroyed(Activity activity) {}
        });
    }

    private boolean argumentsAllowed() {
        return (getApplicationInfo().flags & ApplicationInfo.FLAG_DEBUGGABLE) != 0
                || Settings.Global.getInt(getContentResolver(), SETTING_ALLOWED, 0) == 1;
    }
}
