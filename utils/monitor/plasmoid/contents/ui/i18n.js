.pragma library

var messages = {
    pt: {
        monitor: "Monitor LetoDBf", waiting: "Aguardando leitura",
        noResponse: "Sem resposta do servidor", connectedTo: "Conectado a",
        offlineTitle: "LetoDBf fora de serviço", offlineShort: "OFF",
        helperError: "Não foi possível executar o auxiliar",
        trafficTitle: "Tráfego LetoDBf", logScale: "Escala logarítmica", started: "Início:", activeFor: "ativo há",
        dayShort: "d", downloadRate: "Taxa de download", uploadRate: "Taxa de upload",
        connections: "Conexões:", samples: "Amostras:", serverField: "Servidor LetoDBf:",
        intervalField: "Intervalo (segundos):", helperField: "Caminho do auxiliar:",
        connectError: "Não foi possível conectar ao servidor",
        statsError: "Sem acesso às estatísticas de gerenciamento"
    },
    en: {
        monitor: "LetoDBf Monitor", waiting: "Waiting for data",
        noResponse: "No response from server", connectedTo: "Connected to",
        offlineTitle: "LetoDBf is offline", offlineShort: "OFF",
        helperError: "Could not run the helper program",
        trafficTitle: "LetoDBf Traffic", logScale: "Logarithmic scale", started: "Started:", activeFor: "running for",
        dayShort: "d", downloadRate: "Download rate", uploadRate: "Upload rate",
        connections: "Connections:", samples: "Samples:", serverField: "LetoDBf server:",
        intervalField: "Interval (seconds):", helperField: "Helper executable:",
        connectError: "Could not connect to the server",
        statsError: "No access to management statistics"
    },
    zh: {
        monitor: "LetoDBf 流量监视器", waiting: "正在等待数据",
        noResponse: "服务器无响应", connectedTo: "已连接到",
        offlineTitle: "LetoDBf 已离线", offlineShort: "离线",
        helperError: "无法运行辅助程序",
        trafficTitle: "LetoDBf 流量", started: "开始时间：", activeFor: "已运行",
        dayShort: "天", downloadRate: "下载速度", uploadRate: "上传速度",
        connections: "连接数：", samples: "采样数：", serverField: "LetoDBf 服务器：",
        intervalField: "采样间隔（秒）：", helperField: "辅助程序路径：",
        connectError: "无法连接到服务器", statsError: "无法访问管理统计信息"
    },
    fr: {
        monitor: "Moniteur LetoDBf", waiting: "En attente de données",
        noResponse: "Aucune réponse du serveur", connectedTo: "Connecté à",
        offlineTitle: "LetoDBf hors service", offlineShort: "HS",
        helperError: "Impossible d’exécuter le programme auxiliaire",
        trafficTitle: "Trafic LetoDBf", started: "Début :", activeFor: "actif depuis",
        dayShort: "j", downloadRate: "Débit descendant", uploadRate: "Débit montant",
        connections: "Connexions :", samples: "Échantillons :", serverField: "Serveur LetoDBf :",
        intervalField: "Intervalle (secondes) :", helperField: "Exécutable auxiliaire :",
        connectError: "Connexion au serveur impossible",
        statsError: "Accès aux statistiques de gestion impossible"
    },
    es: {
        monitor: "Monitor LetoDBf", waiting: "Esperando datos",
        noResponse: "Sin respuesta del servidor", connectedTo: "Conectado a",
        offlineTitle: "LetoDBf fuera de servicio", offlineShort: "OFF",
        helperError: "No se pudo ejecutar el programa auxiliar",
        trafficTitle: "Tráfico LetoDBf", started: "Inicio:", activeFor: "activo durante",
        dayShort: "d", downloadRate: "Tasa de descarga", uploadRate: "Tasa de subida",
        connections: "Conexiones:", samples: "Muestras:", serverField: "Servidor LetoDBf:",
        intervalField: "Intervalo (segundos):", helperField: "Ejecutable auxiliar:",
        connectError: "No se pudo conectar al servidor",
        statsError: "Sin acceso a las estadísticas de administración"
    },
    it: {
        monitor: "Monitor LetoDBf", waiting: "In attesa di dati",
        noResponse: "Nessuna risposta dal server", connectedTo: "Connesso a",
        offlineTitle: "LetoDBf non disponibile", offlineShort: "OFF",
        helperError: "Impossibile eseguire il programma ausiliario",
        trafficTitle: "Traffico LetoDBf", started: "Avvio:", activeFor: "attivo da",
        dayShort: "g", downloadRate: "Velocità di download", uploadRate: "Velocità di upload",
        connections: "Connessioni:", samples: "Campioni:", serverField: "Server LetoDBf:",
        intervalField: "Intervallo (secondi):", helperField: "Eseguibile ausiliario:",
        connectError: "Impossibile connettersi al server",
        statsError: "Accesso alle statistiche di gestione non disponibile"
    },
    hi: {
        monitor: "LetoDBf मॉनिटर", waiting: "डेटा की प्रतीक्षा है",
        noResponse: "सर्वर से कोई उत्तर नहीं", connectedTo: "इससे जुड़ा है",
        offlineTitle: "LetoDBf सेवा बंद है", offlineShort: "बंद",
        helperError: "सहायक प्रोग्राम नहीं चलाया जा सका",
        trafficTitle: "LetoDBf ट्रैफ़िक", started: "शुरू:", activeFor: "से सक्रिय",
        dayShort: "दि.", downloadRate: "डाउनलोड दर", uploadRate: "अपलोड दर",
        connections: "कनेक्शन:", samples: "नमूने:", serverField: "LetoDBf सर्वर:",
        intervalField: "अंतराल (सेकंड):", helperField: "सहायक प्रोग्राम:",
        connectError: "सर्वर से कनेक्ट नहीं हो सका",
        statsError: "प्रबंधन आँकड़ों तक पहुँच नहीं है"
    },
    ru: {
        monitor: "Монитор LetoDBf", waiting: "Ожидание данных",
        noResponse: "Нет ответа от сервера", connectedTo: "Подключено к",
        offlineTitle: "LetoDBf не работает", offlineShort: "НЕТ",
        helperError: "Не удалось запустить вспомогательную программу",
        trafficTitle: "Трафик LetoDBf", started: "Запущен:", activeFor: "работает",
        dayShort: "дн.", downloadRate: "Скорость загрузки", uploadRate: "Скорость отправки",
        connections: "Подключения:", samples: "Замеры:", serverField: "Сервер LetoDBf:",
        intervalField: "Интервал (секунды):", helperField: "Вспомогательная программа:",
        connectError: "Не удалось подключиться к серверу",
        statsError: "Нет доступа к статистике управления"
    }
}

function tr(key, localeName) {
    var language = String(localeName || "pt_BR").toLowerCase().split(/[_-]/)[0]
    var catalog = messages[language] || messages.pt
    return catalog[key] || messages.pt[key] || key
}
