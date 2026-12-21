import QtQuick
import org.kde.plasma.configuration
import "../ui/i18n.js" as I18n

ConfigModel {
    ConfigCategory {
        name: I18n.tr("monitor", Qt.locale().name)
        icon: "network-transmit-receive"
        source: "config/ConfigGeneral.qml"
    }
}
