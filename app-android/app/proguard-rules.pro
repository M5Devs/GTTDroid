# JNI entry points are looked up by name from C++.
-keepclasseswithmembers class dev.gttdroid.app.native.GttNative {
    native <methods>;
}
-keep class dev.gttdroid.app.native.GttNativeException { *; }
-keep interface dev.gttdroid.app.native.ProgressListener { *; }
