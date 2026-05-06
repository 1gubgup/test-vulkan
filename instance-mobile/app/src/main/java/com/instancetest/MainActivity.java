package com.instancetest;

import android.app.NativeActivity;
import android.os.Bundle;
import android.util.Log;

/**
 * NativeActivity 模式：Java 层极简，全部逻辑在 C++ 的 android_main 里。
 * 只负责加载 so 库。
 */
public class MainActivity extends NativeActivity {

    static {
        System.loadLibrary("instance_test");
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Log.i("InstanceTest", "MainActivity onCreate");
    }
}
