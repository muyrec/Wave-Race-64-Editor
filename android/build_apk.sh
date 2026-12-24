#!/bin/bash
# Builds the Android APK with the plain SDK/NDK tools (no Gradle needed).
# Needs: ANDROID_HOME (platforms;android-34, build-tools;34.0.0, ndk;26.3.11579264, cmake), JDK 17+.
# Signing: WR64_KEYSTORE, WR64_KEYSTORE_PASS (alias wr64editor).
set -e
cd "$(dirname "$0")"
SDK=${ANDROID_HOME:-/opt/android}
BT=$SDK/build-tools/35.0.0
NDK=$SDK/ndk/26.3.11579264
JAR=$SDK/platforms/android-34/android.jar
CMAKE=$(ls -d $SDK/cmake/*/bin 2>/dev/null | head -1)/cmake; [ -x "$CMAKE" ] || CMAKE=cmake
OUT=build; rm -rf $OUT/apk $OUT/java $OUT/res; mkdir -p $OUT/apk $OUT/java $OUT/res $OUT/gen
ABIS=${ABIS:-"arm64-v8a armeabi-v7a x86_64"}
for abi in $ABIS; do
  "$CMAKE" -S app/jni -B $OUT/native-$abi -G "Unix Makefiles" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=$abi \
    -DANDROID_PLATFORM=android-21 -DANDROID_STL=c++_static > $OUT/native-$abi.log
  "$CMAKE" --build $OUT/native-$abi -j4 >> $OUT/native-$abi.log
  mkdir -p $OUT/apk/lib/$abi
  cp $(find $OUT/native-$abi -name libSDL2.so | head -1) $(find $OUT/native-$abi -name libmain.so | head -1) $OUT/apk/lib/$abi/
  $NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip $OUT/apk/lib/$abi/*.so
done
$BT/aapt2 compile --dir app/src/main/res -o $OUT/res/res.zip
$BT/aapt2 link -o $OUT/base.apk -I $JAR --manifest app/src/main/AndroidManifest.xml $OUT/res/res.zip \
  --java $OUT/gen --min-sdk-version 21 --target-sdk-version 34 --version-code 6 --version-name 1.5 --auto-add-overlay
find app/src/main/java $OUT/gen -name "*.java" > $OUT/sources.txt
javac -nowarn --release 8 -classpath $JAR -d $OUT/java @$OUT/sources.txt 2>&1 | grep -v -E "^warning|^Note|deprecat|unchecked|^[0-9]+ warning" || true
$BT/d8 --release --min-api 21 --lib $JAR --output $OUT/apk $(find $OUT/java -name "*.class")
cp $OUT/base.apk $OUT/unsigned.apk
(cd $OUT/apk && zip -q -r ../unsigned.apk classes.dex && zip -q -r -0 ../unsigned.apk lib)
$BT/zipalign -f -p 4 $OUT/unsigned.apk $OUT/aligned.apk
$BT/apksigner sign --ks "${WR64_KEYSTORE:-app/release.keystore}" --ks-key-alias wr64editor --ks-pass env:WR64_KEYSTORE_PASS --key-pass env:WR64_KEYSTORE_PASS --out $OUT/WR64MapEditor.apk $OUT/aligned.apk
$BT/apksigner verify $OUT/WR64MapEditor.apk && echo "APK: $OUT/WR64MapEditor.apk"
