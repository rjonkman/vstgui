package com.audiofront.edrumin;

import android.os.Bundle;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;

/**
 * SDL3 harness hosting the real eDRUMin editor UI on Android (Phase A).
 *
 * The native side (libedrumin_main.so, see app/src/main/cpp/edrumin_main.cpp)
 * hosts the shared eDRUMin editor (the "AF" UI) through the VSTGUI Android
 * platform layer: it creates an SDL window, renders the editor's CFrame
 * through the Cairo backend into a persistent image surface and presents
 * dirty-rect updates via a streaming GLES texture. Touch/keyboard input is
 * injected through AndroidFrame::postTouchEvent/postEvent, and Editor::idle()
 * is pumped once per rendered frame (alongside AndroidTimer::pump()).
 *
 * The activity passes its filesDir as argv[1] (VSTGUI resource path, and -
 * since Phase B - the root for all AF/ED app-data paths: config, presets,
 * logs) and DisplayMetrics.density as argv[2].
 *
 * Fonts: AF requests the "Arial" and "Courier New" families. AndroidFont
 * resolves families by FILE NAME, so metric-compatible substitutes are
 * unpacked to filesDir/Fonts/ (Arial.ttf <- Liberation Sans, Courier New.ttf
 * <- DejaVu Sans Mono); they are also available directly from assets/Fonts/
 * via the AAssetManager fallback in AndroidFactory.
 */
public class EdruminActivity extends SDLActivity
{
    @Override
    protected String[] getLibraries ()
    {
        return new String[] { "SDL3", "edrumin_main" };
    }

    @Override
    protected void onCreate (Bundle savedInstanceState)
    {
        unpackFonts ();
        if (android.os.Build.VERSION.SDK_INT >= 33)
        {
            // Recent Android releases route the back button/gesture through
            // the OnBackInvokedDispatcher and never call the deprecated
            // onBackPressed(). Without a registered callback the back gesture
            // would do nothing, leaving the native shutdown flow
            // (SDL_AppQuit -> edrumin_quit_app: device shutdown, config
            // flush, log close) unreachable.
            getOnBackInvokedDispatcher ().registerOnBackInvokedCallback (
                android.window.OnBackInvokedDispatcher.PRIORITY_DEFAULT,
                () -> {
                    android.util.Log.i ("EdruminActivity", "back invoked - finishing");
                    finish ();
                });
        }
        super.onCreate (savedInstanceState);

        // Phase C: start the android.media.midi bridge (enumerates eDRUMin
        // hardware over USB MIDI and feeds the native MIDI manager through
        // JNI). SDLActivity has loaded libedrumin_main.so by this point, so
        // the bridge's native methods resolve; start() no-ops when the MIDI
        // service is unavailable (e.g. an emulator without MIDI passthrough).
        try
        {
            EdruminMidiBridge.getInstance ().start (this);
        }
        catch (Exception e)
        {
            android.util.Log.e ("EdruminActivity", "MIDI bridge start failed", e);
        }
    }

    /**
     * Back button on API < 33 (and any fallback path): finish the activity
     * explicitly so the native shutdown flow runs.
     */
    @Override
    @SuppressWarnings ("deprecation")
    public void onBackPressed ()
    {
        android.util.Log.i ("EdruminActivity", "back pressed - finishing");
        finish ();
    }

    @Override
    protected String[] getArguments ()
    {
        // argv[1] = VSTGUI resource path, argv[2] = display density (scale factor)
        android.util.DisplayMetrics metrics = getResources ().getDisplayMetrics ();
        return new String[] { getFilesDir ().getAbsolutePath (),
                              String.valueOf (metrics.density) };
    }

    /**
     * Unpack every file in assets/Fonts/ to filesDir/Fonts/ so that
     * AndroidFactory::resolveFontPath() can find the families AF requests.
     */
    private void unpackFonts ()
    {
        try
        {
            File fontsDir = new File (getFilesDir (), "Fonts");
            if (!fontsDir.exists ())
                fontsDir.mkdirs ();
            String[] names = getAssets ().list ("Fonts");
            if (names == null)
                return;
            for (String name : names)
            {
                File font = new File (fontsDir, name);
                if (font.exists ())
                    continue;
                try (InputStream in = getAssets ().open ("Fonts/" + name);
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
            android.util.Log.e ("EdruminActivity", "font unpack failed", e);
        }
    }
}