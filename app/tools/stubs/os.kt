package android.os
open class Bundle
class Looper { companion object { fun getMainLooper(): Looper = Looper() } }
class Handler(looper: Looper) {
    fun post(r: Runnable): Boolean = true
    fun postDelayed(r: Runnable, ms: Long): Boolean = true
    fun removeCallbacks(r: Runnable) {}
}
