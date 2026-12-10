plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

// CMake refuses to build without the lifted game (build/all/gen) unless it is told to
// (-DREQUIRE_GAME=OFF). That is what a CI build without the game passes
// (-PallowEmptyGame=true, see .github/workflows/android.yml): it makes an APK with the
// whole runtime and no game code in it. Read here, at the top, so it is one property
// and not something looked up inside the android block.
val allowEmptyGame = findProperty("allowEmptyGame") == "true"

android {
    namespace = "dev.brutal.recomp"
    compileSdk = 34
    ndkVersion = "27.0.12077973"

    defaultConfig {
        applicationId = "dev.brutal.recomp"
        minSdk = 26          // AAudio; every 64 bit phone has it
        targetSdk = 34
        versionCode = 1
        versionName = "0.1"

        // 64 bit only: the guest's 4 GB window needs 64 bit pointers, and Google
        // requires arm64 for new apps anyway
        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf("-DANDROID_STL=none")
                arguments += listOf("-DREQUIRE_GAME=" + if (allowEmptyGame) "OFF" else "ON")
            }
        }
    }

    // A build for a phone with a different CPU is not what this port makes:
    // arm64-v8a only (and x86_64 for the emulator, if you add it).
    splits {
        abi {
            isEnable = false
        }
    }

    buildTypes {
        debug {
            isMinifyEnabled = false
            isJniDebuggable = true
            externalNativeBuild {
                cmake {
                    // the debug build is for the log, not for speed
                    arguments += listOf("-DCMAKE_BUILD_TYPE=Debug")
                }
            }
        }
        release {
            isMinifyEnabled = false   // the native code is what is slow; shrinking Kotlin buys nothing
            isShrinkResources = false
            externalNativeBuild {
                cmake {
                    arguments += listOf("-DCMAKE_BUILD_TYPE=Release")
                }
            }
            // A release build without a signing config is unsigned; the default
            // debug key is used when "assembleDebug" is what you run.
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../lift/run/android/CMakeLists.txt")
            version = "3.22.1"
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions {
        jvmTarget = "17"
    }

    buildFeatures {
        buildConfig = true
    }

    packaging {
        jniLibs {
            useLegacyPackaging = false
        }
    }
}

dependencies {
    // nothing outside the Android framework: the launcher and the touch overlay are
    // plain Views, so that the APK stays small and nothing has to be resolved at
    // build time
}
