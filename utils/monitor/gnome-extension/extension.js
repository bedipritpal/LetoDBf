import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import St from 'gi://St';
import Clutter from 'gi://Clutter';
import GObject from 'gi://GObject';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as PanelMenu from 'resource:///org/gnome/shell/ui/panelMenu.js';
import * as PopupMenu from 'resource:///org/gnome/shell/ui/popupMenu.js';

const DEFAULT_SERVER = '127.0.0.1:2812';
const DEFAULT_INTERVAL = 10;
const MAX_SAMPLES = 60;
const DOWNLOAD_COLOR = '#3daee9';
const UPLOAD_COLOR = '#f47750';

function tr(key) {
    const language = (GLib.get_language_names()[0] || 'pt_BR').toLowerCase().split(/[_.@-]/)[0];
    const catalogs = {
        pt: {title: 'Tráfego LetoDBf', waiting: 'Aguardando leitura', offline: 'LetoDBf fora de serviço', off: 'OFF', download: 'Taxa de download', upload: 'Taxa de upload', connections: 'Conexões', cpu: 'CPU', started: 'Início', active: 'ativo há', connectError: 'Não foi possível conectar ao servidor', statsError: 'Sem acesso às estatísticas de gerenciamento', helperError: 'Falha ao executar o auxiliar', server: 'Servidor:', interval: 'Intervalo (segundos):', helper: 'Auxiliar:', apply: 'Aplicar', settings: 'Configurar monitor', quit: 'Desativar extensão'},
        en: {title: 'LetoDBf Traffic', waiting: 'Waiting for data', offline: 'LetoDBf is offline', off: 'OFF', download: 'Download rate', upload: 'Upload rate', connections: 'Connections', cpu: 'CPU', started: 'Started', active: 'running for', connectError: 'Could not connect to the server', statsError: 'No access to management statistics', helperError: 'Could not run the helper', server: 'Server:', interval: 'Interval (seconds):', helper: 'Helper:', apply: 'Apply', settings: 'Monitor settings', quit: 'Disable extension'},
        fr: {title: 'Trafic LetoDBf', waiting: 'En attente de données', offline: 'LetoDBf hors service', off: 'HS', download: 'Débit descendant', upload: 'Débit montant', connections: 'Connexions', cpu: 'Processeur', started: 'Début', active: 'actif depuis', connectError: 'Connexion au serveur impossible', statsError: 'Statistiques de gestion indisponibles', helperError: 'Impossible de lancer le programme auxiliaire', server: 'Serveur :', interval: 'Intervalle (secondes) :', helper: 'Programme auxiliaire :', apply: 'Appliquer', settings: 'Paramètres du moniteur', quit: 'Désactiver l’extension'},
        es: {title: 'Tráfico LetoDBf', waiting: 'Esperando datos', offline: 'LetoDBf fuera de servicio', off: 'OFF', download: 'Tasa de descarga', upload: 'Tasa de subida', connections: 'Conexiones', cpu: 'CPU', started: 'Inicio', active: 'activo durante', connectError: 'No se pudo conectar al servidor', statsError: 'Estadísticas de administración no disponibles', helperError: 'No se pudo ejecutar el auxiliar', server: 'Servidor:', interval: 'Intervalo (segundos):', helper: 'Auxiliar:', apply: 'Aplicar', settings: 'Configurar monitor', quit: 'Desactivar extensión'},
        it: {title: 'Traffico LetoDBf', waiting: 'In attesa di dati', offline: 'LetoDBf non disponibile', off: 'OFF', download: 'Velocità di download', upload: 'Velocità di upload', connections: 'Connessioni', cpu: 'CPU', started: 'Avvio', active: 'attivo da', connectError: 'Connessione al server non riuscita', statsError: 'Statistiche di gestione non disponibili', helperError: 'Impossibile eseguire il programma ausiliario', server: 'Server:', interval: 'Intervallo (secondi):', helper: 'Programma ausiliario:', apply: 'Applica', settings: 'Impostazioni monitor', quit: 'Disattiva estensione'},
        hi: {title: 'LetoDBf ट्रैफ़िक', waiting: 'डेटा की प्रतीक्षा है', offline: 'LetoDBf सेवा बंद है', off: 'बंद', download: 'डाउनलोड दर', upload: 'अपलोड दर', connections: 'कनेक्शन', cpu: 'CPU', started: 'शुरू', active: 'से सक्रिय', connectError: 'सर्वर से कनेक्ट नहीं हो सका', statsError: 'प्रबंधन आँकड़े उपलब्ध नहीं हैं', helperError: 'सहायक प्रोग्राम नहीं चल सका', server: 'सर्वर:', interval: 'अंतराल (सेकंड):', helper: 'सहायक:', apply: 'लागू करें', settings: 'मॉनिटर सेटिंग', quit: 'एक्सटेंशन बंद करें'},
        ru: {title: 'Трафик LetoDBf', waiting: 'Ожидание данных', offline: 'LetoDBf не работает', off: 'НЕТ', download: 'Скорость загрузки', upload: 'Скорость отправки', connections: 'Подключения', cpu: 'ЦП', started: 'Запущен', active: 'работает', connectError: 'Не удалось подключиться к серверу', statsError: 'Статистика управления недоступна', helperError: 'Не удалось запустить вспомогательную программу', server: 'Сервер:', interval: 'Интервал (секунды):', helper: 'Вспомогательная программа:', apply: 'Применить', settings: 'Настройки монитора', quit: 'Отключить расширение'},
        zh: {title: 'LetoDBf 流量', waiting: '正在等待数据', offline: 'LetoDBf 已离线', off: '离线', download: '下载速度', upload: '上传速度', connections: '连接数', cpu: 'CPU', started: '开始时间', active: '已运行', connectError: '无法连接到服务器', statsError: '管理统计信息不可用', helperError: '无法运行辅助程序', server: '服务器：', interval: '间隔（秒）：', helper: '辅助程序：', apply: '应用', settings: '监视器设置', quit: '停用扩展'}
    };
    const catalog = catalogs[language] || catalogs.pt;
    return catalog[key] || catalogs.pt[key] || key;
}

