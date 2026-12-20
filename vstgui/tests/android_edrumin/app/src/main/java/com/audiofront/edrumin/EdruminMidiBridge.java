package com.audiofront.edrumin;

import android.content.Context;
import android.media.midi.MidiDevice;
import android.media.midi.MidiDeviceInfo;
import android.media.midi.MidiInputPort;
import android.media.midi.MidiManager;
import android.media.midi.MidiOutputPort;
import android.media.midi.MidiReceiver;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.atomic.AtomicLong;

/**
 * Phase C: android.media.midi bridge for the eDRUMin editor.
 *
 * Owns the whole Java side of the USB MIDI transport: enumerates devices
 * (filtered by product name "eDRUMin" - the MIDI API exposes no VID/PID),
 * opens their ports, publishes flat port lists to C++ by stable 64-bit
 * handles, and shuttles MIDI bytes across JNI in both directions.
 *
 * Note the Android API's inverted naming: a MidiInputPort is a device port
 * that RECEIVES from us (app -> device; the C++ "destination"), while a
 * MidiOutputPort SENDS from the device to us (device -> app; the C++
 * "source") and delivers data to a connected MidiReceiver.onSend().
 *
 * Threading: C++ calls arrive on the native manager thread (attached to the
 * JVM), callbacks arrive on the main looper, and MidiOutputPort data arrives
 * on the port's internal reader thread. All bridge state is guarded by the
 * instance monitor; DeviceReceiver.onSend() only copies bytes into the
 * mutex-guarded native queue and never takes the monitor.
 */
public class EdruminMidiBridge
{
    private static final String TAG = "EDRUMIN-MIDI";

    /** Match on the USB product string ("eDRUMin BLACK", "eDRUMin BLUE",
     *  ...) since the Android MIDI API exposes no VID/PID. */
    private static final String PRODUCT_FILTER = "edrumin";

    private static EdruminMidiBridge sInstance;

    private MidiManager midiManager;
    private Handler mainHandler;

    // Opened devices keyed by MidiDeviceInfo.getId().
    private final HashMap<Integer, OpenedDevice> opened = new HashMap<> ();
    // Flat port lists published to C++. "toDevice" ports receive from us
    // (MidiInputPort); "fromDevice" ports feed us (MidiOutputPort).
    private final ArrayList<PortRef> toDevice = new ArrayList<> ();
    private final ArrayList<PortRef> fromDevice = new ArrayList<> ();
    private final AtomicLong nextHandle = new AtomicLong (1);

    /** One open port plus its stable handle; C++ only ever sees the handle. */
    private static final class PortRef
    {
        final long handle;
        final MidiInputPort toDevice;   // one of the two ports is null
        final MidiOutputPort fromDevice;
        final DeviceReceiver receiver;  // connected to fromDevice
        final OpenedDevice owner;

        PortRef (long handle, MidiInputPort to, MidiOutputPort from,
                 DeviceReceiver rcv, OpenedDevice owner)
        {
            this.handle = handle;
            this.toDevice = to;
            this.fromDevice = from;
            this.receiver = rcv;
            this.owner = owner;
        }
    }

    private static final class OpenedDevice
    {
        final int infoId;
        final MidiDevice device;
        final ArrayList<PortRef> ports = new ArrayList<> ();

        OpenedDevice (int infoId, MidiDevice device)
        {
            this.infoId = infoId;
            this.device = device;
        }
    }

    public static synchronized EdruminMidiBridge getInstance ()
    {
        if (sInstance == null)
            sInstance = new EdruminMidiBridge ();
        return sInstance;
    }

    /**
     * Called from EdruminActivity.onCreate (after SDLActivity has loaded
     * libedrumin_main.so, so the native methods below resolve). Safe to call
     * again; later calls are no-ops.
     */
    public synchronized void start (Context context)
    {
        if (midiManager != null)
            return;

        midiManager = (MidiManager) context.getSystemService (Context.MIDI_SERVICE);
        if (midiManager == null)
        {
            Log.e (TAG, "MIDI service unavailable on this device");
            return;
        }

        mainHandler = new Handler (Looper.getMainLooper ());
        midiManager.registerDeviceCallback (deviceCallback, mainHandler);

        nativeInit (this);
        refreshDevices ();
    }

