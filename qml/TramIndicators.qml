import QtQuick

//Round circle tram indicators: 0 = not on tram (red), 1 = on tram (green),
//2 = manual (flickers yellow/black). Clicking toggles manual override.
Rectangle{
    id: root
    property bool manual: false
    property int state: 0
    width: 50
    height: width
    radius: width / 2 // set to circle -- hackish
    border.width: 2
    border.color: "black"
    opacity: .5
    color: "red"

    onManualChanged: sync()
    onStateChanged: sync()
    Component.onCompleted: sync()

    MouseArea{ // so we can set to manual or auto
        anchors.fill: root
        onClicked: manual = !manual
    }

    Timer{ // flicker for when on manual
        id: timer1
        running: false
        repeat: true
        interval: 500
        onTriggered: toggle()
    }

    function sync(){
        var flicker = root.manual || root.state === 2
        timer1.running = flicker
        if (flicker)
            root.color = "yellow"
        else
            root.color = root.state === 1 ? "#49FD49" : "red"
    }

    function toggle(){
        root.toggleState = !root.toggleState
        if(root.toggleState)
            root.color = "black"
        else
            root.color = "yellow"
    }
}