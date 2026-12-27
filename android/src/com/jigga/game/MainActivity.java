package com.jigga.game;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.widget.Toast;

/** Starts the on-device server, then opens the game where WebXR is available. */
public class MainActivity extends Activity {
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        open();
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        open();
    }

    private void open() {
        startForegroundService(new Intent(this, GameServer.class));
        // The service binds its port on the main thread right after this method.
        getWindow().getDecorView().postDelayed(() -> {
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(GameServer.URL))
                        .setPackage("com.oculus.browser").addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            } catch (ActivityNotFoundException e) {
                Toast.makeText(this, "Jigga needs Meta Quest Browser.", Toast.LENGTH_LONG).show();
            }
            finish();
        }, 400);
    }
}