    /**
     * Rescan the MIDI device list: kick async opens for newly seen eDRUMin
     * hardware, close ports belonging to gone devices. Never blocks -
     * openDevice() is asynchronous; when an open completes, the listener
     * registers the ports and calls nativeOnDeviceChanged() so the native
     * manager resyncs and picks them up.
     */
    public synchronized void refreshDevices ()
    {
        if (midiManager == null)
            return;

        MidiDeviceInfo[] infos = midiManager.getDevices ();
        HashSet<Integer> seen = new HashSet<> ();

        for (MidiDeviceInfo info : infos)
        {
            Bundle props = info.getProperties ();
            String product = (props != null)
                ? props.getString (MidiDeviceInfo.PROPERTY_PRODUCT) : null;

            if (product == null
                    || !product.toLowerCase (Locale.ROOT).contains (PRODUCT_FILTER))
                continue;

            seen.add (info.getId ());

            if (opened.containsKey (info.getId ()))
                continue;

            Log.i (TAG, "opening eDRUMin device: " + product + " (id "
                       + info.getId () + ")");
            final MidiDeviceInfo target = info;

            midiManager.openDevice (info,
                new MidiManager.OnDeviceOpenedListener ()
                {
                    @Override
                    public void onDeviceOpened (MidiDevice device)
                    {
                        if (device == null)
                        {
                            Log.w (TAG, "openDevice returned null for " + target);
                            return;
                        }
                        synchronized (EdruminMidiBridge.this)
                        {
                            registerOpenedDevice (target, device);
                        }
                        // Ports are now visible to C++; let it resync.
                        nativeOnDeviceChanged ();
                    }
                },
                mainHandler);
        }

        // Close anything that went away.
        Iterator<Map.Entry<Integer, OpenedDevice>> it =
            opened.entrySet ().iterator ();
        while (it.hasNext ())
        {
            Map.Entry<Integer, OpenedDevice> e = it.next ();
            if (!seen.contains (e.getKey ()))
            {
                Log.i (TAG, "device " + e.getKey () + " gone - closing its ports");
                closeDevice (e.getValue ());
                it.remove ();
            }
        }
    }

    // -----------------------------------------------------------------------
    // Port list accessors - called from C++ (AF_ANDROID_MIDI_Port.h)
    // -----------------------------------------------------------------------

    public synchronized int inCount ()
    {
        return fromDevice.size ();
    }

    public synchronized long inHandle (int index)
    {
        return (index >= 0 && index < fromDevice.size ())
            ? fromDevice.get (index).handle : 0;
    }

    public synchronized int outCount ()
    {
        return toDevice.size ();
    }

    public synchronized long outHandle (int index)
    {
        return (index >= 0 && index < toDevice.size ())
            ? toDevice.get (index).handle : 0;
    }

    /**
     * Writes a complete AF SysEx message (F0...F7 framing included) to the
     * device input port identified by handle. Blocks until written (same
     * semantics as the desktop transports); returns false on failure.
     */
    public synchronized boolean send (long handle, byte[] data)
    {
        for (PortRef p : toDevice)
            if (p.handle == handle && p.toDevice != null)
            {
                try
                {
                    p.toDevice.send (data, 0, data.length);
                    return true;
                }
                catch (Exception e)
                {
                    Log.e (TAG, "send failed on handle " + handle, e);
                    return false;
                }
            }
        Log.w (TAG, "send: unknown output handle " + handle);
        return false;
    }

    /**
     * C++ dropped a port (orphan cull / shutdown). A closed MidiPort cannot
     * be reused, so when the owning device is still connected the whole
     * device is dropped - the next refreshDevices() reopens it fresh.
     */
    public synchronized void closePort (long handle)
    {
        PortRef p = findPort (handle);
        if (p == null)
            return;

        OpenedDevice od = p.owner;
        if (od != null && opened.get (od.infoId) == od)
        {
            opened.remove (od.infoId);
            closeDevice (od);
        }
        else
        {
            closeSinglePort (p);
        }
    }

    // -----------------------------------------------------------------------
    // Internals
    // -----------------------------------------------------------------------

    /** Receives device -> app MIDI on a MidiOutputPort reader thread. */
    private final class DeviceReceiver extends MidiReceiver
    {
        private final long handle;

        DeviceReceiver (long handle)
        {
            this.handle = handle;
        }

        @Override
        public void onSend (byte[] msg, int offset, int count, long timestamp)
        {
            // msg is only valid for the duration of this call, so hand the
            // slice to C++ immediately (it copies into its own queue). No
            // monitor here: nativeOnMidiData just enqueues.
            if (count > 0)
                nativeOnMidiData (handle, msg, offset, count);
        }
    }

