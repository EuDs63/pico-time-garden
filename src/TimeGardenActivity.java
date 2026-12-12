package com.euds.timegarden;

import android.app.NativeActivity;
import android.content.pm.PackageManager;
import android.view.WindowManager;
import java.util.ArrayList;

public final class TimeGardenActivity extends NativeActivity {
    private static final String HAND = "com.picovr.permission.HAND_TRACKING";
    private static final String SPACE = "com.picovr.permission.SPATIAL_DATA";
    private boolean granted(String permission) {
        return checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED;
    }
    public int permissions() {
        return (granted(HAND) ? 1 : 0) | (granted(SPACE) ? 2 : 0);
    }
    public void askForTracking(final int wanted) {
        runOnUiThread(() -> {
            getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            ArrayList<String> missing = new ArrayList<>();
            if ((wanted & 1) != 0 && !granted(HAND)) missing.add(HAND);
            if ((wanted & 2) != 0 && !granted(SPACE)) missing.add(SPACE);
            if (!missing.isEmpty() && !isFinishing()) requestPermissions(missing.toArray(new String[0]), 71);
        });
    }
}