function rateText(kibibytes) {
    if (kibibytes < 1) {
        const bytes = kibibytes * 1024;
        return `${bytes < 10 ? bytes.toFixed(1) : bytes.toFixed(0)} B/s`;
    }
    if (kibibytes < 1024)
        return `${kibibytes.toFixed(1)} KiB/s`;
    return `${(kibibytes / 1024).toFixed(1)} MiB/s`;
}

function elapsedText(seconds) {
    const days = Math.floor(seconds / 86400);
    const hours = Math.floor((seconds % 86400) / 3600);
    const minutes = Math.floor((seconds % 3600) / 60);
    const remainder = seconds % 60;
    const two = value => String(value).padStart(2, '0');
    return `${days ? `${days}d ` : ''}${two(hours)}:${two(minutes)}:${two(remainder)}`;
}

const TrafficGraph = GObject.registerClass(
class TrafficGraph extends St.DrawingArea {
    _init(owner, compact = false) {
        super._init();
        this.set_size(compact ? 58 : 340, compact ? 22 : 175);
        this.x_expand = !compact;
        this.y_expand = !compact;
        this._owner = owner;
        this._compact = compact;
        this.connect('repaint', () => this._drawGraph());
    }

    _drawGraph() {
        const cr = this.get_context();
        const [width, height] = this.get_surface_size();
        cr.setLineWidth(1.3);

        if (!this._owner.online) {
            cr.setSourceRGBA(0.65, 0.12, 0.12, 1);
            cr.arc(8, height / 2, Math.min(5, height / 2 - 1), 0, Math.PI * 2);
            cr.fill();
            cr.setSourceRGB(1, 1, 1);
            cr.moveTo(6, height / 2 - 2);
            cr.lineTo(10, height / 2 + 2);
            cr.moveTo(10, height / 2 - 2);
            cr.lineTo(6, height / 2 + 2);
            cr.stroke();
            cr.setSourceRGB(1, 0.32, 0.32);
            cr.selectFontFace('Sans', 0, 1);
            cr.setFontSize(8);
            cr.moveTo(17, height / 2 + 3);
            cr.showText(tr('off'));
            return;
        }

        if (this._compact) {
            cr.setSourceRGBA(0.6, 0.65, 0.68, 0.45);
            cr.moveTo(0, height - 1);
            cr.lineTo(width, height - 1);
            cr.stroke();
        }

        const downloads = this._owner.downloads;
        const uploads = this._owner.uploads;
        const paddingLeft = this._compact ? 0 : 52;
        const paddingRight = this._compact ? 0 : 5;
        const paddingTop = this._compact ? 1 : 6;
        const paddingBottom = this._compact ? 1 : 5;
        const left = paddingLeft;
        const right = width - paddingRight;
        const top = paddingTop;
        const bottom = height - paddingBottom;
        let maximum = Math.max(0, ...downloads, ...uploads);
        maximum = maximum > 0 ? maximum * 1.1 : 1 / 1024;

        if (!this._compact) {
            cr.selectFontFace('Sans', 0, 0);
            cr.setFontSize(10);
            for (let grid = 0; grid <= 4; grid++) {
                const y = bottom - (bottom - top) * grid / 4;
                cr.setSourceRGBA(0.6, 0.65, 0.68, 0.35);
                cr.moveTo(left, y);
                cr.lineTo(right, y);
                cr.stroke();
                const label = rateText(maximum * grid / 4);
                cr.setSourceRGB(0.82, 0.85, 0.87);
                cr.moveTo(left - 5 - cr.textExtents(label).width, y + 3);
                cr.showText(label);
            }
        }

        const draw = (values, color) => {
            if (values.length < 2)
                return;
            const red = parseInt(color.slice(1, 3), 16) / 255;
            const green = parseInt(color.slice(3, 5), 16) / 255;
            const blue = parseInt(color.slice(5, 7), 16) / 255;
            cr.setSourceRGB(red, green, blue);
            cr.setLineWidth(this._compact ? 1.2 : 1.5);
            values.forEach((value, index) => {
                const x = left + (right - left) * index / (values.length - 1);
                const y = bottom - (bottom - top) * value / maximum;
                if (index === 0)
                    cr.moveTo(x, y);
                else
                    cr.lineTo(x, y);
            });
            cr.stroke();
        };
        draw(downloads, DOWNLOAD_COLOR);
        draw(uploads, UPLOAD_COLOR);
    }
});

