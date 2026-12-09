#include "ui/dialogs/wrllogdialog.h"

#include "models/radiostate.h"
#include "network/wrlclient.h"
#include "settings/radiosettings.h"
#include "ui/pages/externalloggerspage.h"
#include "ui/styling/k4styles.h"
#include "utils/bandplan.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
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
    switch (WrlLogDialog::transmitMode(radio)) {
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

RadioState::Mode WrlLogDialog::transmitMode(const RadioState *radioState) {
    if (!radioState)
        return RadioState::Unknown;
    return radioState->splitEnabled() ? radioState->modeB() : radioState->mode();
}

bool WrlLogDialog::isDataMode(RadioState::Mode mode) {
    return mode == RadioState::DATA || mode == RadioState::DATA_R;
}

WrlLogDialog::WrlLogDialog(RadioState *radioState, const QString &rememberedDataMode, QWidget *parent)
    : QDialog(parent), m_radioState(radioState), m_rememberedDataMode(rememberedDataMode) {
    setAttribute(Qt::WA_DeleteOnClose);
    // Not modal: it can stay open beside the radio while the operator tunes and works stations.
    setModal(false);
    setWindowTitle("Log to World Radio League");
    setStyleSheet(QString("QDialog { background-color: %1; }").arg(K4Styles::Colors::Background));
    m_client = new WrlClient(this);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    auto *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight);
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

    // The mode as the radio states it, or, in DATA-A and AFSK-A only, a choice (readRadio decides).
    // To log another mode, change it on the radio and press New.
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

    // Starts on the External Loggers choice; another pick applies to this contact only.
    m_logbookCombo = new QComboBox(this);
    m_logbookCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    ExternalLoggersPage::fillLogbookCombo(m_logbookCombo, RadioSettings::instance()->wrlLogbooks(),
                                          RadioSettings::instance()->wrlLogbookId(),
                                          RadioSettings::instance()->wrlLogbookName());
    addRow("Logbook", m_logbookCombo);

    m_noteEdit = new QPlainTextEdit(this);
    m_noteEdit->setPlaceholderText("Note (optional)");
    m_noteEdit->setFixedHeight(64);
    m_noteEdit->setStyleSheet(K4Styles::Dialog::plainTextEdit());
    addRow("Note", m_noteEdit);

    m_freqLabel = readOut(QString());
    addRow("Frequency", m_freqLabel);
    m_utcLabel = readOut(QString());
    addRow("UTC", m_utcLabel);

    // My grid, from the Station page, shown only when set. A malformed one is shown as not sent
    // rather than sent: WRL would refuse the whole contact over it.
    m_myGrid = RadioSettings::instance()->gridSquare().trimmed();
    if (!m_myGrid.isEmpty()) {
        addRow("My Grid", readOut(Wrl::isValidGrid(m_myGrid)
                                      ? m_myGrid
                                      : QStringLiteral("%1 (not sent: not a valid locator)").arg(m_myGrid)));
    }

    m_statusLabel = new QLabel(this);
    m_statusLabel->setStyleSheet(K4Styles::Dialog::statusLabelByState());
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setMinimumHeight(40);
    m_statusLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(m_statusLabel);

    auto *buttons = new QDialogButtonBox(this);
    m_newBtn = buttons->addButton("New", QDialogButtonBox::ResetRole);
    m_updateBtn = buttons->addButton("Update", QDialogButtonBox::ActionRole);
    m_updateBtn->setToolTip("Take the radio's frequency, mode and the time now; keeps the callsign and note");
    m_updateBtn->setVisible(false); // only while locked and the radio has moved
    m_submitBtn = buttons->addButton("Submit", QDialogButtonBox::AcceptRole);
    m_cancelBtn = buttons->addButton("Cancel", QDialogButtonBox::RejectRole);
    for (QPushButton *button : {m_newBtn, m_updateBtn, m_submitBtn, m_cancelBtn}) {
        button->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoDefault(false);
    }
    m_submitBtn->setDefault(true);
    layout->addWidget(buttons);

    connect(m_newBtn, &QPushButton::clicked, this, &WrlLogDialog::startNewContact);
    connect(m_updateBtn, &QPushButton::clicked, this, &WrlLogDialog::onUpdateClicked);
    connect(m_submitBtn, &QPushButton::clicked, this, &WrlLogDialog::onSubmit);
    connect(m_cancelBtn, &QPushButton::clicked, this, &WrlLogDialog::reject);
    connect(m_callEdit, &QLineEdit::returnPressed, this, &WrlLogDialog::onSubmit);
    connect(m_callEdit, &QLineEdit::textEdited, this, &WrlLogDialog::onCallEdited);
    connect(m_client, &WrlClient::submitted, this, &WrlLogDialog::onSubmitted);

    // Everything that can change the frequency, band or mode this dialog reads (VFO A or B by
    // split, and the DATA sub-mode and rate that name the mode).
    if (m_radioState) {
        for (auto signal : {&RadioState::frequencyChanged, &RadioState::frequencyBChanged}) {
            connect(m_radioState.data(), signal, this, &WrlLogDialog::onRadioChanged);
        }
        for (auto signal : {&RadioState::modeChanged, &RadioState::modeBChanged}) {
            connect(m_radioState.data(), signal, this, &WrlLogDialog::onRadioChanged);
        }
        connect(m_radioState.data(), &RadioState::splitChanged, this, &WrlLogDialog::onRadioChanged);
        for (auto signal : {&RadioState::dataSubModeChanged, &RadioState::dataSubModeBChanged,
                            &RadioState::dataRateChanged, &RadioState::dataRateBChanged}) {
            connect(m_radioState.data(), signal, this, &WrlLogDialog::onRadioChanged);
        }
    }
    m_clock.setInterval(500); // the row shows seconds
    connect(&m_clock, &QTimer::timeout, this, [this] {
        if (m_state != State::Live)
            return;
        m_utc = QDateTime::currentDateTimeUtc();
        showTime();
    });

    startNewContact();
    setMinimumWidth(420);
}

