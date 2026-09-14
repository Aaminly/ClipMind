import QtQuick
import QtQuick.Controls

Button {
    font.family: Qt.platform.os === "osx" ? "PingFang SC" : "Segoe UI"
    font.pixelSize: 13
    implicitHeight: 28
    // The macOS bezel occupies the lower 24 px of this 28 px control.
    // Center the label in that visible bezel, preserving the native renderer.
    topPadding: background.contentPadding.top + (Qt.platform.os === "osx" ? 2 : 0)
    bottomPadding: background.contentPadding.bottom - (Qt.platform.os === "osx" ? 2 : 0)
}
