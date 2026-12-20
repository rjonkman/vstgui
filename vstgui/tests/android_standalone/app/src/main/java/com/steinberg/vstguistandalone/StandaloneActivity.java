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
 * SDL3 standalone harness for the VSTGUI Android port (Phase 2+4).
 *
 * The native side (libmain.so, see app/src/main/cpp/standalone.cpp) creates an
 * SDL window, renders an animated VSTGUI scene through the Cairo backend into
 * a persistent image surface and presents dirty-rect updates via a streaming
 * GLES texture.
 *
 * Phase 4: The native side now obtains the AAssetManager via SDL3's JNI API
 * and sets it on the AndroidFactory. This allows fonts and other resources to
 * be loaded directly from the APK assets/ directory via AAssetManager (no
 * unpacking to internal storage needed).
 *
 * The unpackFonts() method below is retained as a fallback: it unpacks the
 * bundled UI font into filesDir/Fonts/ so that AndroidFactory::resolveFontPath()
 * can find it on the file system. This path is used when the AAssetManager
 * is unavailable for any reason.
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