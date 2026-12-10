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
    fun startActivityForResult(intent: android.content.Intent, requestCode: Int) {}
    open fun onActivityResult(requestCode: Int, resultCode: Int, data: android.content.Intent?) {}
    fun runOnUiThread(action: Runnable) {}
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

    companion object {
        const val RESULT_OK = -1
        const val RESULT_CANCELED = 0
    }
}

class AlertDialog {
    class Builder(ctx: android.content.Context) {
        fun setTitle(id: Int): Builder = this
        fun setView(view: android.view.View): Builder = this
        /* android.content.DialogInterface.OnClickListener, as on the phone: a two-argument
           listener, so a lambda in the app is type-checked against it. */
        fun setPositiveButton(text: Int, listener: android.content.DialogInterface.OnClickListener?): Builder = this
        fun setNeutralButton(text: Int, listener: android.content.DialogInterface.OnClickListener?): Builder = this
        fun setNegativeButton(text: Int, listener: android.content.DialogInterface.OnClickListener?): Builder = this
        fun show(): AlertDialog = AlertDialog()
    }
}
