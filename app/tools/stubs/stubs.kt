// Minimal stand-ins for the Android and org.json classes the app uses, so that the
// Kotlin sources can be type-checked without the SDK. Not part of the repository.
package android.content

interface SharedPreferences {
    fun getString(key: String, def: String?): String?
    fun getBoolean(key: String, def: Boolean): Boolean
    fun edit(): Editor
    interface Editor {
        fun putString(key: String, value: String?): Editor
        fun putBoolean(key: String, value: Boolean): Editor
        fun apply()
    }
}

class Intent {
    constructor(context: Context, cls: Class<*>)
    fun getStringExtra(name: String): String? = null
    fun hasExtra(name: String): Boolean = false
    fun getBooleanExtra(name: String, def: Boolean): Boolean = def
}
