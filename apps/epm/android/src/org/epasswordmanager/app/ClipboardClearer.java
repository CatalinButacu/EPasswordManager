package org.epasswordmanager.app;

import android.app.AlarmManager;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.os.SystemClock;
import java.util.UUID;

public class ClipboardClearer extends BroadcastReceiver
{
  private static final long CLEAR_DELAY_MS = 30_000;
  private static final String COPY_ID = "org.epasswordmanager.app.CLIPBOARD_COPY_ID";
  private static final Handler handler = new Handler(Looper.getMainLooper());
  private static String latestCopy;
  private static Runnable pendingClear;
  private static PendingIntent pendingAlarm;

  public static void copySecret(Context context, String text)
  {
    Context app = context.getApplicationContext();
    handler.post(() -> copyAndSchedule(app, text));
  }

  private static void copyAndSchedule(Context context, String text)
  {
    String copyId = UUID.randomUUID().toString();
    ClipData clip = ClipData.newPlainText("", text);
    PersistableBundle extras = new PersistableBundle();
    extras.putBoolean("android.content.extra.IS_SENSITIVE", true);
    extras.putString(COPY_ID, copyId);
    clip.getDescription().setExtras(extras);
    context.getSystemService(ClipboardManager.class).setPrimaryClip(clip);

    if (pendingClear != null)
      handler.removeCallbacks(pendingClear);
    latestCopy = copyId;
    pendingClear = () -> clear(context, copyId);
    handler.postDelayed(pendingClear, CLEAR_DELAY_MS);

    Intent receiver = new Intent(context, ClipboardClearer.class).putExtra(COPY_ID, copyId);
    pendingAlarm = PendingIntent.getBroadcast(context, 0, receiver,
        PendingIntent.FLAG_CANCEL_CURRENT | PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_ONE_SHOT);
    context.getSystemService(AlarmManager.class).setAndAllowWhileIdle(
        AlarmManager.ELAPSED_REALTIME_WAKEUP, SystemClock.elapsedRealtime() + CLEAR_DELAY_MS,
        pendingAlarm);
  }

  @Override
  public void onReceive(Context context, Intent intent)
  {
    clear(context, intent.getStringExtra(COPY_ID));
  }

  private static void clear(Context context, String copyId)
  {
    if (copyId == null || (latestCopy != null && (!latestCopy.equals(copyId) || pendingClear == null)))
      return;
    latestCopy = copyId;
    if (pendingClear != null) {
      handler.removeCallbacks(pendingClear);
      pendingClear = null;
    }
    if (pendingAlarm != null) {
      pendingAlarm.cancel();
      pendingAlarm = null;
    }

    ClipboardManager clipboard = context.getSystemService(ClipboardManager.class);
    ClipDescription description = clipboard.getPrimaryClipDescription();
    if (description != null) {
      PersistableBundle extras = description.getExtras();
      if (extras == null || !copyId.equals(extras.getString(COPY_ID)))
        return;
    }
    clipboard.clearPrimaryClip();
  }
}
