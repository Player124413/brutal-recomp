package dev.brutal.recomp

import org.json.JSONArray
import org.json.JSONObject

/** What a control is. */
enum class ControlType { STICK, BUTTON, DPAD, TRIGGER }

/**
 * One control of the touch pad, in fractions of the screen (0..1), so that the
 * same layout fits a phone, a tablet and a foldable.
 *
 * [code] is what the control does in the game's own terms:
 *  - BUTTON and TRIGGER: a PadButton number (A, B, X, Y, ...),
 *  - STICK: 0 for the left stick, 1 for the right one,
 *  - DPAD: the four d-pad buttons, which the radius decides.
 */
data class Control(
    var type: ControlType,
    var x: Float,
    var y: Float,
    var radius: Float,
    var code: Int,
    var label: String,
)

/**
 * The whole pad: a list of controls, saved as JSON.
 *
 * The default is the layout the game's tutorial assumes, with the left thumb on a
 * stick, the right thumb on four buttons, and the shoulders where the index fingers
 * rest. Everything can be moved and resized (ControlsEditorActivity).
 */
class ControlLayout(val controls: MutableList<Control> = default()) {

    fun copy(): ControlLayout = ControlLayout(controls.map { it.copy() }.toMutableList())

    fun toJson(): String {
        val array = JSONArray()
        for (c in controls) {
            val o = JSONObject()
            o.put("type", c.type.name)
            o.put("x", c.x.toDouble())
            o.put("y", c.y.toDouble())
            o.put("r", c.radius.toDouble())
            o.put("code", c.code)
            o.put("label", c.label)
            array.put(o)
        }
        val root = JSONObject()
        root.put("version", 1)
        root.put("controls", array)
        return root.toString(2)
    }

    fun save(path: java.io.File) {
        path.parentFile?.mkdirs()
        path.writeText(toJson())
    }

    companion object {
        fun default(): MutableList<Control> = mutableListOf(
            // left thumb
            Control(ControlType.STICK, 0.14f, 0.66f, 0.088f, 0, "L"),
            // right thumb
            Control(ControlType.BUTTON, 0.87f, 0.80f, 0.050f, PadButton.A, "A"),
            Control(ControlType.BUTTON, 0.955f, 0.675f, 0.050f, PadButton.B, "B"),
            Control(ControlType.BUTTON, 0.785f, 0.675f, 0.050f, PadButton.X, "X"),
            Control(ControlType.BUTTON, 0.87f, 0.555f, 0.050f, PadButton.Y, "Y"),
            // the other stick, for the camera
            Control(ControlType.STICK, 0.66f, 0.83f, 0.072f, 1, "R"),
            // shoulders and triggers under the index fingers
            Control(ControlType.TRIGGER, 0.075f, 0.115f, 0.058f, PadButton.LEFT_SHOULDER, "LB"),
            Control(ControlType.TRIGGER, 0.925f, 0.115f, 0.058f, PadButton.RIGHT_SHOULDER, "RB"),
            // the d-pad, between the two thumbs: the game uses it as a second
            // direction pad for menus and for switching weapons
            Control(ControlType.DPAD, 0.365f, 0.845f, 0.055f, 0, "D"),
            // start and back, in the middle of the top edge
            Control(ControlType.BUTTON, 0.455f, 0.075f, 0.034f, PadButton.BACK, "‹"),
            Control(ControlType.BUTTON, 0.545f, 0.075f, 0.034f, PadButton.START, "›"),
        )

        fun fromJson(text: String): ControlLayout? {
            return try {
                val root = JSONObject(text)
                val array = root.getJSONArray("controls")
                val list = mutableListOf<Control>()
                for (i in 0 until array.length()) {
                    val o = array.getJSONObject(i)
                    val type = ControlType.valueOf(o.getString("type"))
                    list.add(
                        Control(
                            type = type,
                            x = o.getDouble("x").toFloat(),
                            y = o.getDouble("y").toFloat(),
                            radius = o.getDouble("r").toFloat(),
                            code = o.getInt("code"),
                            label = o.optString("label", ""),
                        )
                    )
                }
                if (list.isEmpty()) null else ControlLayout(list)
            } catch (e: Throwable) {
                null
            }
        }

        fun load(file: java.io.File): ControlLayout {
            if (!file.exists()) return ControlLayout()
            return fromJson(file.readText()) ?: ControlLayout()
        }
    }
}
