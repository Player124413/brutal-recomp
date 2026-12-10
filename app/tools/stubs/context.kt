package android.content
import java.io.File
open class Context {
    fun getSharedPreferences(file: String, mode: Int): SharedPreferences = throw Error()
    val filesDir: File get() = throw Error()
    val externalFilesDir: File? get() = null
    fun getExternalFilesDir(type: String?): File? = null
    fun getString(id: Int): String = throw Error()
    fun getString(id: Int, vararg args: Any?): String = throw Error()
    val resources: android.content.res.Resources get() = throw Error()
    companion object { const val MODE_PRIVATE = 0 }
}
