package org.epasswordmanager.app;

import android.os.Bundle;
import android.view.WindowManager;
import org.qtproject.qt.android.bindings.QtActivity;

public class MainActivity extends QtActivity
{
  @Override
  public void onCreate(Bundle savedInstanceState)
  {
    // No screenshots, screen recording or preview in the recent apps list.
    getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
    super.onCreate(savedInstanceState);
  }
}
