package android.app
open class Activity : android.content.Context() {
    open fun onCreate(savedInstanceState: android.os.Bundle?) {}
    open fun onResume() {}
    open fun onPause() {}
    open fun onDestroy() {}
    open fun onBackPressed() {}
    open fun onWindowFocusChanged(hasFocus: Boolean) {}
    fun setContentView(view: android.view.View) {}
    fun startActivity(intent: android.content.Intent) {}
    fun finish() {}
    fun finishAndRemoveTask() {}
    val isFinishing: Boolean get() = false
    val isChangingConfigurations: Boolean get() = false
    val window: android.view.Window get() = throw Error()
    val intent: android.content.Intent get() = throw Error()
    val windowManager: android.view.WindowManager get() = throw Error()
    open fun onKeyDown(keyCode: Int, event: android.view.KeyEvent): Boolean = false
    open fun onKeyUp(keyCode: Int, event: android.view.KeyEvent): Boolean = false
    open fun onGenericMotionEvent(event: android.view.MotionEvent): Boolean = false
}

class AlertDialog {
    class Builder(ctx: android.content.Context) {
        fun setTitle(id: Int): Builder = this
        fun setView(view: android.view.View): Builder = this
        fun setPositiveButton(text: Int, listener: Any?): Builder = this
        fun show(): AlertDialog = AlertDialog()
    }
}
