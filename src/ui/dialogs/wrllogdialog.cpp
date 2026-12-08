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
    m_submitBtn = buttons->addButton("Submit", QDialogButtonBox::AcceptRole);
    m_cancelBtn = buttons->addButton("Cancel", QDialogButtonBox::RejectRole);
    for (QPushButton *button : {m_newBtn, m_submitBtn, m_cancelBtn}) {
        button->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoDefault(false);
    }
    m_submitBtn->setDefault(true);
    layout->addWidget(buttons);

    connect(m_newBtn, &QPushButton::clicked, this, &WrlLogDialog::startNewContact);
    connect(m_submitBtn, &QPushButton::clicked, this, &WrlLogDialog::onSubmit);
    connect(m_cancelBtn, &QPushButton::clicked, this, &WrlLogDialog::reject);
    connect(m_callEdit, &QLineEdit::returnPressed, this, &WrlLogDialog::onSubmit);
    connect(m_client, &WrlClient::submitted, this, &WrlLogDialog::onSubmitted);

    startNewContact();
    setMinimumWidth(420);
}

void WrlLogDialog::readRadio() {
    // What the radio says now. With split on, the contact was made on the transmit side, VFO B.
    const RadioState *radio = m_radioState.data();
    const bool split = radio && radio->splitEnabled();
    m_freqHz = radio ? static_cast<qint64>(split ? radio->vfoB() : radio->vfoA()) : 0;
    m_radioModeText = modeFromRadio(radio);
    m_operatorPicksMode = isDataMode(transmitMode(radio)) && m_radioModeText.isEmpty();
    m_band = bandForSend(m_freqHz);
    m_utc = QDateTime::currentDateTimeUtc();
    m_blocker.clear();
    if (m_freqHz <= 0)
        m_blocker = QStringLiteral("The radio has not reported a frequency. Connect to the K4 first.");
    else if (m_band.isEmpty())
        m_blocker = QStringLiteral("%1 MHz is not in a band WRL recognises.").arg(m_freqHz / 1.0e6, 0, 'f', 6);
    else if (!m_operatorPicksMode && m_radioModeText.isEmpty())
        m_blocker = QStringLiteral("The radio has not reported a mode that can be logged.");

    m_modeLabel->setText(m_radioModeText.isEmpty() ? QStringLiteral("--") : m_radioModeText);
    m_modeLabel->setVisible(!m_operatorPicksMode);
    m_modeCombo->setVisible(m_operatorPicksMode);
    if (m_operatorPicksMode)
        m_modeCombo->setCurrentText(m_rememberedDataMode.isEmpty() ? QStringLiteral("FT8") : m_rememberedDataMode);
    m_freqLabel->setText(m_freqHz > 0 ? QStringLiteral("%1 MHz   %2")
                                            .arg(m_freqHz / 1.0e6, 0, 'f', 6)
                                            .arg(m_band.isEmpty() ? QStringLiteral("--") : m_band)
                                      : QStringLiteral("--"));
    m_utcLabel->setText(m_utc.toString("yyyy-MM-dd HH:mm:ss"));
}

void WrlLogDialog::startNewContact() {
    if (m_sending)
        return;
    // A fresh contact: the radio and clock read again, the typed fields emptied. The logbook stays
    // as picked: a run of contacts usually goes to one logbook.
    readRadio();
    m_callEdit->clear();
    m_noteEdit->clear();
    setSending(false); // unlocks the fields a logged contact locked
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
    if (m_sending || !m_blocker.isEmpty())
        return;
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
