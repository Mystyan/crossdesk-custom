package cn.crossdesk.mobile;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;

import androidx.core.content.FileProvider;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;

/** Downloads and installs the release APK without leaving the app. */
final class AppUpdateInstaller {
    interface Callback {
        void progress(int percent);
        void ready();
        void failed(String reason);
    }

    private static final String PENDING_VERSION = "updatePendingVersion";

    private AppUpdateInstaller() {}

    static File updateDirectory(Context context) {
        return new File(context.getCacheDir(), "updates");
    }

    static File packageFile(Context context, String version) {
        String safe = version == null ? "" : version.replaceAll("[^0-9A-Za-z._-]", "_");
        if (safe.isEmpty()) safe = "latest";
        return new File(updateDirectory(context), "CrossDesk-" + safe + ".apk");
    }

    /**
     * Remove an installed update's APK and abandoned downloads. A package is
     * kept while its target version is newer than the running app so a failed
     * install can be retried without downloading it again.
     */
    static void cleanup(Context context) {
        File directory = updateDirectory(context);
        File[] files = directory.listFiles();
        if (files == null) return;
        SharedPreferences preferences = context.getSharedPreferences("settings", Context.MODE_PRIVATE);
        String pending = preferences.getString(PENDING_VERSION, "");
        String current = currentVersion(context);
        boolean installed = versionMatches(current, pending);
        long now = System.currentTimeMillis();
        boolean changed = false;
        for (File file : files) {
            String name = file.getName();
            if (name.endsWith(".part")) {
                changed |= file.delete();
                continue;
            }
            if (!name.endsWith(".apk")) continue;
            if (installed || now - file.lastModified() > 7L * 24 * 60 * 60 * 1000) {
                changed |= file.delete();
            }
        }
        if (installed && !pending.isEmpty()) {
            preferences.edit().remove(PENDING_VERSION).apply();
        }
        if (changed) {
            // Keep the directory for the next download.
            directory.mkdirs();
        }
    }

    static boolean hasDownloadedPackage(Context context, String version) {
        return packageFile(context, version).isFile();
    }

    /** Installs an already downloaded package; returns false when a download is needed. */
    static boolean installDownloaded(Activity activity, String version, String sha256, long size) {
        File packageFile = packageFile(activity, version);
        if (!packageFile.isFile() || !matches(packageFile, sha256, size)) return false;
        install(activity, packageFile, version);
        return true;
    }

    static void downloadAndInstall(Activity activity, String url, String sha256,
                                   long size, String version, Callback callback) {
        final File directory = updateDirectory(activity);
        final File target = packageFile(activity, version);
        final File partial = new File(directory, target.getName() + ".part");
        new Thread(() -> {
            try {
                if (!directory.isDirectory() && !directory.mkdirs())
                    throw new IllegalStateException("无法创建更新目录");
                if (target.isFile() && matches(target, sha256, size)) {
                    activity.runOnUiThread(() -> {
                        callback.progress(100);
                        install(activity, target, version);
                        callback.ready();
                    });
                    return;
                }
                target.delete();
                partial.delete();
                HttpURLConnection connection = (HttpURLConnection) new URL(url).openConnection();
                connection.setConnectTimeout(15000);
                connection.setReadTimeout(30000);
                connection.setInstanceFollowRedirects(true);
                connection.setRequestProperty("User-Agent", "CrossDesk-Android/" + currentVersion(activity));
                int status = connection.getResponseCode();
                if (status != HttpURLConnection.HTTP_OK)
                    throw new IllegalStateException("下载失败（HTTP " + status + "）");
                long total = connection.getContentLengthLong();
                long expected = size > 0 ? size : total;
                long received = 0;
                try (InputStream input = connection.getInputStream();
                     FileOutputStream output = new FileOutputStream(partial)) {
                    byte[] buffer = new byte[64 * 1024];
                    int read;
                    int last = -1;
                    while ((read = input.read(buffer)) != -1) {
                        output.write(buffer, 0, read);
                        received += read;
                        if (expected > 0) {
                            int percent = (int) Math.min(99, received * 100 / expected);
                            if (percent != last) {
                                last = percent;
                                int value = percent;
                                activity.runOnUiThread(() -> callback.progress(value));
                            }
                        }
                    }
                }
                if (expected > 0 && received != expected)
                    throw new IllegalStateException("更新包大小不正确");
                if (!matches(partial, sha256, size))
                    throw new IllegalStateException("更新包校验失败");
                if (!partial.renameTo(target))
                    throw new IllegalStateException("无法保存更新包");
                activity.runOnUiThread(() -> {
                    callback.progress(100);
                    install(activity, target, version);
                    callback.ready();
                });
            } catch (Exception error) {
                partial.delete();
                String reason = error.getMessage();
                if (reason == null || reason.isEmpty()) reason = "更新下载失败，请稍后重试";
                String message = reason;
                activity.runOnUiThread(() -> callback.failed(message));
            }
        }, "crossdesk-update-download").start();
    }

    private static void install(Activity activity, File packageFile, String version) {
        SharedPreferences preferences = activity.getSharedPreferences("settings", Context.MODE_PRIVATE);
        preferences.edit().putString(PENDING_VERSION, version == null ? "" : version).apply();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
                !activity.getPackageManager().canRequestPackageInstalls()) {
            Intent settings = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + activity.getPackageName()));
            try {
                activity.startActivity(settings);
            } catch (Exception ignored) {
                activity.startActivity(new Intent(Settings.ACTION_SECURITY_SETTINGS));
            }
            return;
        }
        Uri uri = FileProvider.getUriForFile(activity,
                activity.getPackageName() + ".updates", packageFile);
        Intent intent = new Intent(Intent.ACTION_VIEW)
                .setDataAndType(uri, "application/vnd.android.package-archive")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        activity.startActivity(intent);
    }

    private static boolean matches(File file, String sha256, long size) {
        if (!file.isFile()) return false;
        if (size > 0 && file.length() != size) return false;
        if (sha256 == null || sha256.length() != 64) return false;
        try (InputStream input = new java.io.FileInputStream(file)) {
            MessageDigest digest = MessageDigest.getInstance("SHA-256");
            byte[] buffer = new byte[64 * 1024];
            int read;
            while ((read = input.read(buffer)) != -1) digest.update(buffer, 0, read);
            StringBuilder value = new StringBuilder();
            for (byte b : digest.digest()) {
                value.append(Character.forDigit((b >> 4) & 0xf, 16));
                value.append(Character.forDigit(b & 0xf, 16));
            }
            return value.toString().equalsIgnoreCase(sha256);
        } catch (Exception error) {
            return false;
        }
    }

    private static String currentVersion(Context context) {
        try {
            return context.getPackageManager().getPackageInfo(context.getPackageName(), 0).versionName;
        } catch (Exception error) {
            return BuildConfig.VERSION_NAME;
        }
    }

    private static boolean versionMatches(String current, String pending) {
        if (current == null || pending == null || current.isEmpty() || pending.isEmpty())
            return false;
        String currentBase = current.split("-", 2)[0];
        String pendingBase = pending.split("-", 2)[0];
        return currentBase.equals(pendingBase);
    }
}
