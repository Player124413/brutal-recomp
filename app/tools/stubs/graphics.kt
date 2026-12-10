package android.graphics
class Paint(flags: Int) {
    var style: Style = Style.FILL
    var color = 0
    var strokeWidth = 0f
    var textAlign: Align = Align.LEFT
    var typeface: Typeface? = null
    var textSize = 0f
    enum class Style { FILL, STROKE }
    enum class Align { LEFT, CENTER, RIGHT }
    companion object { const val ANTI_ALIAS_FLAG = 1 }
}
class RectF(l: Float, t: Float, r: Float, b: Float)
class Canvas {
    fun drawLine(x0: Float, y0: Float, x1: Float, y1: Float, paint: Paint) {}
    fun drawCircle(cx: Float, cy: Float, r: Float, paint: Paint) {}
    fun drawRect(l: Float, t: Float, r: Float, b: Float, paint: Paint) {}
    fun drawRect(rect: RectF, paint: Paint) {}
    fun drawRoundRect(rect: RectF, rx: Float, ry: Float, paint: Paint) {}
    fun drawText(text: String, x: Float, y: Float, paint: Paint) {}
}
class Typeface {
    companion object {
        val DEFAULT: Typeface = Typeface()
        const val BOLD = 1
        fun create(family: Typeface?, style: Int): Typeface = Typeface()
    }
}
object Color {
    fun argb(a: Int, r: Int, g: Int, b: Int): Int = 0
    const val WHITE = -1
}
