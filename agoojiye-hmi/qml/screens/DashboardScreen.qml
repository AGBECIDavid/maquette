import QtQuick
import AgoojiyeHMI

Item {
    id: root
    clip: true

    // Le bandeau de témoins du bas. Il partage désormais la place avec la barre
    // de navigation, qui reste visible ici comme partout ailleurs : il ne porte
    // plus que les voyants, la navigation n'est plus de son ressort.
    readonly property int stripHeight: 62

    // 12458 -> "12 458"
    function formatKm(v) {
        return String(v).replace(/\B(?=(\d{3})+(?!\d))/g, "\u202f")
    }

    // Ground: a cool pool of light behind the road, darkening to the corners.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#122442" }
            GradientStop { position: 0.55; color: "#070d1a" }
            GradientStop { position: 1.0; color: "#03060d" }
        }
    }

    // Night road scene the cluster is composited over. Feathered on every edge
    // so it reads as part of the scene rather than a pasted photo.
    ImageAsset {
        id: road
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.stripHeight
        width: 1200
        height: 420
        // The asset carries its own baked alpha falloff, so it dissolves into
        // whatever is behind it without assuming a backdrop colour.
        source: "qrc:/AgoojiyeHMI/assets/images/dash-road.png"
    }

    // Hold the scene back so the readouts stay the brightest thing on screen.
    Rectangle {
        anchors.fill: road
        gradient: Gradient {
            GradientStop { position: 0.0; color: Theme.alpha("#080f1d", 0.55) }
            GradientStop { position: 0.45; color: Theme.alpha("#080f1d", 0.18) }
            GradientStop { position: 1.0; color: Theme.alpha("#080f1d", 0.05) }
        }
    }

    // Headlight wash spilling up off the road surface.
    Glow {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: root.stripHeight - 18
        width: 1100; height: 500
        glowColor: Theme.blue
        intensity: 0.10
    }

    // ---- left: energy summary -------------------------------------------
    PanelCard {
        x: 36; y: 36
        width: 300
        height: energyCol.implicitHeight + 48
        radius: 16
        elevated: true

        Column {
            id: energyCol
            x: 24; y: 24
            width: parent.width - 48
            spacing: 20

            Column {
                spacing: 8
                Text { text: "BATTERIE"; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold; font.letterSpacing: 1.6; color: Theme.textMuted }
                Row {
                    spacing: 12
                    Icon { name: "ph-battery-high"; fill: true; size: 30; color: VehicleData.linked ? Theme.green : Theme.textDim; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: VehicleData.reading("battery", VehicleData.batteryLevel) + (VehicleData.valid("battery") ? " %" : ""); font.family: Theme.fontFamily; font.pixelSize: 30; font.weight: Font.Bold; color: Theme.green; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Divider { width: parent.width }
            Column {
                spacing: 6
                Text { text: "AUTONOMIE"; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold; font.letterSpacing: 1.6; color: Theme.textMuted }
                Row {
                    spacing: 6
                    Text { text: VehicleData.reading("battery", VehicleData.range); font.family: Theme.fontFamily; font.pixelSize: 28; font.weight: Font.Bold; color: Theme.textPrimary; anchors.baseline: kmLabel.baseline }
                    Text { id: kmLabel; text: "km"; font.family: Theme.fontFamily; font.pixelSize: 16; color: Theme.textMuted }
                }
            }
            Divider { width: parent.width }
            Column {
                spacing: 6
                Text { text: "CONSOMMATION"; font.family: Theme.fontFamily; font.pixelSize: 13; font.weight: Font.DemiBold; font.letterSpacing: 1.6; color: Theme.textMuted }
                Row {
                    spacing: 6
                    Text { text: VehicleData.reading("consumption", VehicleData.consumption, 1); font.family: Theme.fontFamily; font.pixelSize: 24; font.weight: Font.Bold; color: Theme.textPrimary; anchors.baseline: kwhLabel.baseline }
                    Text { id: kwhLabel; text: "kWh/100km"; font.family: Theme.fontFamily; font.pixelSize: 15; color: Theme.textMuted }
                }
            }
        }
    }

    // ---- state-of-charge arc --------------------------------------------
    Item {
        id: socGauge
        x: 348
        y: 36
        width: 104
        height: 424

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            text: "100%"
            font.family: Theme.fontFamily; font.pixelSize: 13; color: Theme.textMuted
        }
        Glow {
            anchors.centerIn: arc
            width: arc.width * 2.4; height: arc.height * 1.05
            glowColor: Theme.green
            intensity: 0.13
        }
        BatteryArc {
            id: arc
            anchors.horizontalCenter: parent.horizontalCenter
            y: 26
            width: 92
            height: parent.height - 52
            value: VehicleData.linked ? VehicleData.batteryFraction : 0
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            text: "0%"
            font.family: Theme.fontFamily; font.pixelSize: 13; color: Theme.textMuted
        }
        // Charge marker sitting on the arc's midline, as in the reference art.
        Row {
            anchors.verticalCenter: arc.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: -4
            spacing: 4
            Icon { name: "ph-lightning"; fill: true; size: 19; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
            Rectangle { width: 34; height: 1; color: Theme.alpha(Theme.blueLighter, 0.5); anchors.verticalCenter: parent.verticalCenter }
        }
    }

    // ---- centre: speed ---------------------------------------------------
    Glow {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 18
        width: 760; height: 360
        glowColor: Theme.blue
        intensity: 0.20
    }
    Column {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 44
        spacing: 0
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: VehicleData.reading("speed", Math.round(VehicleData.speed))
            font.family: Theme.fontFamily
            // Un tiret à 160 px se lit comme une barre pleine, donc comme un
            // défaut d'affichage. Sans signal on réduit et on éteint : l'absence
            // de valeur doit ressembler à une absence, pas à une panne d'écran.
            font.pixelSize: VehicleData.valid("speed") ? 160 : 96
            font.weight: Font.Bold
            font.letterSpacing: VehicleData.valid("speed") ? -3.4 : 4
            color: VehicleData.valid("speed") ? "#ffffff" : Theme.textDim
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: VehicleData.valid("speed") ? "km/h" : "vitesse indisponible"
            font.family: Theme.fontFamily; font.pixelSize: 22
            color: VehicleData.valid("speed") ? Theme.textDim : Theme.yellow
            topPadding: 2
        }
    }

    // ---- right: next manoeuvre ------------------------------------------
    // En guidage : la prochaine consigne, comme sur l'écran Navigation. Sinon,
    // la route où l'on roule et un accès direct au choix de destination.
    PanelCard {
        id: navCard
        readonly property bool guiding: Navigation.state === "guiding" || Navigation.state === "arrived"
        readonly property var next: Navigation.nextStep
        x: parent.width - 36 - 340
        y: 36
        width: 340
        height: navCol.implicitHeight + 44
        radius: 16
        elevated: true

        Column {
            id: navCol
            x: 24; y: 22
            width: parent.width - 48
            spacing: 14
            Text { text: "NAVIGATION"; font.family: Theme.fontFamily; font.pixelSize: 14; font.weight: Font.Bold; font.letterSpacing: 1.4; color: Theme.blue }

            // ---- guidage ----
            Row {
                visible: navCard.guiding
                spacing: 14
                width: parent.width
                Icon { name: navCard.next.icon || "ph-navigation-arrow"; size: 38; color: Theme.blue; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 52
                    Text {
                        visible: Navigation.state === "guiding"
                        text: navCard.next.distanceText || ""
                        font.family: Theme.fontFamily; font.pixelSize: 28; font.weight: Font.Bold; color: Theme.textPrimary
                    }
                    Text {
                        width: parent.width
                        text: navCard.next.text || ""
                        wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight
                        font.family: Theme.fontFamily; font.pixelSize: 14; color: Theme.textSecondary
                    }
                }
            }
            Column {
                visible: navCard.guiding && Navigation.thenStep.text !== undefined
                spacing: 2
                width: parent.width
                Text { text: "Puis"; font.family: Theme.fontFamily; font.pixelSize: 13; color: Theme.textMuted }
                Text { width: parent.width; elide: Text.ElideRight; text: Navigation.thenStep.text || ""; font.family: Theme.fontFamily; font.pixelSize: 15; color: Theme.textBright }
            }
            Rectangle {
                visible: navCard.guiding
                width: parent.width; height: 5; radius: 3; color: Theme.trackBg
                Rectangle {
                    width: parent.width * Navigation.progress; height: parent.height; radius: 3
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0.0; color: Theme.blueDeep }
                        GradientStop { position: 1.0; color: Theme.blueLight }
                    }
                }
            }
            Row {
                visible: navCard.guiding
                width: parent.width
                Repeater {
                    model: [
                        { v: Navigation.arrivalTime, l: "arrivée" },
                        { v: Navigation.formatDistance(Navigation.remainingDistance), l: "restants" },
                        { v: Navigation.formatDuration(Navigation.remainingTime), l: "temps" }
                    ]
                    delegate: Item {
                        width: navCol.width / 3
                        height: col.implicitHeight
                        Column {
                            id: col
                            anchors.horizontalCenter: parent.horizontalCenter
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.v; font.family: Theme.fontFamily; font.pixelSize: 18; font.weight: Font.DemiBold; color: Theme.textPrimary }
                            Text { anchors.horizontalCenter: parent.horizontalCenter; text: modelData.l; font.family: Theme.fontFamily; font.pixelSize: 12; color: Theme.textMuted }
                        }
                    }
                }
            }

            // ---- sans destination ----
            Row {
                visible: !navCard.guiding
                spacing: 14
                width: parent.width
                Icon { name: "ph-map-trifold"; size: 34; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 48
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: Navigation.positionState === "ok" || Navigation.positionState === "estimated"
                              ? (Navigation.currentRoad !== "" ? Navigation.currentRoad : Navigation.mapName)
                              : "Position GPS indisponible"
                        font.family: Theme.fontFamily; font.pixelSize: 17; font.weight: Font.DemiBold
                        color: Navigation.positionState === "ok" || Navigation.positionState === "estimated" ? Theme.textPrimary : Theme.yellow
                    }
                    Text { text: "Aucun trajet en cours"; font.family: Theme.fontFamily; font.pixelSize: 13; color: Theme.textMuted }
                }
            }
            Rectangle {
                visible: !navCard.guiding
                width: parent.width; height: 46; radius: 12
                color: whereHover.containsMouse ? Theme.alpha(Theme.blue, 0.24) : Theme.alpha(Theme.blue, 0.14)
                border.width: 1; border.color: Theme.alpha(Theme.blue, 0.45)
                Row {
                    anchors.centerIn: parent
                    spacing: 10
                    Icon { name: "ph-magnifying-glass"; size: 18; color: Theme.blueLight; anchors.verticalCenter: parent.verticalCenter }
                    Text { text: "Où allez-vous ?"; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.DemiBold; color: Theme.textPrimary; anchors.verticalCenter: parent.verticalCenter }
                }
                MouseArea { id: whereHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: AppState.go("nav") }
            }
        }
    }

    // ---- cruise / limit pill --------------------------------------------
    Rectangle {
        visible: VehicleData.linked
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - root.stripHeight - 34 - 52
        height: 52
        width: limitRow.implicitWidth + 56
        radius: 16
        color: Theme.alpha("#080d18", 0.82)
        border.width: 1
        border.color: Theme.alpha(Theme.blue, 0.18)
        Row {
            id: limitRow
            anchors.centerIn: parent
            spacing: 26
            Icon { name: "ph-road-horizon"; size: 26; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
            Row {
                spacing: 9
                anchors.verticalCenter: parent.verticalCenter
                Icon { name: "ph-gauge"; size: 24; color: Theme.green; anchors.verticalCenter: parent.verticalCenter }
                Text { text: VehicleData.cruiseSpeed + " km/h"; font.family: Theme.fontFamily; font.pixelSize: 22; font.weight: Font.Bold; color: Theme.green; anchors.verticalCenter: parent.verticalCenter }
            }
            Icon { name: "ph-car-simple"; size: 26; color: Theme.textSecondary; anchors.verticalCenter: parent.verticalCenter }
        }
    }

    // ---- telltale strip ---------------------------------------------------
    // Voyants seulement. Le bouton d'accueil qui vivait ici a disparu : la
    // barre de navigation, désormais présente sur cet écran aussi, le porte.
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: root.stripHeight
        color: Theme.alpha(Theme.navBg, 0.9)
        Rectangle { anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right; height: 1; color: Theme.alpha(Theme.blue, 0.12) }

        Row {
            anchors.fill: parent
            anchors.leftMargin: 60
            anchors.rightMargin: 60
            // Voyants éteints tant que le véhicule ne dit rien : un « P » rouge
            // sorti des valeurs par défaut ressemblerait à un vrai témoin.
            opacity: VehicleData.linked ? 1 : 0.35

            Item {
                width: parent.width / 5; height: parent.height
                Icon { anchors.centerIn: parent; name: "ph-seatbelt"; fill: true; size: 26;
                       color: VehicleData.seatbeltWarning ? Theme.red : Theme.textDim }
            }
            Item {
                width: parent.width / 5; height: parent.height
                Rectangle {
                    anchors.centerIn: parent
                    width: 30; height: 30; radius: 15
                    border.width: 2.5; color: "transparent"
                    border.color: VehicleData.linked && VehicleData.parkingBrake ? Theme.red : Theme.textDim
                    Text { anchors.centerIn: parent; text: "P"; font.family: Theme.fontFamily; font.pixelSize: 15; font.weight: Font.Bold;
                           color: VehicleData.linked && VehicleData.parkingBrake ? Theme.red : Theme.textDim }
                }
            }
            Item {
                width: parent.width / 5; height: parent.height
                Text { anchors.centerIn: parent; text: VehicleData.show(VehicleData.driveMode); font.family: Theme.fontFamily; font.pixelSize: 19; font.weight: Font.Bold; font.letterSpacing: 1.5; color: VehicleData.linked ? Theme.green : Theme.textDim }
            }
            Item {
                width: parent.width / 5; height: parent.height
                Row {
                    anchors.centerIn: parent
                    spacing: 10
                    Text { text: "ODO"; font.family: Theme.fontFamily; font.pixelSize: 14; color: Theme.textMuted; font.letterSpacing: 1.1; anchors.baseline: odoVal.baseline }
                    Text { id: odoVal; text: VehicleData.linked ? root.formatKm(VehicleData.odometer) + " km" : VehicleData.noValue; font.family: Theme.fontFamily; font.pixelSize: 19; font.weight: Font.DemiBold; color: Theme.textPrimary }
                }
            }
            Item {
                width: parent.width / 5; height: parent.height
                Row {
                    anchors.centerIn: parent
                    spacing: 24
                    Icon { name: "ph-tire"; size: 25; anchors.verticalCenter: parent.verticalCenter
                           color: VehicleData.tyrePressureWarning ? Theme.yellow : Theme.textDim }
                    Icon { name: "ph-headlights"; size: 25; anchors.verticalCenter: parent.verticalCenter
                           color: VehicleData.highBeam ? Theme.blue : VehicleData.headlightsLit ? Theme.green : Theme.textDim }
                }
            }
        }
    }
}
