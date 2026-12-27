package com.jigga.game;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.net.Uri;
import android.os.IBinder;
import android.util.Log;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import org.json.JSONArray;
import org.json.JSONObject;

/**
 * Serves the bundled game to Quest Browser. Only this device can connect.
 * Songs come from Android/data/com.jigga.game/files/Music on the headset.
 */
public class GameServer extends Service {
    static final int PORT = 5180;
    static final String URL = "http://localhost:" + PORT + "/";
    private static final String STOP = "stop";
    private final ExecutorService workers = Executors.newCachedThreadPool();
    private ServerSocket server;
    private File music;

    @Override public void onCreate() {
        music = getExternalFilesDir("Music");
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel("game", "Game", NotificationManager.IMPORTANCE_LOW));
        PendingIntent stop = PendingIntent.getService(this, 0,
                new Intent(this, GameServer.class).setAction(STOP), PendingIntent.FLAG_IMMUTABLE);
        startForeground(1, new Notification.Builder(this, "game").setSmallIcon(R.drawable.icon)
                .setContentTitle("Jigga is running").setContentText("Select to stop").setContentIntent(stop).build());
        try {
            server = new ServerSocket(PORT, 32, InetAddress.getByName("127.0.0.1"));
            ServerSocket listening = server;
            workers.execute(() -> {
                while (!listening.isClosed()) {
                    try {
                        Socket socket = listening.accept();
                        workers.execute(() -> serve(socket));
                    } catch (IOException e) {
                        if (!listening.isClosed()) Log.w("Jigga", e);
                    }
                }
            });
        } catch (IOException e) {
            Log.e("Jigga", "Could not listen on port " + PORT, e);
            stopSelf();
        }
    }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        if (intent != null && STOP.equals(intent.getAction())) stopSelf();
        return START_STICKY;
    }

    @Override public void onDestroy() {
        try { if (server != null) server.close(); } catch (IOException ignored) { }
        workers.shutdownNow();
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    private void serve(Socket socket) {
        try (Socket s = socket) {
            s.setSoTimeout(10000);
            BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), StandardCharsets.US_ASCII));
            String request = in.readLine();
            for (String line = in.readLine(); line != null && !line.isEmpty(); line = in.readLine()) { }
            OutputStream out = s.getOutputStream();
            String[] parts = request == null ? new String[0] : request.split(" ");
            if (parts.length < 2 || !parts[0].equals("GET")) { head(out, "405 Method Not Allowed", "text/plain", 0); return; }
            String path = Uri.decode(parts[1].split("\\?")[0]);
            try {
                if (path.equals("/__tracks/")) list(out);
                else if (path.startsWith("/__tracks/")) song(out, path.substring(10));
                else asset(out, path.equals("/") ? "index.html" : path.substring(1));
            } catch (java.io.FileNotFoundException e) {
                head(out, "404 Not Found", "text/plain", 0);
            }
        } catch (Exception e) {
            Log.d("Jigga", "Connection ended: " + e);
        }
    }

    private void asset(OutputStream out, String name) throws IOException {
        if (name.contains("..")) throw new java.io.FileNotFoundException(name);
        try (InputStream in = getAssets().open("www/" + name)) {
            byte[] body = read(in);
            head(out, "200 OK", type(name), body.length);
            out.write(body);
        }
    }

    private File[] songs() {
        File[] files = music == null ? null : music.listFiles(f -> f.isFile() && type(f.getName()).startsWith("audio/"));
        if (files == null) return new File[0];
        Arrays.sort(files, (a, b) -> a.getName().compareToIgnoreCase(b.getName()));
        return files;
    }

    private void list(OutputStream out) throws Exception {
        JSONArray list = new JSONArray();
        for (File f : songs()) {
            list.put(new JSONObject().put("name", f.getName()).put("size", f.length()).put("mtimeMs", f.lastModified()));
        }
        byte[] body = list.toString().getBytes(StandardCharsets.UTF_8);
        head(out, "200 OK", "application/json", body.length);
        out.write(body);
    }

    private void song(OutputStream out, String name) throws IOException {
        for (File f : songs()) {
            if (!f.getName().equals(name)) continue;
            try (InputStream in = new FileInputStream(f)) {
                head(out, "200 OK", type(name), f.length());
                byte[] buffer = new byte[65536];
                for (int n; (n = in.read(buffer)) > 0; ) out.write(buffer, 0, n);
            }
            return;
        }
        throw new java.io.FileNotFoundException(name);
    }

    private static byte[] read(InputStream in) throws IOException {
        java.io.ByteArrayOutputStream all = new java.io.ByteArrayOutputStream();
        byte[] buffer = new byte[65536];
        for (int n; (n = in.read(buffer)) > 0; ) all.write(buffer, 0, n);
        return all.toByteArray();
    }

    private static void head(OutputStream out, String status, String type, long length) throws IOException {
        out.write(("HTTP/1.1 " + status + "\r\nContent-Type: " + type + "\r\nContent-Length: " + length
                + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n").getBytes(StandardCharsets.US_ASCII));
    }

    private static String type(String name) {
        switch (name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT)) {
            case "html": return "text/html; charset=utf-8";
            case "js": return "text/javascript; charset=utf-8";
            case "css": return "text/css; charset=utf-8";
            case "svg": return "image/svg+xml";
            case "woff": return "font/woff";
            case "woff2": return "font/woff2";
            case "mp3": return "audio/mpeg";
            case "m4a": case "mp4": return "audio/mp4";
            case "aac": return "audio/aac";
            case "wav": return "audio/wav";
            case "flac": return "audio/flac";
            case "ogg": case "opus": return "audio/ogg";
            case "webm": return "audio/webm";
            default: return "application/octet-stream";
        }
    }
}