WrlLogDialog::Reading WrlLogDialog::readingFromRadio() const {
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
        r.blocker = QStringLiteral("%1 MHz is not in a band WRL recognises.").arg(r.freqHz / 1.0e6, 0, 'f', 6);
    else if (!r.operatorPicksMode && r.modeText.isEmpty())
        r.blocker = QStringLiteral("The radio has not reported a mode that can be logged.");
    return r;
}

void WrlLogDialog::applyReading(const Reading &r, bool resetModeChoice) {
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
    // chosen FT4 before typing a call. Only a fresh entry into DATA-A / AFSK-A, or New, resets it.
    if (m_operatorPicksMode && (resetModeChoice || !wasPicking))
        m_modeCombo->setCurrentText(m_rememberedDataMode.isEmpty() ? QStringLiteral("FT8") : m_rememberedDataMode);
    m_freqLabel->setText(m_freqHz > 0 ? QStringLiteral("%1 MHz   %2")
                                            .arg(m_freqHz / 1.0e6, 0, 'f', 6)
                                            .arg(m_band.isEmpty() ? QStringLiteral("--") : m_band)
                                      : QStringLiteral("--"));
    showTime();
    m_submitBtn->setEnabled(!m_sending && m_state != State::Done && m_blocker.isEmpty());
}

void WrlLogDialog::showTime() {
    // WHY the marker: this row used to look like a clock and was a frozen snapshot, so two windows
    // disagreed and nothing said why. It now says whether it is following the clock.
    const char *marker = m_state == State::Live ? "live" : m_state == State::Locked ? "locked" : "logged";
    m_utcLabel->setText(QStringLiteral("%1   (%2)").arg(m_utc.toString("yyyy-MM-dd HH:mm:ss"), marker));
}

bool WrlLogDialog::drifted(const Reading &now) const {
    if (now.band != m_band || now.operatorPicksMode != m_operatorPicksMode)
        return true;
    return !m_operatorPicksMode && now.modeText != m_radioModeText;
}

void WrlLogDialog::goLive() {
    m_state = State::Live;
    m_drifted = false;
    m_driftConfirmed = false;
    m_updateBtn->setVisible(false);
    m_utc = QDateTime::currentDateTimeUtc();
    applyReading(readingFromRadio(), false);
    m_clock.start();
}

