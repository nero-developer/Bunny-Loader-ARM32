pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "BunnyLoader"
include(":app")
include(":catalog")
include(":play_assets")

project(":app").projectDir = file("Apps/Loader")
project(":catalog").projectDir = file("Apps/Catalog")
project(":play_assets").projectDir = file("Assets/PlayDelivery")
