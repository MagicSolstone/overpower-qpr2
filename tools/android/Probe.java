package org.overpower.memoryprobe;

import android.app.Activity;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.widget.ScrollView;
import android.widget.TextView;

/** One screen: the device and the memory probe's report, to screenshot. */
public class Probe extends Activity {
    static {
        System.loadLibrary("probe");
    }

    private static native String run(String reportPath);

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        String report = run(getCacheDir() + "/report.txt");
        TextView text = new TextView(this);
        text.setTypeface(Typeface.MONOSPACE);
        text.setTextSize(14);
        text.setTextIsSelectable(true);
        text.setPadding(32, 32, 32, 32);
        text.setText(Build.MANUFACTURER + " " + Build.MODEL + ", Android "
                + Build.VERSION.RELEASE + "\n\n" + report);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(text);
        setContentView(scroll);
    }
}
