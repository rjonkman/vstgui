// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

package com.steinberg.vstguihello;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Bundle;
import android.util.DisplayMetrics;
import android.view.View;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

/**
 * Hello World for the VSTGUI Android port.
 *
 * The native side (libvstguihello.so) renders a small VSTGUI scene through the
 * Cairo backend into an offscreen bitmap and returns it as a PNG, which is
 * decoded and shown here. This exercises the whole Android platform layer:
 * AndroidFactory, Cairo::Context/Bitmap, FreeType text and gradients.
 */
public class MainActivity extends Activity
{
    static
    {
        System.loadLibrary ("vstguihello");
    }

    private native void nativeInit (String resourcePath);
    private native byte[] nativeRenderHello (int width, int height, float scaleFactor);

    private ImageView mPreview;
    private TextView mInfo;

    @Override
    protected void onCreate (Bundle savedInstanceState)
    {
        super.onCreate (savedInstanceState);
        setContentView (R.layout.activity_main);

        mPreview = findViewById (R.id.preview);
        mInfo = findViewById (R.id.info);

        // The VSTGUI Android factory resolves fonts from <resourcePath>/Fonts/<Family>.ttf.
        // Unpack the bundled font once, then point the factory at our files dir.
        try
        {
            File fontsDir = new File (getFilesDir (), "Fonts");
            if (!fontsDir.exists ())
                fontsDir.mkdirs ();
            File font = new File (fontsDir, "DejaVuSans.ttf");
            if (!font.exists ())
            {
                try (InputStream in = getAssets ().open ("Fonts/DejaVuSans.ttf");
                     FileOutputStream out = new FileOutputStream (font))
                {
                    byte[] buffer = new byte[8192];
                    int n;
                    while ((n = in.read (buffer)) > 0)
                        out.write (buffer, 0, n);
                }
            }
            nativeInit (getFilesDir ().getAbsolutePath ());
        }
        catch (Exception e)
        {
            Toast.makeText (this, "Init failed: " + e, Toast.LENGTH_LONG).show ();
        }

        Button renderButton = findViewById (R.id.render);
        renderButton.setOnClickListener (v -> render ());
        render ();
    }

    private void render ()
    {
        DisplayMetrics metrics = getResources ().getDisplayMetrics ();
        // Render at the screen's logical size with the device density as scale factor.
        int width = metrics.widthPixels;
        int height = Math.min (metrics.heightPixels, (int)(width * 0.75f));
        byte[] png = nativeRenderHello (width, height, metrics.density);
        if (png == null)
        {
            mInfo.setText ("Render failed - check logcat");
            return;
        }
        Bitmap bitmap = BitmapFactory.decodeByteArray (png, 0, png.length);
        mPreview.setImageBitmap (bitmap);
        mInfo.setText (String.format ("VSTGUI/Cairo render: %dx%d @ %.2fx  (%d KB PNG)",
                width, height, metrics.density, png.length / 1024));
    }
}