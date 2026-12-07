plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
}
android {
    namespace = "com.henglie.evihcra"
    compileSdk = 36
    ndkVersion = "30.0.14904198"
    defaultConfig {
        applicationId = "com.henglie.evihcra"
        // 32-bit bionic exposes 64-bit fseeko/ftello from API 24. Required for
        // the same large-file/ZIP64 contract as desktop, without truncation.
        minSdk = 24
        targetSdk = 36
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
        versionCode = 102
        versionName = rootProject.file("../../VERSION").readText().trim()
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64") }
        externalNativeBuild {
            cmake {
                arguments += listOf("-DBUILD_TESTING=OFF", "-DEVIHCRA_GUI=OFF", "-DEVIHCRA_CLI=OFF", "-DANDROID_STL=c++_static")
            }
        }
    }
    externalNativeBuild { cmake { path = file("../../../CMakeLists.txt"); version = "3.22.1" } }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    kotlinOptions { jvmTarget = "17" }
    buildFeatures { compose = true; buildConfig = true }
    buildTypes {
        debug { applicationIdSuffix = ".debug" }
        release { isMinifyEnabled = false }
    }
    sourceSets.getByName("main").res.srcDir(layout.buildDirectory.dir("generated/brand/res"))
    sourceSets.getByName("main").assets.srcDir(rootProject.file("../../实验文件"))
}
val brotliLicense by tasks.registering(Copy::class) {
    from(rootProject.file("../../third_party/brotli/LICENSE")) { rename { "brotli-LICENSE.txt" } }
    into(layout.buildDirectory.dir("generated/licenses/assets"))
}
android.sourceSets.getByName("main").assets.srcDir(layout.buildDirectory.dir("generated/licenses/assets"))
tasks.named("preBuild").configure { dependsOn(brotliLicense) }
val brandResources by tasks.registering(Copy::class) {
    from(rootProject.file("../../src/windows/assets/icon.png")) { rename { "app_icon.png" } }
    into(layout.buildDirectory.dir("generated/brand/res/drawable-nodpi"))
}
tasks.named("preBuild") { dependsOn(brandResources) }
dependencies {
    implementation("androidx.activity:activity-compose:1.10.1")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.9.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.9.1")
    implementation("androidx.documentfile:documentfile:1.0.1")
    implementation(platform("androidx.compose:compose-bom:2025.06.01"))
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.ui:ui")
    androidTestImplementation("androidx.test:runner:1.6.2")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
}