const MonitorIndicator = GObject.registerClass(
class MonitorIndicator extends PanelMenu.Button {
    _init(extension) {
        super._init(0.0, tr('title'));
        this._extension = extension;
        this._settings = extension.getSettings();
        this._server = this._settings.get_string('server') || DEFAULT_SERVER;
        this._interval = Math.max(5, this._settings.get_int('interval'));
        this._helper = this._settings.get_string('helper') || 'leto_monitor_query';
        this._startedAt = Date.now();
        this._downloads = [];
        this._uploads = [];
        this._online = false;
        this._downloadRate = 0;
        this._uploadRate = 0;
        this._connections = '--';
        this._cpu = '--';
        this._status = tr('waiting');
        this._previousDownload = -1;
        this._previousUpload = -1;
        this._previousTime = 0;
        this._samples = 0;

        this._compactGraph = new TrafficGraph(this, true);
        this.add_child(this._compactGraph);
        this._compactGraph.connect('notify::mapped', () => this._compactGraph.queue_repaint());

        const title = new PopupMenu.PopupMenuItem(tr('title'), {reactive: false});
        title.label.add_style_class_name('heading');
        this.menu.addMenuItem(title);
        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        this._startedLabel = this._addInfoLabel('');
        this._graph = new TrafficGraph(this, false);
        const graphItem = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
        graphItem.add_child(this._graph);
        this.menu.addMenuItem(graphItem);
        this._downloadLabel = this._addInfoLabel('');
        this._uploadLabel = this._addInfoLabel('');
        this._detailsLabel = this._addInfoLabel('');
        this._statusLabel = this._addInfoLabel(this._status);
        this.menu.addMenuItem(new PopupMenu.PopupSeparatorMenuItem());
        this._addSettingsForm();

        this._settingsChanged = this._settings.connect('changed', () => this._loadSettings());
        this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, this._interval, () => {
            this._query();
            return GLib.SOURCE_CONTINUE;
        });
        this._elapsedTimer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 1, () => {
            this._updateLabels();
            return GLib.SOURCE_CONTINUE;
        });
        this._query();
    }

    get online() { return this._online; }
    get downloads() { return this._downloads; }
    get uploads() { return this._uploads; }

    _addInfoLabel(text) {
        const item = new PopupMenu.PopupMenuItem(text, {reactive: false, can_focus: false});
        item.label.clutter_text.ellipsize = 3;
        this.menu.addMenuItem(item);
        return item.label;
    }

    _addSettingsForm() {
        this._serverEntry = new St.Entry({text: this._server, hint_text: tr('server'), can_focus: true, x_expand: true});
        this._intervalEntry = new St.Entry({text: String(this._interval), hint_text: tr('interval'), can_focus: true, x_expand: true});
        this._helperEntry = new St.Entry({text: this._helper, hint_text: tr('helper'), can_focus: true, x_expand: true});
        for (const entry of [this._serverEntry, this._intervalEntry, this._helperEntry]) {
            const item = new PopupMenu.PopupBaseMenuItem({reactive: false, can_focus: false});
            item.add_child(entry);
            this.menu.addMenuItem(item);
        }
        const apply = new PopupMenu.PopupMenuItem(tr('apply'));
        apply.connect('activate', () => this._saveSettings());
        this.menu.addMenuItem(apply);
    }

    _loadSettings() {
        this._server = this._settings.get_string('server') || DEFAULT_SERVER;
        this._interval = Math.max(5, this._settings.get_int('interval') || DEFAULT_INTERVAL);
        this._helper = this._settings.get_string('helper') || 'leto_monitor_query';
        if (this._serverEntry) {
            this._serverEntry.set_text(this._server);
            this._intervalEntry.set_text(String(this._interval));
            this._helperEntry.set_text(this._helper);
        }
        if (!this._graph)
            return;
        if (this._timer) {
            GLib.source_remove(this._timer);
            this._timer = GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, this._interval, () => {
                this._query();
                return GLib.SOURCE_CONTINUE;
            });
        }
        this._query();
    }

    _saveSettings() {
        const server = this._serverEntry.get_text().trim() || DEFAULT_SERVER;
        const helper = this._helperEntry.get_text().trim() || 'leto_monitor_query';
        const interval = Math.max(5, Math.min(3600, parseInt(this._intervalEntry.get_text(), 10) || DEFAULT_INTERVAL));
        this._settings.set_string('server', server);
        this._settings.set_string('helper', helper);
        this._settings.set_int('interval', interval);
    }

    _query() {
        const argv = [this._helper, this._server, '', '', String(Date.now())];
        try {
            const process = Gio.Subprocess.new(argv, Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
            process.communicate_utf8_async(null, null, (proc, result) => {
                try {
                    const [, stdout, stderr] = proc.communicate_utf8_finish(result);
                    if (!proc.get_successful()) {
                        const detail = (stdout || stderr || '').trim().split('\t');
                        if (detail[0] === 'ERROR' && detail[1] === 'STATS')
                            this._markOffline(tr('statsError'));
                        else if (detail[0] === 'ERROR' && detail[1] === 'CONNECT')
                            this._markOffline(tr('connectError'));
                        else
                            this._markOffline(stderr?.trim() || tr('connectError'));
                        return;
                    }
                    this._parseSample(stdout || '');
                } catch (error) {
                    this._markOffline(`${tr('helperError')}: ${error.message}`);
                }
            });
        } catch (error) {
            this._markOffline(`${tr('helperError')}: ${error.message}`);
        }
    }

    _parseSample(output) {
        const fields = output.trim().split('\t');
        if (fields.length < 5 || fields[0] !== 'OK') {
            const message = fields[1] === 'STATS' ? tr('statsError') : tr('connectError');
            this._markOffline(message);
            return;
        }
        const now = Date.now();
        const downloaded = Number(fields[3]);
        const uploaded = Number(fields[4]);
        this._online = true;
        this._cpu = fields[1];
        this._connections = fields[2];
        if (this._previousTime && now > this._previousTime && downloaded >= this._previousDownload && uploaded >= this._previousUpload) {
            const elapsed = (now - this._previousTime) / 1000;
            this._downloadRate = (downloaded - this._previousDownload) / elapsed / 1024;
            this._uploadRate = (uploaded - this._previousUpload) / elapsed / 1024;
        } else {
            this._downloadRate = 0;
            this._uploadRate = 0;
        }
        this._previousDownload = downloaded;
        this._previousUpload = uploaded;
        this._previousTime = now;
        this._status = `Conectado: ${this._server}`;
        this._downloads.push(this._downloadRate);
        this._uploads.push(this._uploadRate);
        this._downloads = this._downloads.slice(-MAX_SAMPLES);
        this._uploads = this._uploads.slice(-MAX_SAMPLES);
        this._samples++;
        this._updateLabels();
    }

    _markOffline(message) {
        if (this._online) {
            this._downloads = [];
            this._uploads = [];
        }
        this._online = false;
        this._downloadRate = 0;
        this._uploadRate = 0;
        this._connections = '--';
        this._cpu = '--';
        this._previousDownload = -1;
        this._previousUpload = -1;
        this._previousTime = 0;
        this._status = message;
        this._updateLabels();
    }

    _updateLabels() {
        if (!this._graph || !this._compactGraph)
            return;
        const elapsed = Math.floor((Date.now() - this._startedAt) / 1000);
        const started = new Date(this._startedAt).toLocaleString();
        this._startedLabel.set_text(`${tr('started')}: ${started} • ${tr('active')} ${elapsedText(elapsed)}`);
        this._downloadLabel.set_text(`${tr('download')}: ${rateText(this._downloadRate)}`);
        this._uploadLabel.set_text(`${tr('upload')}: ${rateText(this._uploadRate)}`);
        this._detailsLabel.set_text(`${tr('connections')}: ${this._connections}   ${tr('cpu')}: ${this._cpu}%   ${this._samples}`);
        this._statusLabel.set_text(this._status);
        this._compactGraph.queue_repaint();
        this._graph.queue_repaint();
    }

    destroy() {
        if (this._timer)
            GLib.source_remove(this._timer);
        if (this._elapsedTimer)
            GLib.source_remove(this._elapsedTimer);
        if (this._settingsChanged)
            this._settings.disconnect(this._settingsChanged);
        super.destroy();
    }
});

export default class LetoDBfMonitorExtension extends Extension {
    enable() {
        this._indicator = new MonitorIndicator(this);
        Main.panel.addToStatusArea(this.uuid, this._indicator);
    }

    disable() {
        this._indicator?.destroy();
        this._indicator = null;
    }
}
