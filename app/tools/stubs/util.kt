package android.util
class DisplayMetrics { var widthPixels = 0; var heightPixels = 0; var density = 1f }
object Log {
    fun e(tag: String, msg: String): Int = 0
    fun i(tag: String, msg: String): Int = 0
    fun w(tag: String, msg: String): Int = 0
    fun d(tag: String, msg: String): Int = 0
}
object TypedValue {
    const val COMPLEX_UNIT_DIP = 1
    fun applyDimension(unit: Int, value: Float, metrics: DisplayMetrics): Float = value
}
