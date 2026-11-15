package org.qtproject.jniusbserial;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbManager;
import android.util.Log;

import com.hoho.android.usbserial.driver.CdcAcmSerialDriver;
import com.hoho.android.usbserial.driver.Ch34xSerialDriver;
import com.hoho.android.usbserial.driver.CommonUsbSerialPort;
import com.hoho.android.usbserial.driver.Cp21xxSerialDriver;
import com.hoho.android.usbserial.driver.FtdiSerialDriver;
import com.hoho.android.usbserial.driver.ProlificSerialDriver;
import com.hoho.android.usbserial.driver.UsbSerialDriver;
import com.hoho.android.usbserial.driver.UsbSerialPort;
import com.hoho.android.usbserial.driver.UsbSerialProber;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;

public class JniUsbSerial {
    private static final String ACTION_USB_PERMISSION = "com.android.example.USB_PERMISSION";

    private static Activity m_activity = null;
    private static PendingIntent permissionIntent;
    private static UsbManager usbManager;
    private static HashMap<String, UsbSerialPort> m_usbSerialPort;
    private static HashMap<String, SerialInputOutputManager> m_usbIoManager;

    private static native void nativeDeviceException(long classPoint, String messageA);
    private static native void nativeDeviceNewData(long classPoint, byte[] dataA);
    private static final String TAG = SerialInputOutputManager.class.getSimpleName();

    public JniUsbSerial() {
        m_usbIoManager = new HashMap<>();
        m_usbSerialPort = new HashMap<>();
    }

    public void setActivity(Activity activity) {
        m_activity = activity;
        Log.d(TAG, "Activity set: " + (m_activity != null ? m_activity.getPackageName() : "null"));
    }

    private static boolean getCurrentDevices() {
        if (m_activity == null) {
            return false;
        }

        permissionIntent = PendingIntent.getBroadcast(
                m_activity,
                0,
                new Intent(ACTION_USB_PERMISSION),
                PendingIntent.FLAG_IMMUTABLE);

        if (usbManager == null) {
            usbManager = (UsbManager) m_activity.getSystemService(Context.USB_SERVICE);
        }

        return true;
    }

    public static String[] availableDevicesInfo() {
        Log.i(TAG, "availableDevicesInfo start");
        if (!getCurrentDevices()) {
            return null;
        }

        if (usbManager.getDeviceList().size() < 1) {
            return null;
        }

        List<String> portList = new ArrayList<>();
        UsbSerialProber usbDefaultProber = UsbSerialProber.getDefaultProber();

        for (UsbDevice device : usbManager.getDeviceList().values()) {
            UsbSerialDriver driver = usbDefaultProber.probeDevice(device);
            if (driver == null) {
                continue;
            }

            String temp = device.getDeviceName() + ":";

            if (driver instanceof CdcAcmSerialDriver) {
                temp += "Cdc Acm:";
            } else if (driver instanceof Ch34xSerialDriver) {
                temp += "Ch34x:";
            } else if (driver instanceof CommonUsbSerialPort) {
                temp += "CommonUsb:";
            } else if (driver instanceof Cp21xxSerialDriver) {
                temp += "Cp21xx:";
            } else if (driver instanceof FtdiSerialDriver) {
                temp += "Ftdi:";
            } else if (driver instanceof ProlificSerialDriver) {
                temp += "Prolific:";
            } else {
                temp += "Unknown:";
            }

            temp += device.getManufacturerName() + ":";
            temp += Integer.toString(device.getProductId()) + ":";
            temp += Integer.toString(device.getVendorId()) + ":";
            temp += device.getProductName();

            for (int port = 0; port < driver.getPorts().size(); port++) {
                String devInfo = temp + ":" + driver.getPorts().size() + ":" + port + ":";
                portList.add(devInfo);
            }
        }

        String[] list = new String[portList.size()];
        for (int i = 0; i < portList.size(); i++) {
            list[i] = portList.get(i);
        }
        return list;
    }

