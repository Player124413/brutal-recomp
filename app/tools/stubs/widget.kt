package android.widget
open class TextView(ctx: android.content.Context) : android.view.View(ctx) {
    var text: CharSequence = ""
    var textSize: Float = 0f
    var gravity: Int = 0
    var letterSpacing: Float = 0f
    var typeface: android.graphics.Typeface? = null
    var movementMethod: Any? = null
    fun setTextColor(color: Int) {}
    fun setText(id: Int) {}
}

open class Button(ctx: android.content.Context) : TextView(ctx) {
    var isEnabled = true
}

open class CompoundButton(ctx: android.content.Context) : Button(ctx) {
    var isChecked = false
}
class Switch(ctx: android.content.Context) : CompoundButton(ctx) {
    fun setOnCheckedChangeListener(l: (CompoundButton?, Boolean) -> Unit) {}
}

open class ViewGroup(ctx: android.content.Context) : android.view.View(ctx) {
    open class LayoutParams(w: Int, h: Int) { var gravity = 0; var topMargin = 0; var marginEnd = 0; var weight = 0f }
    fun addView(child: android.view.View) {}
    fun addView(child: android.view.View, params: LayoutParams) {}
}

open class LinearLayout(ctx: android.content.Context) : ViewGroup(ctx) {
    class LayoutParams(w: Int, h: Int) : ViewGroup.LayoutParams(w, h) {
        constructor(w: Int, h: Int, weight: Float) : this(w, h) { this.weight = weight }
    }
    var orientation = 0
    var gravity = 0
    companion object { const val VERTICAL = 1; const val HORIZONTAL = 0 }
}
open class FrameLayout(ctx: android.content.Context) : ViewGroup(ctx) {
    class LayoutParams(w: Int, h: Int) : ViewGroup.LayoutParams(w, h)
}

class AdapterView<T> {
    interface OnItemSelectedListener {
        fun onItemSelected(parent: AdapterView<*>?, view: android.view.View?, position: Int, id: Long)
        fun onNothingSelected(parent: AdapterView<*>?)
    }
}
class Spinner(ctx: android.content.Context) : android.view.View(ctx) {
    var adapter: Any? = null
    var onItemSelectedListener: AdapterView.OnItemSelectedListener? = null
    fun setSelection(position: Int) {}
}
open class ArrayAdapter<T>(ctx: android.content.Context, resource: Int, objects: List<T>) {
    fun setDropDownViewResource(r: Int) {}
}
class ScrollView(ctx: android.content.Context) : FrameLayout(ctx)

class Toast {
    companion object {
        const val LENGTH_SHORT = 0
        const val LENGTH_LONG = 1
        /* both forms the app uses: a resource id, and a built string */
        fun makeText(ctx: android.content.Context, text: Int, duration: Int): Toast = Toast()
        fun makeText(ctx: android.content.Context, text: CharSequence, duration: Int): Toast = Toast()
    }
    fun show() {}
}
