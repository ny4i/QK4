#include "ui/dialogs/logdialog.h"

#include "models/radiostate.h"
#include "network/cloudlogclient.h"
#include "network/qrzclient.h"
#include "network/wrlclient.h"
#include "settings/radiosettings.h"
#include "ui/pages/externalloggerspage.h"
#include "ui/styling/k4styles.h"
#include "utils/bandplan.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QVBoxLayout>

namespace {

// 6 m is a K4 band that BandPlan::bandName leaves out (it names 160-10 m only), and WRL wants a
// band. Anything else outside those bands is not sent: WRL would refuse the band.
QString bandForSend(qint64 freqHz) {
    const QString name = BandPlan::bandName(freqHz);
    if (!name.isEmpty())
        return name;
    if (freqHz >= 50000000 && freqHz <= 54000000)
        return QStringLiteral("6m");
    return QString();
}

// DATA sub-modes as the DT command reports them (RadioState::dataSubMode): 0 DATA-A, 1 AFSK-A,
// 2 FSK-D, 3 PSK-D.
constexpr int kDataSubFsk = 2;
constexpr int kDataSubPsk = 3;

// The mode WRL gets when the radio settles it, else empty. DATA-A and AFSK-A carry audio from a
// program on the computer, so only the operator knows what is on the air (FT8, JS8, RTTY by AFSK,
// ...). FSK-D is RTTY; PSK-D is PSK31 or PSK63 by the data rate (DR: 0 slower, 1 faster). With split
// on, VFO B's mode, sub-mode and rate: the transmit side.
QString modeFromRadio(const RadioState *radio) {
    if (!radio)
        return QString();
    const bool split = radio->splitEnabled();
    switch (LogDialog::transmitMode(radio)) {
    case RadioState::LSB:
    case RadioState::USB:
        return QStringLiteral("SSB");
    case RadioState::CW:
    case RadioState::CW_R:
        return QStringLiteral("CW");
    case RadioState::FM:
        return QStringLiteral("FM");
    case RadioState::AM:
        return QStringLiteral("AM");
    case RadioState::DATA:
    case RadioState::DATA_R: {
        const int subMode = split ? radio->dataSubModeB() : radio->dataSubMode();
        const int rate = split ? radio->dataRateB() : radio->dataRate();
        if (subMode == kDataSubFsk)
            return QStringLiteral("RTTY");
        if (subMode == kDataSubPsk)
            return rate == 1 ? QStringLiteral("PSK63") : QStringLiteral("PSK31");
        return QString();
    }
    default:
        return QString();
    }
}

// Offered only for DATA-A and AFSK-A. Editable, so a mode not listed can be typed.
const QStringList kDataModeChoices = {"FT8", "FT4", "FT2", "JS8", "JTTY", "RTTY", "PSK31", "OLIVIA", "SSTV"};

} // namespace

RadioState::Mode LogDialog::transmitMode(const RadioState *radioState) {
    if (!radioState)
        return RadioState::Unknown;
    return radioState->splitEnabled() ? radioState->modeB() : radioState->mode();
}

bool LogDialog::isDataMode(RadioState::Mode mode) {
    return mode == RadioState::DATA || mode == RadioState::DATA_R;
}

