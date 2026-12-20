// This file is part of VSTGUI. It is subject to the license terms
// in the LICENSE file found in the top-level directory of this
// distribution and at http://github.com/steinbergmedia/vstgui/LICENSE

package com.steinberg.vstguistandalone;

import android.os.Bundle;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

/**
 * SDL3 standalone harness for the VSTGUI Android port (Phase 2).
 *
 * The native side (libmain.so, see app/src/main/cpp/standalone.cpp) creates an
 * SDL window, renders an animated VSTGUI scene through the Cairo backend into
 * a persistent image surface and presents dirty-rect updates via a streaming
 * GLES texture.
 *
 * This activity unpacks the bundled UI font into filesDir and passes that
 * directory to the native side as the VSTGUI resource path (argv[1]), where
 * AndroidFactory resolves Fonts/DejaVuSans.ttf.
 */
public class StandaloneActivity extends SDLActivity
{
    @Override
    protected void onCreate (Bundle savedInstanceState)
    {
        unpackFonts ();
        super.onCreate (savedInstanceState);
    }

    @Override
    protected String[] getArguments ()
    {
        // argv[1] = VSTGUI resource path, argv[2] = display density (scale factor)
        android.util.DisplayMetrics metrics = getResources ().getDisplayMetrics ();
        return new String[] { getFilesDir ().getAbsolutePath (),
                              String.valueOf (metrics.density) };
    }

    private void unpackFonts ()
    {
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
        }
        catch (Exception e)
        {
            android.util.Log.e ("VSTGUIStandalone", "font unpack failed", e);
        }
    }
}