    private final MidiManager.DeviceCallback deviceCallback =
        new MidiManager.DeviceCallback ()
        {
            @Override
            public void onDeviceAdded (MidiDeviceInfo info)
            {
                Log.i (TAG, "device added: " + info);
                nativeOnDeviceChanged ();
            }

            @Override
            public void onDeviceRemoved (MidiDeviceInfo info)
            {
                Log.i (TAG, "device removed: " + info);
                synchronized (EdruminMidiBridge.this)
                {
                    OpenedDevice od = opened.remove (info.getId ());
                    if (od != null)
                        closeDevice (od);
                }
                nativeOnDeviceChanged ();
            }
        };

    private void registerOpenedDevice (MidiDeviceInfo info, MidiDevice device)
    {
        OpenedDevice od = new OpenedDevice (info.getId (), device);
        opened.put (od.infoId, od);

        for (MidiDeviceInfo.PortInfo p : info.getPorts ())
        {
            int num = p.getPortNumber ();

            if (p.getType () == MidiDeviceInfo.PortInfo.TYPE_INPUT)
            {
                // Device input port: receives data from us (app -> device).
                MidiInputPort port = device.openInputPort (num);
                if (port == null)
                {
                    Log.w (TAG, "openInputPort(" + num + ") failed");
                    continue;
                }
                long h = nextHandle.getAndIncrement ();
                PortRef ref = new PortRef (h, port, null, null, od);
                toDevice.add (ref);
                od.ports.add (ref);
                Log.i (TAG, "opened device input port " + num
                           + " (send path), handle " + h);
            }
            else if (p.getType () == MidiDeviceInfo.PortInfo.TYPE_OUTPUT)
            {
                // Device output port: sends data to us (device -> app).
                MidiOutputPort port = device.openOutputPort (num);
                if (port == null)
                {
                    Log.w (TAG, "openOutputPort(" + num + ") failed");
                    continue;
                }
                long h = nextHandle.getAndIncrement ();
                DeviceReceiver rcv = new DeviceReceiver (h);
                port.connect (rcv);
                PortRef ref = new PortRef (h, null, port, rcv, od);
                fromDevice.add (ref);
                od.ports.add (ref);
                Log.i (TAG, "opened device output port " + num
                           + " (receive path), handle " + h);
            }
        }
    }

    private PortRef findPort (long handle)
    {
        for (PortRef p : toDevice)
            if (p.handle == handle)
                return p;
        for (PortRef p : fromDevice)
            if (p.handle == handle)
                return p;
        return null;
    }

    private void closeDevice (OpenedDevice od)
    {
        for (PortRef p : od.ports)
            closeSinglePort (p);
        od.ports.clear ();

        try
        {
            od.device.close ();
        }
        catch (Exception e)
        {
            Log.w (TAG, "closing device " + od.infoId + ": " + e);
        }
    }

    private void closeSinglePort (PortRef p)
    {
        if (p.toDevice != null)
        {
            try
            {
                p.toDevice.close ();
            }
            catch (Exception e)
            {
                Log.w (TAG, "closing input port " + p.handle + ": " + e);
            }
            removePort (toDevice, p.handle);
        }

        if (p.fromDevice != null)
        {
            try
            {
                if (p.receiver != null)
                    p.fromDevice.disconnect (p.receiver);
                p.fromDevice.close ();
            }
            catch (Exception e)
            {
                Log.w (TAG, "closing output port " + p.handle + ": " + e);
            }
            removePort (fromDevice, p.handle);
        }
    }

    private static void removePort (ArrayList<PortRef> list, long handle)
    {
        for (int i = 0; i < list.size (); i++)
            if (list.get (i).handle == handle)
            {
                list.remove (i);
                return;
            }
    }

    // -----------------------------------------------------------------------
    // Native methods (implemented in edrumin_app_services.cpp)
    // -----------------------------------------------------------------------

    /** Captures the JVM, the bridge global ref and method IDs on the C++
     *  side, then re-arms the native manager's first sync. */
    private static native void nativeInit (Object bridge);

    /** Queues raw MIDI bytes (from DeviceReceiver.onSend) into C++. */
    private static native void nativeOnMidiData (long handle, byte[] data,
                                                 int offset, int length);

    /** Asks the native manager to resync (hot-plug / open completed). */
    private static native void nativeOnDeviceChanged ();
}