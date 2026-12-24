package org.epasswordmanager.app;

import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.os.Bundle;
import android.os.PersistableBundle;
import android.view.WindowManager;
import org.qtproject.qt.android.bindings.QtActivity;

public class MainActivity extends QtActivity
{
  // Marks the text as sensitive, so Android hides it in the clipboard preview.
  public static void copySecret(Context context, String text)
  {
    ClipData clip = ClipData.newPlainText("", text);
    PersistableBundle extras = new PersistableBundle();
    extras.putBoolean("android.content.extra.IS_SENSITIVE", true);
    clip.getDescription().setExtras(extras);
    context.getSystemService(ClipboardManager.class).setPrimaryClip(clip);
  }

  @Override
  public void onCreate(Bundle savedInstanceState)
  {
    // No screenshots, screen recording or preview in the recent apps list.
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
    super.onCreate(savedInstanceState);
  }
}