void WrlLogDialog::lockContact() {
    // The values at the moment the operator starts the contact, not what was on screen a second ago.
    m_clock.stop();
    m_utc = QDateTime::currentDateTimeUtc();
    m_state = State::Locked;
    applyReading(readingFromRadio(), false);
    m_drifted = false;
    m_driftConfirmed = false;
}

void WrlLogDialog::onCallEdited(const QString &text) {
    if (m_sending)
        return;
    if (m_state == State::Live && !text.isEmpty()) {
        lockContact();
    } else if (m_state == State::Locked && text.isEmpty()) {
        goLive(); // the call was taken back out: nothing is committed
        if (m_blocker.isEmpty())
            showStatus(QString(), K4Styles::Dialog::StatusIdle);
        else
            showStatus(m_blocker, "");
    }
}

void WrlLogDialog::onRadioChanged() {
    if (m_sending || m_state == State::Done)
        return;
    if (m_state == State::Locked) {
        checkDrift();
        return;
    }
    // Live: the frequency, band and mode shown and sent are the radio's. A blocker is shown as the
    // radio is now (tuning across a band edge flashes it, and clears when the radio is back).
    applyReading(readingFromRadio(), false);
    if (m_blocker.isEmpty())
        showStatus(QString(), K4Styles::Dialog::StatusIdle);
    else
        showStatus(m_blocker, "");
}

void WrlLogDialog::checkDrift() {
    const Reading now = readingFromRadio();
    const bool moved = drifted(now);
    if (moved != m_drifted)
        m_driftConfirmed = false;
    m_drifted = moved;
    m_updateBtn->setVisible(moved);
    if (moved) {
        const QString modeNow = now.operatorPicksMode ? QStringLiteral("DATA")
                                                      : (now.modeText.isEmpty() ? QStringLiteral("--") : now.modeText);
        const QString modeHere = m_operatorPicksMode
                                     ? m_modeCombo->currentText()
                                     : (m_radioModeText.isEmpty() ? QStringLiteral("--") : m_radioModeText);
        showStatus(QStringLiteral("The radio is now on %1 MHz (%2, %3). This contact is locked at %4 MHz (%5, %6). "
                                  "Update takes the radio's values.")
                           .arg(now.freqHz / 1.0e6, 0, 'f', 6)
                           .arg(now.band.isEmpty() ? QStringLiteral("--") : now.band, modeNow)
                           .arg(m_freqHz / 1.0e6, 0, 'f', 6)
                           .arg(m_band.isEmpty() ? QStringLiteral("--") : m_band, modeHere) +
                       (m_driftConfirmed ? QStringLiteral(" Press Submit again to log it as locked.") : QString()),
                   "");
    } else {
        showStatus(QString(), K4Styles::Dialog::StatusIdle); // the radio came back
    }
}

void WrlLogDialog::onUpdateClicked() {
    if (m_sending || m_state != State::Locked)
        return;
    // Call and note are the operator's and stay. The radio and clock are read again; locked still,
    // now at this moment.
    m_utc = QDateTime::currentDateTimeUtc();
    applyReading(readingFromRadio(), false);
    m_drifted = false;
    m_driftConfirmed = false;
    m_updateBtn->setVisible(false);
    if (m_blocker.isEmpty())
        showStatus(QString(), K4Styles::Dialog::StatusIdle);
    else
        showStatus(m_blocker, "");
    m_callEdit->setFocus();
}

void WrlLogDialog::startNewContact() {
    if (m_sending)
        return;
    // A fresh contact: the typed fields emptied, the radio and clock followed again. The logbook
    // stays as picked: a run of contacts usually goes to one logbook.
    m_callEdit->clear();
    m_noteEdit->clear();
    setSending(false); // unlocks the fields a logged contact locked
    goLive();
    applyReading(readingFromRadio(), true); // New offers the remembered data mode again
    m_cancelBtn->setText("Cancel");
    K4Styles::setSelected(m_newBtn, false);
    m_submitBtn->setDefault(true); // Enter submits again
    if (m_blocker.isEmpty())
        showStatus(QString(), K4Styles::Dialog::StatusIdle);
    else
        showStatus(m_blocker, "");
    m_callEdit->setFocus();
}