LogDialog::LogDialog(RadioState *radioState, const QString &rememberedDataMode, QWidget *parent)
    : QDialog(parent), m_radioState(radioState), m_rememberedDataMode(rememberedDataMode) {
    setAttribute(Qt::WA_DeleteOnClose);
    // Not modal: it can stay open beside the radio while the operator tunes and works stations.
    setModal(false);
    m_service = RadioSettings::instance()->activeExternalLogger();
    setStyleSheet(QString("QDialog { background-color: %1; }").arg(K4Styles::Colors::Background));
    ExternalLogClient *client = nullptr;
    switch (m_service) {
    case ExternalLog::Service::Wrl:
        setWindowTitle("Log to World Radio League");
        client = m_wrlClient = new WrlClient(this);
        break;
    case ExternalLog::Service::Qrz:
        setWindowTitle("Log to QRZ");
        client = m_qrzClient = new QrzClient(this);
        break;
    case ExternalLog::Service::Cloudlog:
        setWindowTitle("Log to Cloudlog / Wavelog");
        client = m_cloudlogClient = new CloudlogClient(this);
        break;
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow); // Note ends where Submit does
    layout->addLayout(form);

    auto addRow = [&](const QString &label, QWidget *field) {
        auto *labelWidget = new QLabel(label, this);
        labelWidget->setStyleSheet(K4Styles::Dialog::formLabel());
        form->addRow(labelWidget, field);
    };
    auto readOut = [&](const QString &text) {
        auto *label = new QLabel(text, this);
        label->setStyleSheet(K4Styles::Dialog::formValue());
        return label;
    };

    m_callEdit = new QLineEdit(this);
    m_callEdit->setStyleSheet(K4Styles::Dialog::lineEdit());
    m_callEdit->setPlaceholderText("Callsign");
    m_callEdit->setMaxLength(40);
    m_callEdit->setInputMethodHints(Qt::ImhUppercaseOnly | Qt::ImhNoPredictiveText);
    addRow("Callsign", m_callEdit);

    // Digits for most, but also 5NN, 599A or a digital mode's -12.
    auto *rstField = new QWidget(this);
    auto *rstLayout = new QHBoxLayout(rstField);
    rstLayout->setContentsMargins(0, 0, 0, 0);
    auto *rstValidator = new QRegularExpressionValidator(
        QRegularExpression(QStringLiteral("[0-9A-Za-z+-]{0,%1}").arg(ExternalLog::kRstMax)), this);
    const auto addReport = [&](const char *objectName) {
        auto *edit = new QLineEdit(this);
        edit->setObjectName(QLatin1String(objectName));
        edit->setStyleSheet(K4Styles::Dialog::lineEdit());
        edit->setValidator(rstValidator);
        rstLayout->addWidget(edit, 1);
        connect(edit, &QLineEdit::textEdited, this, &LogDialog::dismissLogged);
        return edit;
    };
    m_rstSentEdit = addReport("rstSentEdit");
    auto *rcvdLabel = new QLabel("RST Rcvd", this);
    rcvdLabel->setStyleSheet(K4Styles::Dialog::formLabel());
    rstLayout->addWidget(rcvdLabel);
    m_rstRcvdEdit = addReport("rstRcvdEdit");
    addRow("RST Sent", rstField);

    // The mode as the radio states it, or, in DATA-A and AFSK-A only, a choice (readRadio decides).
    // To log another mode, change it on the radio.
    auto *modeField = new QWidget(this);
    auto *modeLayout = new QHBoxLayout(modeField);
    modeLayout->setContentsMargins(0, 0, 0, 0);
    m_modeLabel = readOut(QString());
    modeLayout->addWidget(m_modeLabel);
    m_modeCombo = new QComboBox(this);
    m_modeCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    m_modeCombo->setEditable(true);
    m_modeCombo->addItems(kDataModeChoices);
    modeLayout->addWidget(m_modeCombo, 1);
    addRow("Mode", modeField);

    m_freqLabel = readOut(QString());
    addRow("Frequency", m_freqLabel);
    m_utcLabel = readOut(QString());
    m_utcLabel->setTextFormat(Qt::RichText); // always: not every marker has a tag to be detected by
    addRow("UTC", m_utcLabel);

    // My grid, from the Station page, shown only when set. A malformed one is shown as not sent
    // rather than sent: WRL would refuse the whole contact over it.
    // Cloudlog takes the call and grid from the station location, so that is shown instead.
    if (m_cloudlogClient) {
        m_stationLabel = readOut(QString());
        addRow("Station", m_stationLabel);
        showStation();
        connect(RadioSettings::instance(), &RadioSettings::externalLoggerSettingsChanged, this,
                &LogDialog::showStation);
    } else {
        m_myGrid = RadioSettings::instance()->gridSquare().trimmed();
    }
    if (!m_myGrid.isEmpty()) {
        addRow("My Grid", readOut(ExternalLog::isValidGrid(m_myGrid)
                                      ? m_myGrid
                                      : QStringLiteral("%1 (not sent: not a valid locator)").arg(m_myGrid)));
    }

    m_noteEdit = new QPlainTextEdit(this);
    m_noteEdit->setPlaceholderText("Note (optional)");
    m_noteEdit->setFixedHeight(64);
    m_noteEdit->setStyleSheet(K4Styles::Dialog::plainTextEdit());
    addRow("Note", m_noteEdit);

    // The logbook shares its row with the buttons. It starts on the External Loggers choice; another
    // pick stays for as long as this dialog is open.
    auto *logbookField = new QWidget(this);
    auto *logbookLayout = new QHBoxLayout(logbookField);
    logbookLayout->setContentsMargins(0, 0, 0, 0);
    if (m_wrlClient) { // a QRZ key opens one logbook, and Cloudlog's station is chosen in Options
        m_logbookCombo = new QComboBox(this);
        m_logbookCombo->setStyleSheet(K4Styles::Dialog::comboBox());
        // A long logbook name must not widen the dialog and push the buttons about.
        m_logbookCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_logbookCombo->setMinimumContentsLength(10);
        ExternalLoggersPage::fillLogbookCombo(m_logbookCombo, RadioSettings::instance()->wrlLogbooks(),
                                              RadioSettings::instance()->wrlLogbookId(),
                                              RadioSettings::instance()->wrlLogbookName());
        logbookLayout->addWidget(m_logbookCombo, 1);
    } else {
        logbookLayout->addStretch(1);
    }
    m_closeBtn = new QPushButton("Close", this);
    m_submitBtn = new QPushButton("Submit", this);
    for (QPushButton *button : {m_closeBtn, m_submitBtn}) {
        button->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoDefault(false);
        logbookLayout->addWidget(button);
    }
    m_submitBtn->setDefault(true);
    addRow(m_logbookCombo ? QStringLiteral("Logbook") : QString(), logbookField);

    // Takes no room until there is something to say (see showStatus).
    m_statusLabel = new QLabel(this);
    m_statusLabel->setStyleSheet(K4Styles::Dialog::statusLabelByState());
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_statusLabel->setVisible(false);
    layout->addWidget(m_statusLabel);

    connect(m_submitBtn, &QPushButton::clicked, this, &LogDialog::onSubmit);
    connect(m_closeBtn, &QPushButton::clicked, this, &LogDialog::reject);
    connect(m_callEdit, &QLineEdit::returnPressed, this, &LogDialog::onSubmit);
    connect(m_callEdit, &QLineEdit::textEdited, this, &LogDialog::dismissLogged);
    m_callEdit->installEventFilter(this); // a click here puts away "(logged)"
    connect(client, &ExternalLogClient::submitted, this, &LogDialog::onSubmitted);

    // Everything that can change the frequency, band or mode this dialog reads (VFO A or B by
    // split, and the DATA sub-mode and rate that name the mode).
    if (m_radioState) {
        for (auto signal : {&RadioState::frequencyChanged, &RadioState::frequencyBChanged}) {
            connect(m_radioState.data(), signal, this, &LogDialog::onRadioChanged);
        }
        for (auto signal : {&RadioState::modeChanged, &RadioState::modeBChanged}) {
            connect(m_radioState.data(), signal, this, &LogDialog::onRadioChanged);
        }
        connect(m_radioState.data(), &RadioState::splitChanged, this, &LogDialog::onRadioChanged);
        for (auto signal : {&RadioState::dataSubModeChanged, &RadioState::dataSubModeBChanged,
                            &RadioState::dataRateChanged, &RadioState::dataRateBChanged}) {
            connect(m_radioState.data(), signal, this, &LogDialog::onRadioChanged);
        }
    }
    m_clock.setInterval(500); // the row shows seconds
    connect(&m_clock, &QTimer::timeout, this, [this] {
        if (m_sending)
            return;
        m_utc = QDateTime::currentDateTimeUtc();
        showTime();
    });

    applyReading(readingFromRadio(), true);
    m_utc = QDateTime::currentDateTimeUtc();
    showTime();
    showRadioStatus();
    m_clock.start();
    m_callEdit->setFocus();
    setMinimumWidth(460);
}

