import QtQuick
import AgoojiyeHMI

// Couvre un écran dont le contenu n'a pas de vraie source : véhicule non
// relié, ou fonction pas encore branchée. Il cache les valeurs par défaut et
// bloque les commandes qui n'iraient nulle part — un bouton qui semble agir
// sans rien faire est pire qu'un écran qui dit pourquoi il est vide.
Rectangle {
    id: root
    property bool active: false
    property string icon: "ph-warning"
    property string title: ""
    property string detail: ""
    property color accent: Theme.yellow

    anchors.fill: parent
    z: 50
    visible: active
    color: Theme.alpha("#02050c", 0.96)

    // Rien ne passe au travers : ni appui, ni glissement, ni molette.
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        onWheel: function (wheel) { wheel.accepted = true }
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - 80, 680)
        spacing: 18

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 96; height: 96; radius: 48
            color: Theme.alpha(root.accent, 0.10)
            border.width: 1
            border.color: Theme.alpha(root.accent, 0.45)
            Icon { anchors.centerIn: parent; name: root.icon; size: 46; color: root.accent }
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.title
            wrapMode: Text.WordWrap
            font.family: Theme.fontFamily; font.pixelSize: 30; font.weight: Font.Bold
            color: Theme.textPrimary
        }
        Text {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: root.detail
            wrapMode: Text.WordWrap
            lineHeight: 1.25
            font.family: Theme.fontFamily; font.pixelSize: 19
            color: Theme.textSecondary
        }
    }
}
