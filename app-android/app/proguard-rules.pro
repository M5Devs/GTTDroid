# JNI entry points are looked up by name from C++.
-keepclasseswithmembers class com.m5dev.gttdroid.native.GttNative {
    native <methods>;
}
-keep class com.m5dev.gttdroid.native.GttNativeException { *; }
-keep interface com.m5dev.gttdroid.native.ProgressListener { *; }
