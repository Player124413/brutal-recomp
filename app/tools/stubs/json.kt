package org.json
class JSONObject {
    constructor()
    constructor(text: String)
    fun put(name: String, value: Boolean): JSONObject = this
    fun put(name: String, value: Int): JSONObject = this
    fun put(name: String, value: Double): JSONObject = this
    fun put(name: String, value: Any?): JSONObject = this
    fun getString(name: String): String = ""
    fun optString(name: String, def: String): String = def
    fun getInt(name: String): Int = 0
    fun getDouble(name: String): Double = 0.0
    fun getJSONArray(name: String): JSONArray = JSONArray()
    fun toString(indent: Int): String = ""
}
class JSONArray {
    constructor()
    fun put(value: Any?): JSONArray = this
    fun length(): Int = 0
    fun getJSONObject(i: Int): JSONObject = JSONObject()
}