    public static boolean setParameters(String portNameA, int baudRateA, int dataBitsA, int stopBitsA, int parityA) {
        if (m_usbSerialPort.size() <= 0 || m_usbSerialPort.get(portNameA) == null) {
            return false;
        }

        try {
            m_usbSerialPort.get(portNameA).setParameters(baudRateA, dataBitsA, stopBitsA, parityA);
            return true;
        } catch (IOException eA) {
            return false;
        }
    }

    public static void setPortParameters(String portName, int baudRate, int dataBits, int parity, int stopBits) {
        Log.d(TAG, "setPortParameters called: " + portName +
                " baud=" + baudRate +
                " dataBits=" + dataBits +
                " parity=" + parity +
                " stopBits=" + stopBits);

        setParameters(portName, baudRate, dataBits, stopBits, parity);
    }

    public static void stopIoManager(String portNameA) {
        if (m_usbIoManager.get(portNameA) == null) {
            return;
        }

        m_usbIoManager.get(portNameA).stop();
        m_usbIoManager.remove(portNameA);
    }

    public static void startIoManager(String portNameA, long classPoint) {
        if (m_usbSerialPort.get(portNameA) == null) {
            return;
        }

        SerialInputOutputManager usbIoManager = new SerialInputOutputManager(m_usbSerialPort.get(portNameA), mListener, classPoint);
        m_usbIoManager.put(portNameA, usbIoManager);
        m_usbIoManager.get(portNameA).start();
    }

    public static boolean close(String portNameA) {
        if (m_usbSerialPort.get(portNameA) == null) {
            return false;
        }

        try {
            stopIoManager(portNameA);
            m_usbSerialPort.get(portNameA).close();
            m_usbSerialPort.remove(portNameA);
            return true;
        } catch (IOException eA) {
            return false;
        }
    }

    public static int open(String portNameA, int channel, long classPoint) {
        if (!getCurrentDevices() || usbManager.getDeviceList().size() < 1) {
            return 0;
        }

        if (m_usbSerialPort.get(portNameA) != null) {
            return 0;
        }

        UsbSerialProber usbDefaultProber = UsbSerialProber.getDefaultProber();

        for (UsbDevice deviceL : usbManager.getDeviceList().values()) {
            if (!portNameA.equals(deviceL.getDeviceName())) {
                continue;
            }

            UsbSerialDriver driverL = usbDefaultProber.probeDevice(deviceL);
            if (driverL == null) {
                return 0;
            }

            usbManager.requestPermission(driverL.getDevice(), permissionIntent);
            UsbDeviceConnection connectionL = usbManager.openDevice(driverL.getDevice());
            if (connectionL == null) {
                return 0;
            }

            UsbSerialPort usbSerialPort = driverL.getPorts().get(channel);

            try {
                usbSerialPort.open(connectionL);
                m_usbSerialPort.put(portNameA, usbSerialPort);
                startIoManager(portNameA, classPoint);
                return 1;
            } catch (Exception e) {
                m_usbSerialPort.remove(portNameA);
                stopIoManager(portNameA);
                return 0;
            }
        }
        return 0;
    }

    public static int write(String portNameA, byte[] sourceA, int timeoutMSecA) {
        if (m_usbSerialPort.get(portNameA) == null) {
            return 0;
        }

        try {
            System.out.println("Serial write:" + new String(sourceA, StandardCharsets.UTF_8));
            m_usbSerialPort.get(portNameA).write(sourceA, timeoutMSecA);
        } catch (IOException eA) {
            return 0;
        }

        return 1;
    }

    private static final SerialInputOutputManager.Listener mListener = new SerialInputOutputManager.Listener() {
        @Override
        public void onNewData(byte[] data, long classPoint) {
            nativeDeviceNewData(classPoint, data);
        }

        @Override
        public void onRunError(Exception e, long classPoint) {
            if (e != null && e.getMessage() != null) {
                nativeDeviceException(classPoint, e.getMessage());
            }
        }
    };
}
