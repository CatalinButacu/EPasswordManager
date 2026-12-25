package org.epasswordmanager.app;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.provider.Settings;
import android.util.Log;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.OutputStream;

public class UpdateInstaller extends BroadcastReceiver
{
  private static final String TAG = "EpmUpdate";
  private static final String TOKEN = "org.epasswordmanager.app.UPDATE_TOKEN";
  private static native boolean reportResult(long token, int result);

  public static boolean checkPermission(Context context)
  {
    if (context.getPackageManager().canRequestPackageInstalls())
      return true;

    try {
      Intent settings = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                   Uri.fromParts("package", context.getPackageName(), null));
      context.startActivity(settings.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    } catch (RuntimeException error) {
      Log.w(TAG, "Could not open install permission settings", error);
    }
    return false;
  }

  public static boolean install(Context context, String path, long token)
  {
    PackageInstaller installer = context.getPackageManager().getPackageInstaller();
    PackageInstaller.SessionParams params =
        new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
    params.setAppPackageName(context.getPackageName());
    int id = -1;
    boolean committed = false;
    try {
      id = installer.createSession(params);
      try (PackageInstaller.Session session = installer.openSession(id)) {
        copyApk(session, path);
        Intent receiver = new Intent(context, UpdateInstaller.class).putExtra(TOKEN, token);
        PendingIntent status = PendingIntent.getBroadcast(context, id, receiver,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE);
        try {
          session.commit(status.getIntentSender());
          committed = true;
        } finally {
          if (!committed)
            status.cancel();
        }
      }
    } catch (IOException | RuntimeException error) {
      Log.w(TAG, "Could not stage the update", error);
    } finally {
      if (!committed && id != -1)
        abandon(installer, id);
    }
    return committed;
  }

  private static void copyApk(PackageInstaller.Session session, String path) throws IOException
  {
    try (FileInputStream input = new FileInputStream(path);
         OutputStream output = session.openWrite("base.apk", 0, input.getChannel().size())) {
      byte[] buffer = new byte[64 * 1024];
      for (int count; (count = input.read(buffer)) != -1;)
        output.write(buffer, 0, count);
      session.fsync(output);
    }
  }

  private static void abandon(PackageInstaller installer, int id)
  {
    try {
      installer.abandonSession(id);
    } catch (RuntimeException error) {
      Log.w(TAG, "Could not abandon the update session", error);
    }
  }

  @Override
  public void onReceive(Context context, Intent intent)
  {
    if (!intent.hasExtra(TOKEN))
      return;
    int id = intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1);
    int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
    if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
      try {
        @SuppressWarnings("deprecation")
        Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
        if (confirm == null)
          throw new IllegalStateException("Missing installer confirmation intent");
        context.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        return;
      } catch (RuntimeException error) {
        Log.w(TAG, "Could not open installer confirmation", error);
        if (id != -1)
          abandon(context.getPackageManager().getPackageInstaller(), id);
        status = PackageInstaller.STATUS_FAILURE;
      }
    }

    PendingIntent callback = PendingIntent.getBroadcast(context, id,
        new Intent(context, UpdateInstaller.class),
        PendingIntent.FLAG_NO_CREATE | PendingIntent.FLAG_MUTABLE);
    if (callback != null)
      callback.cancel();
    sendResult(intent.getLongExtra(TOKEN, 0), status);
  }

  private static void sendResult(long token, int status)
  {
    int result = switch (status) {
      case PackageInstaller.STATUS_SUCCESS -> 0;
      case PackageInstaller.STATUS_FAILURE_ABORTED -> 1;
      default -> 2;
    };
    try {
      if (!reportResult(token, result))
        Log.i(TAG, "Update finished after the app stopped");
    } catch (UnsatisfiedLinkError error) {
      // Package replacement can restart the process without loading Qt.
      Log.i(TAG, "Update finished without the Qt application running");
    }
  }
}
