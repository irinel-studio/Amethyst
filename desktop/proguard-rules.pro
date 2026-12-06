# As funções nativas são achadas pelo nome (Java_com_irinelstudio_amethyst_desktop_NativeCore_...).
-keep class com.irinelstudio.amethyst.desktop.NativeCore { *; }
-keep class com.irinelstudio.amethyst.desktop.MainKt { *; }
-keepclasseswithmembernames class * { native <methods>; }

# org.json e coroutines do Swing (carregado por ServiceLoader).
-keep class org.json.** { *; }
-keep class kotlinx.coroutines.swing.** { *; }
-keep class kotlinx.coroutines.internal.MainDispatcherFactory { *; }
-dontwarn kotlinx.coroutines.**
-dontwarn org.jetbrains.skiko.**
-dontwarn org.slf4j.**
-dontnote **
-dontwarn kotlinx.datetime.**
-dontwarn kotlinx.serialization.**
-ignorewarnings
