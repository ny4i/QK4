#include "ui/dialogs/wrllogdialog.h"

#include "models/radiostate.h"
#include "network/wrlclient.h"
#include "settings/radiosettings.h"
#include "ui/styling/k4styles.h"
#include "utils/bandplan.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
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

// The mode WRL gets, from what the K4 reports. The K4's DATA modes carry no ADIF mode (DATA-A,
// AFSK, FSK and PSK are how the radio is fed, not what is on the air), so the operator names it.
QString modeFromRadio(int mode) {
    switch (mode) {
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
    case RadioState::DATA_R:
        return QStringLiteral("FT8");
    default:
        return QString();
    }
}

const QStringList kModeChoices = {"SSB", "CW", "FM", "AM", "FT8", "FT4", "JS8", "RTTY", "PSK31", "OLIVIA", "SSTV"};

} // namespace

WrlLogDialog::WrlLogDialog(RadioState *radioState, QWidget *parent) : QDialog(parent) {
    setAttribute(Qt::WA_DeleteOnClose);
    setModal(true);
    setWindowTitle("Log to World Radio League");
    setStyleSheet(QString("QDialog { background-color: %1; }").arg(K4Styles::Colors::Background));
    m_client = new WrlClient(this);

    // What the radio says now. With split on, the contact was made on the transmit side, VFO B.
    const bool split = radioState && radioState->splitEnabled();
    m_freqHz = radioState ? static_cast<qint64>(split ? radioState->vfoB() : radioState->vfoA()) : 0;
    const int radioMode = radioState ? (split ? radioState->modeB() : radioState->mode()) : RadioState::Unknown;
    m_band = bandForSend(m_freqHz);
    m_utc = QDateTime::currentDateTimeUtc();
    if (m_freqHz <= 0)
        m_blocker = QStringLiteral("The radio has not reported a frequency. Connect to the K4 first.");
    else if (m_band.isEmpty())
        m_blocker = QStringLiteral("%1 MHz is not in a band WRL recognises.").arg(m_freqHz / 1.0e6, 0, 'f', 6);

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

    m_modeCombo = new QComboBox(this);
    m_modeCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    m_modeCombo->setEditable(true);
    m_modeCombo->addItems(kModeChoices);
    const QString radioModeText = modeFromRadio(radioMode);
    m_modeCombo->setCurrentText(radioModeText);
    addRow("Mode", m_modeCombo);

    m_noteEdit = new QPlainTextEdit(this);
    m_noteEdit->setPlaceholderText("Note (optional)");
    m_noteEdit->setFixedHeight(64);
    m_noteEdit->setStyleSheet(K4Styles::Dialog::lineEdit());
    addRow("Note", m_noteEdit);

    addRow("Frequency", readOut(m_freqHz > 0 ? QStringLiteral("%1 MHz   %2")
                                                   .arg(m_freqHz / 1.0e6, 0, 'f', 6)
                                                   .arg(m_band.isEmpty() ? QStringLiteral("--") : m_band)
                                             : QStringLiteral("--")));
    addRow("UTC", readOut(m_utc.toString("yyyy-MM-dd HH:mm:ss")));

    m_statusLabel = new QLabel(this);
    m_statusLabel->setStyleSheet(K4Styles::Dialog::statusLabelByState());
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setMinimumHeight(40);
    m_statusLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(m_statusLabel);

    auto *buttons = new QDialogButtonBox(this);
    m_submitBtn = buttons->addButton("Submit", QDialogButtonBox::AcceptRole);
    m_cancelBtn = buttons->addButton("Cancel", QDialogButtonBox::RejectRole);
    for (QPushButton *button : {m_submitBtn, m_cancelBtn}) {
        button->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
        button->setCursor(Qt::PointingHandCursor);
        button->setAutoDefault(false);
    }
    m_submitBtn->setDefault(true);
    layout->addWidget(buttons);

    connect(m_submitBtn, &QPushButton::clicked, this, &WrlLogDialog::onSubmit);
    connect(m_cancelBtn, &QPushButton::clicked, this, &WrlLogDialog::reject);
    connect(m_callEdit, &QLineEdit::returnPressed, this, &WrlLogDialog::onSubmit);
    connect(m_client, &WrlClient::submitted, this, &WrlLogDialog::onSubmitted);

    if (!m_blocker.isEmpty()) {
        m_submitBtn->setEnabled(false);
        showStatus(m_blocker, "");
    } else {
        showStatus(QString(), K4Styles::Dialog::StatusIdle);
    }
    m_callEdit->setFocus();
    setMinimumWidth(420);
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
    m_noteEdit->setEnabled(!sending);
    m_submitBtn->setEnabled(!sending && m_blocker.isEmpty());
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
    contact.mode = m_modeCombo->currentText();
    contact.utc = m_utc;
    contact.stationCall = RadioSettings::instance()->callSign();

    setSending(true);
    showStatus("Sending...", K4Styles::Dialog::StatusIdle);
    m_client->submit(RadioSettings::instance()->wrlApiKey(), RadioSettings::instance()->wrlLogbookId(), contact);
}

void WrlLogDialog::onSubmitted(const Wrl::Result &result) {
    setSending(false);
    if (result.outcome == Wrl::Outcome::Logged) {
        // Done: nothing is kept here. The fields stay as sent, read-only, and the only way on is Close.
        m_callEdit->setEnabled(false);
        m_modeCombo->setEnabled(false);
        m_noteEdit->setEnabled(false);
        m_submitBtn->setEnabled(false);
        m_cancelBtn->setText("Close");
        showStatus(result.message, K4Styles::Dialog::StatusOk);
        return;
    }
    // Not logged, or not known to be: keep what was typed, say why, leave Submit available.
    showStatus(result.message, "");
}