LogDialog::Reading LogDialog::readingFromRadio() const {
    // What the radio says now. With split on, the contact is made on the transmit side, VFO B.
    const RadioState *radio = m_radioState.data();
    const bool split = radio && radio->splitEnabled();
    Reading r;
    r.freqHz = radio ? static_cast<qint64>(split ? radio->vfoB() : radio->vfoA()) : 0;
    r.modeText = modeFromRadio(radio);
    r.operatorPicksMode = isDataMode(transmitMode(radio)) && r.modeText.isEmpty();
    r.band = bandForSend(r.freqHz);
    if (r.freqHz <= 0)
        r.blocker = QStringLiteral("The radio has not reported a frequency. Connect to the K4 first.");
    else if (r.band.isEmpty())
        r.blocker = QStringLiteral("%1 MHz is not in a band %2 recognises.")
                        .arg(r.freqHz / 1.0e6, 0, 'f', 6)
                        .arg(ExternalLog::serviceName(m_service));
    else if (!r.operatorPicksMode && r.modeText.isEmpty())
        r.blocker = QStringLiteral("The radio has not reported a mode that can be logged.");
    return r;
}

void LogDialog::showDefaultReports(const Reading &r, bool newContact) {
    QString rst = m_defaultRst; // kept while the radio reports no mode that can be logged
    if (r.operatorPicksMode)
        rst = QStringLiteral("599");
    else if (!r.modeText.isEmpty()) {
        const bool phone = r.modeText == QLatin1String("SSB") || r.modeText == QLatin1String("AM") ||
                           r.modeText == QLatin1String("FM");
        rst = phone ? QStringLiteral("59") : QStringLiteral("599");
    }
    if (!newContact && rst == m_defaultRst)
        return;
    m_defaultRst = rst;
    m_rstSentEdit->setText(rst);
    m_rstRcvdEdit->setText(rst);
}

