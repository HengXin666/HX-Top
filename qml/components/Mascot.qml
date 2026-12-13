// The blog mascot's head for a mood: calm, busy, happy, alert, concerned, sleepy
import QtQuick
import HXTop

Image {
    property string mood: "calm"
    source: "qrc:/assets/head-" + (["calm", "busy", "happy", "alert", "concerned", "sleepy"].indexOf(mood) >= 0 ? mood : "calm") + ".png"
    fillMode: Image.PreserveAspectFit
    sourceSize.height: 320
    smooth: true
    mipmap: true
}