void WrlLogDialog::setRememberedDataMode(const QString &mode) {
    m_rememberedDataMode = mode;
}

void WrlLogDialog::reject() {
    // A request is on its way. Closing now would drop the answer, and with it whether the contact
    // was logged.
    if (m_sending)
        return;
    QDialog::reject();
}

void WrlLogDialog::showStatus(const QString &text, const char *state) {
    m_statusLabel->setText(text);
    K4Styles::setStyleState(m_statusLabel, K4Styles::StateProperty, QString::fromLatin1(state));
}

void WrlLogDialog::setSending(bool sending) {
    m_sending = sending;
    m_callEdit->setEnabled(!sending);
    m_modeCombo->setEnabled(!sending);
    m_logbookCombo->setEnabled(!sending);
    m_noteEdit->setEnabled(!sending);
    m_submitBtn->setEnabled(!sending && m_blocker.isEmpty());
    m_newBtn->setEnabled(!sending);
    m_cancelBtn->setEnabled(!sending);
}

void WrlLogDialog::onSubmit() {
    if (m_sending || m_state == State::Done)
        return;
    if (m_state == State::Live) {
        // Submitted without ever typing a call (Enter, or an empty form): read it all once more so
        // what is validated is what the radio and clock say this instant.
        m_utc = QDateTime::currentDateTimeUtc();
        applyReading(readingFromRadio(), false);
    }
    if (!m_blocker.isEmpty())
        return;
    // Locked, and the radio has moved off the locked band or mode: do not send it silently. The
    // first press explains and arms; a second press sends what is shown, Update takes the radio's.
    if (m_state == State::Locked) {
        checkDrift();
        if (m_drifted && !m_driftConfirmed) {
            m_driftConfirmed = true;
            checkDrift(); // shows the warning again, now with the second-press hint
            return;
        }
    }
    Wrl::Contact contact;
    contact.call = m_callEdit->text();
    contact.note = m_noteEdit->toPlainText();
    contact.freqHz = m_freqHz;
    contact.band = m_band;
    contact.mode = m_operatorPicksMode ? m_modeCombo->currentText() : m_radioModeText;
    contact.utc = m_utc;
    contact.stationCall = RadioSettings::instance()->callSign();
    contact.myGrid = m_myGrid;

    // The operator's data mode is offered again until the radio leaves DATA (MainWindow forgets it).
    if (m_operatorPicksMode && !contact.mode.trimmed().isEmpty()) {
        m_rememberedDataMode = contact.mode.trimmed().toUpper(); // New in this dialog offers it too
        emit dataModeSubmitted(m_rememberedDataMode);
    }

    setSending(true);
    showStatus("Sending...", K4Styles::Dialog::StatusIdle);
    m_client->submit(RadioSettings::instance()->wrlApiKey(), m_logbookCombo->currentData().toString(), contact);
}

void WrlLogDialog::onSubmitted(const Wrl::Result &result) {
    setSending(false);
    if (result.outcome == Wrl::Outcome::Logged && !result.duplicate) {
        // Done: nothing is kept here. The fields stay as sent, read-only; the way on is New or Close.
        m_state = State::Done;
        m_clock.stop();
        m_drifted = false;
        m_updateBtn->setVisible(false);
        showTime();
        m_callEdit->setEnabled(false);
        m_modeCombo->setEnabled(false);
        m_logbookCombo->setEnabled(false);
        m_noteEdit->setEnabled(false);
        m_submitBtn->setEnabled(false);
        m_cancelBtn->setText("Close");
        K4Styles::setSelected(m_newBtn, true); // the way on to the next contact
        m_newBtn->setDefault(true);            // so Enter starts it
        m_newBtn->setFocus();
        showStatus(result.message, K4Styles::Dialog::StatusOk);
        return;
    }
    // A duplicate logged nothing new, so the operator may correct the call (or the logbook) and send
    // again. Not logged, or not known to be: the same, with the reason shown as a problem.
    showStatus(result.message, result.duplicate ? K4Styles::Dialog::StatusIdle : "");
}
