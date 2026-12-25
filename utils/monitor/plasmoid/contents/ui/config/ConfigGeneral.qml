import QtQuick
import QtQuick.Controls as Controls
import org.kde.plasma.plasmoid
import org.kde.plasma.configuration
import org.kde.kirigami as Kirigami
import "../i18n.js" as I18n

Kirigami.FormLayout {
    id: root

    function tr(key) {
        return I18n.tr(key, Qt.locale().name)
    }

    Controls.TextField {
        Kirigami.FormData.label: tr("serverField")
        text: Plasmoid.configuration.server
        onTextChanged: Plasmoid.configuration.server = text
    }
    Controls.SpinBox {
        Kirigami.FormData.label: tr("intervalField")
        from: 5
        to: 3600
        value: Plasmoid.configuration.interval
        onValueModified: Plasmoid.configuration.interval = value
    }
    Controls.TextField {
        Kirigami.FormData.label: tr("helperField")
        text: Plasmoid.configuration.helper
        onTextChanged: Plasmoid.configuration.helper = text
    }
    Controls.TextField {
        Kirigami.FormData.label: "CA TLS (arquivo PEM)"
        text: Plasmoid.configuration.tlsCa
        onTextChanged: Plasmoid.configuration.tlsCa = text
    }
}
