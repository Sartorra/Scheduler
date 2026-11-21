package com.example.myapplication;

import android.app.NativeActivity;

public class MainActivity extends NativeActivity {
    static {
        System.loadLibrary("c++_shared");
    }
}