void LogDialog::applyReading(const Reading &r, bool newContact) {
    showDefaultReports(r, newContact);
    const bool wasPicking = m_operatorPicksMode;
    m_freqHz = r.freqHz;
    m_radioModeText = r.modeText;
    m_operatorPicksMode = r.operatorPicksMode;
    m_band = r.band;
    m_blocker = r.blocker;

    m_modeLabel->setText(m_radioModeText.isEmpty() ? QStringLiteral("--") : m_radioModeText);
    m_modeLabel->setVisible(!m_operatorPicksMode);
    m_modeCombo->setVisible(m_operatorPicksMode);
    // WHY not every time: while live this runs on every radio change, and the operator may have
    // chosen FT4 before typing a call. Only a fresh entry into DATA-A / AFSK-A, or the next contact, resets it.
    if (m_operatorPicksMode && (newContact || !wasPicking))
        m_modeCombo->setCurrentText(m_rememberedDataMode.isEmpty() ? QStringLiteral("FT8") : m_rememberedDataMode);
    m_freqLabel->setText(m_freqHz > 0 ? QStringLiteral("%1 MHz   %2")
                                            .arg(m_freqHz / 1.0e6, 0, 'f', 6)
                                            .arg(m_band.isEmpty() ? QStringLiteral("--") : m_band)
                                      : QStringLiteral("--"));
    showTime();
    m_submitBtn->setEnabled(!m_sending && m_blocker.isEmpty());
}

void LogDialog::showTime() {
    // WHY the marker: it is the whole confirmation that a contact went to WRL, in place of a status
    // line. The time beside it is the clock, still running. No marker while idle: the ticking
    // seconds already show it's live.
    QString marker;
    if (m_sending)
        marker = QStringLiteral("(sending)");
    else if (m_showLogged)
        marker = QStringLiteral("<span style=\"color:%1\">(logged)</span>").arg(K4Styles::Colors::StatusGreen);
    m_utcLabel->setText(QStringLiteral("%1&nbsp;&nbsp;&nbsp;%2").arg(m_utc.toString("yyyy-MM-dd HH:mm:ss"), marker));
}

void LogDialog::showStation() {
    const QString name = RadioSettings::instance()->cloudlogStationName();
    m_stationLabel->setText(name.isEmpty() ? QStringLiteral("--") : name);
}

void LogDialog::showRadioStatus() {
    if (m_blocker.isEmpty())
        showStatus(QString(), K4Styles::Dialog::StatusIdle);
    else
        showStatus(m_blocker, "");
}

void LogDialog::onRadioChanged() {
    if (m_sending)
        return;
    // The frequency, band and mode shown and sent are the radio's. A blocker is shown as the radio
    // is now (tuning across a band edge flashes it, and clears when the radio is back).
    applyReading(readingFromRadio(), false);
    showRadioStatus();
}

bool LogDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_callEdit && event->type() == QEvent::MouseButtonPress)
        dismissLogged();
    return QDialog::eventFilter(watched, event);
}

void LogDialog::dismissLogged() {
    if (!m_showLogged)
        return;
    m_showLogged = false; // the next contact has begun
    showTime();
}

void LogDialog::setRememberedDataMode(const QString &mode) {
    m_rememberedDataMode = mode;
}

void LogDialog::reject() {
    // A request is on its way. Closing now would drop the answer, and with it whether the contact
    // was logged.
    if (m_sending)
        return;
    QDialog::reject();
}

void LogDialog::showStatus(const QString &text, const char *state) {
    const bool show = !text.isEmpty();
    const bool changed = show == m_statusLabel->isHidden();
    m_statusLabel->setText(text);
    K4Styles::setStyleState(m_statusLabel, K4Styles::StateProperty, QString::fromLatin1(state));
    m_statusLabel->setVisible(show);
    // The dialog grows for a message and gives the height back; the width is left as it is.
    if (changed && isVisible()) {
        layout()->activate();
        resize(width(), layout()->totalHeightForWidth(width()));
    }
}

void LogDialog::setSending(bool sending) {
    m_sending = sending;
    m_callEdit->setEnabled(!sending);
    m_rstSentEdit->setEnabled(!sending);
    m_rstRcvdEdit->setEnabled(!sending);
    m_modeCombo->setEnabled(!sending);
    if (m_logbookCombo)
        m_logbookCombo->setEnabled(!sending);
    m_noteEdit->setEnabled(!sending);
    m_submitBtn->setEnabled(!sending && m_blocker.isEmpty());
    m_closeBtn->setEnabled(!sending);
}

void LogDialog::onSubmit() {
    if (m_sending)
        return;
    // The contact is what the radio and clock say at this instant.
    m_showLogged = false;
    m_utc = QDateTime::currentDateTimeUtc();
    applyReading(readingFromRadio(), false);
    if (!m_blocker.isEmpty())
        return;
    ExternalLog::Contact contact;
    contact.call = m_callEdit->text();
    contact.note = m_noteEdit->toPlainText();
    contact.freqHz = m_freqHz;
    contact.band = m_band;
    contact.mode = m_operatorPicksMode ? m_modeCombo->currentText() : m_radioModeText;
    contact.rstSent = m_rstSentEdit->text();
    contact.rstRcvd = m_rstRcvdEdit->text();
    contact.utc = m_utc;
    contact.stationCall = RadioSettings::instance()->callSign();
    contact.myGrid = m_myGrid;

    // The operator's data mode is offered again until the radio leaves DATA (MainWindow forgets it).
    if (m_operatorPicksMode && !contact.mode.trimmed().isEmpty()) {
        m_rememberedDataMode = contact.mode.trimmed().toUpper(); // the next contact here offers it too
        emit dataModeSubmitted(m_rememberedDataMode);
    }

    setSending(true);
    showStatus(QString(), K4Styles::Dialog::StatusIdle);
    showTime(); // "(sending)", the time stopped at what is being sent
    const RadioSettings *settings = RadioSettings::instance();
    switch (m_service) {
    case ExternalLog::Service::Wrl:
        m_wrlClient->submit(settings->wrlApiKey(), m_logbookCombo->currentData().toString(), contact);
        break;
    case ExternalLog::Service::Qrz:
        m_qrzClient->submit(settings->qrzApiKey(), contact);
        break;
    case ExternalLog::Service::Cloudlog:
        m_cloudlogClient->submit(
            {settings->cloudlogAddress(), settings->cloudlogAllowHttp(), settings->cloudlogApiKey()},
            settings->cloudlogStationId(), contact);
        break;
    }
}

void LogDialog::onSubmitted(const ExternalLog::Result &result) {
    setSending(false);
    const bool logged = result.outcome == ExternalLog::Outcome::Logged && !result.duplicate;
    if (logged) {
        // Nothing is kept here. The logbook stays as picked: a run of contacts usually goes to one.
        m_callEdit->clear();
        m_noteEdit->clear();
        m_showLogged = true;
        m_callEdit->setFocus();
    }
    m_utc = QDateTime::currentDateTimeUtc();
    applyReading(readingFromRadio(), logged); // the next contact is offered the remembered data mode
    if (logged) {
        showRadioStatus();
        return;
    }
    // A duplicate logged nothing new, so the operator may correct the call (or the logbook) and send
    // again. Not logged, or not known to be: the same, with the reason shown as a problem.
    showStatus(result.message, result.duplicate ? K4Styles::Dialog::StatusIdle : "");
}
