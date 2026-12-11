#include "ui/pages/externalloggerspage.h"

#include "network/qrzclient.h"
#include "network/wrlclient.h"
#include "settings/radiosettings.h"
#include "ui/pages/optionspagelayout.h"
#include "ui/styling/k4styles.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QHBoxLayout>
#include <QPushButton>
#include <QButtonGroup>
#include <QVBoxLayout>

#include <algorithm>

namespace {
const QString kDefaultLogbookText = QStringLiteral("Account default");
}

ExternalLoggersPage::ExternalLoggersPage(QWidget *parent) : QWidget(parent) {
    namespace D = K4Styles::Dimensions;
    RadioSettings *settings = RadioSettings::instance();
    m_client = new WrlClient(this);
    m_qrzClient = new QrzClient(this);

    auto *layout = OptionsPageLayout::createPage(this);
    OptionsPageLayout::addTitle(layout, this, "External Loggers");

    // One logger is active at a time; the radio buttons choose which frame is shown.
    auto *choiceRow = new QHBoxLayout();
    m_wrlRadio = new QPushButton("World Radio League", this);
    m_qrzRadio = new QPushButton("QRZ Logbook", this);
    auto *group = new QButtonGroup(this); // exclusive: one logger is active
    for (QPushButton *radio : {m_wrlRadio, m_qrzRadio}) {
        radio->setCheckable(true);
        radio->setCursor(Qt::PointingHandCursor);
        radio->setStyleSheet(K4Styles::radioButton());
        group->addButton(radio);
        choiceRow->addWidget(radio);
    }
    choiceRow->addStretch();
    layout->addLayout(choiceRow);
    const bool qrzActive = settings->activeExternalLogger() == ExternalLog::Service::Qrz;
    m_wrlRadio->setChecked(!qrzActive);
    m_qrzRadio->setChecked(qrzActive);

    m_wrlFrame = new QWidget(this);
    auto *wrlLayout = new QVBoxLayout(m_wrlFrame);
    wrlLayout->setContentsMargins(0, 0, 0, 0);
    auto *form = OptionsPageLayout::addForm(wrlLayout);
    layout->addWidget(m_wrlFrame);

    OptionsPageLayout::addSection(form, this, "World Radio League");

    m_enabledCheck = new QCheckBox("Enable World Radio League", this);
    m_enabledCheck->setStyleSheet(K4Styles::Dialog::checkBox());
    m_enabledCheck->setChecked(settings->wrlEnabled());
    form->addRow(QString(), m_enabledCheck);
    OptionsPageLayout::addFieldHelp(
        form, this,
        "Adds a LOG key to the bottom bar. It sends one contact at a time: the "
        "callsign and note you type, with the frequency, mode and UTC time from the radio.");

    m_apiKeyEdit = new QLineEdit(this);
    m_apiKeyEdit->setStyleSheet(K4Styles::Dialog::lineEdit());
    m_apiKeyEdit->setEchoMode(QLineEdit::Password);
    m_apiKeyEdit->setPlaceholderText("Developer API key");
    m_apiKeyEdit->setText(settings->wrlApiKey());
    OptionsPageLayout::capWidth(m_apiKeyEdit, D::OptionsFieldMaxWidth);
    OptionsPageLayout::addRow(form, this, "API Key", m_apiKeyEdit);
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Create it on worldradioleague.com under Integrations > Developer API. It is "
                                    "stored on this computer only lightly obfuscated, not encrypted.");

    m_validateBtn = new QPushButton("Validate", this);
    m_validateBtn->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
    m_validateBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_validateBtn->setCursor(Qt::PointingHandCursor);
    form->addRow(QString(), m_validateBtn);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setStyleSheet(K4Styles::Dialog::statusLabelByState());
    m_statusLabel->setWordWrap(true);
    // WHY: a wrapped label prefers a narrow width, and in this form a Preferred field stays there, so
    // "API key accepted. N logbook(s) available." broke into lines the row did not grow to hold (seen
    // on macOS). Expanding takes the field column as helpText() does; editing the existing policy
    // keeps the height-for-width that wrapping set, which capWidth()'s setSizePolicy(h, v) would drop.
    QSizePolicy statusPolicy = m_statusLabel->sizePolicy();
    statusPolicy.setHorizontalPolicy(QSizePolicy::Expanding);
    m_statusLabel->setSizePolicy(statusPolicy);
    m_statusLabel->setMaximumWidth(D::OptionsFieldMaxWidth);
    OptionsPageLayout::addRow(form, this, "Status", m_statusLabel);
    setStatus(m_statusLabel, settings->wrlApiKey().isEmpty() ? "No API key" : "Not checked", K4Styles::Dialog::StatusIdle);

    m_logbookCombo = new QComboBox(this);
    m_logbookCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    OptionsPageLayout::fitDeviceCombo(m_logbookCombo);
    OptionsPageLayout::addRow(form, this, "Logbook", m_logbookCombo);
    showLogbooks(settings->wrlLogbooks());
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Validate lists your logbooks. \"Account default\" lets WRL choose; it refuses "
                                    "the contact if you have several logbooks and no default.");

    buildQrzFrame(layout);
    layout->addStretch();
    m_wrlFrame->setVisible(!qrzActive);
    m_qrzFrame->setVisible(qrzActive);

    connect(m_wrlRadio, &QPushButton::toggled, this, [this](bool wrlOn) {
        // Both buttons toggle on a switch; the one that turned on names the new service.
        RadioSettings::instance()->setActiveExternalLogger(wrlOn ? ExternalLog::Service::Wrl
                                                                 : ExternalLog::Service::Qrz);
        m_wrlFrame->setVisible(wrlOn);
        m_qrzFrame->setVisible(!wrlOn);
    });
    connect(m_enabledCheck, &QCheckBox::toggled, this, [](bool on) { RadioSettings::instance()->setWrlEnabled(on); });
    connect(m_apiKeyEdit, &QLineEdit::editingFinished, this, &ExternalLoggersPage::commitApiKey);
    connect(m_validateBtn, &QPushButton::clicked, this, &ExternalLoggersPage::onValidateClicked);
    connect(m_client, &WrlClient::validated, this, &ExternalLoggersPage::onValidated);
    // activated: only the operator's own choice, not showLogbooks() refilling the box.
    connect(m_logbookCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        const QString id = m_logbookCombo->itemData(index).toString();
        RadioSettings::instance()->setWrlLogbook(id, id.isEmpty() ? QString() : m_logbookCombo->itemText(index));
    });
}

void ExternalLoggersPage::setStatus(QLabel *label, const QString &text, const char *state) {
    label->setText(text);
    K4Styles::setStyleState(label, K4Styles::StateProperty, QString::fromLatin1(state));
}

void ExternalLoggersPage::buildQrzFrame(QVBoxLayout *layout) {
    namespace D = K4Styles::Dimensions;
    RadioSettings *settings = RadioSettings::instance();

    m_qrzFrame = new QWidget(this);
    auto *frameLayout = new QVBoxLayout(m_qrzFrame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    auto *form = OptionsPageLayout::addForm(frameLayout);
    layout->addWidget(m_qrzFrame);

    OptionsPageLayout::addSection(form, this, "QRZ Logbook");

    m_qrzEnabledCheck = new QCheckBox("Enable QRZ Logbook", this);
    m_qrzEnabledCheck->setStyleSheet(K4Styles::Dialog::checkBox());
    m_qrzEnabledCheck->setChecked(settings->qrzEnabled());
    form->addRow(QString(), m_qrzEnabledCheck);
    OptionsPageLayout::addFieldHelp(
        form, this,
        "Adds a LOG key to the bottom bar. It sends one contact at a time to your QRZ logbook: the "
        "callsign and note you type, with the frequency, mode and UTC time from the radio.");

    m_qrzKeyEdit = new QLineEdit(this);
    m_qrzKeyEdit->setStyleSheet(K4Styles::Dialog::lineEdit());
    m_qrzKeyEdit->setEchoMode(QLineEdit::Password);
    m_qrzKeyEdit->setPlaceholderText("Logbook API key");
    m_qrzKeyEdit->setText(settings->qrzApiKey());
    OptionsPageLayout::capWidth(m_qrzKeyEdit, D::OptionsFieldMaxWidth);
    OptionsPageLayout::addRow(form, this, "API Key", m_qrzKeyEdit);
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Find it on qrz.com in your logbook's Settings > API. A key belongs to one "
                                    "logbook (your callsign's), so there is none to choose. It is stored on this "
                                    "computer only lightly obfuscated, not encrypted.");

    m_qrzValidateBtn = new QPushButton("Validate", this);
    m_qrzValidateBtn->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
    m_qrzValidateBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_qrzValidateBtn->setCursor(Qt::PointingHandCursor);
    form->addRow(QString(), m_qrzValidateBtn);

    m_qrzStatusLabel = new QLabel(this);
    m_qrzStatusLabel->setStyleSheet(K4Styles::Dialog::statusLabelByState());
    m_qrzStatusLabel->setWordWrap(true);
    OptionsPageLayout::addRow(form, this, "Status", m_qrzStatusLabel);
    setStatus(m_qrzStatusLabel, settings->qrzApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);

    connect(m_qrzEnabledCheck, &QCheckBox::toggled, this, [](bool on) { RadioSettings::instance()->setQrzEnabled(on); });
    connect(m_qrzKeyEdit, &QLineEdit::editingFinished, this, &ExternalLoggersPage::commitQrzKey);
    connect(m_qrzValidateBtn, &QPushButton::clicked, this, &ExternalLoggersPage::onQrzValidateClicked);
    connect(m_qrzClient, &QrzClient::validated, this, [this](bool ok, const QString &message) {
        m_qrzValidateBtn->setEnabled(true);
        setStatus(m_qrzStatusLabel, message, ok ? K4Styles::Dialog::StatusOk : "");
    });
}

void ExternalLoggersPage::commitQrzKey() {
    const QString before = RadioSettings::instance()->qrzApiKey();
    RadioSettings::instance()->setQrzApiKey(m_qrzKeyEdit->text());
    if (RadioSettings::instance()->qrzApiKey() == before)
        return;
    setStatus(m_qrzStatusLabel, RadioSettings::instance()->qrzApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);
}

void ExternalLoggersPage::onQrzValidateClicked() {
    commitQrzKey();
    m_qrzValidateBtn->setEnabled(false);
    setStatus(m_qrzStatusLabel, "Checking...", K4Styles::Dialog::StatusIdle);
    m_qrzClient->validate(RadioSettings::instance()->qrzApiKey(), RadioSettings::instance()->callSign());
}

void ExternalLoggersPage::commitApiKey() {
    const QString before = RadioSettings::instance()->wrlApiKey();
    RadioSettings::instance()->setWrlApiKey(m_apiKeyEdit->text());
    if (RadioSettings::instance()->wrlApiKey() == before)
        return;
    // The key changed, so the logbook choice was forgotten and nothing is checked yet.
    showLogbooks({});
    setStatus(m_statusLabel, RadioSettings::instance()->wrlApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);
}

void ExternalLoggersPage::onValidateClicked() {
    commitApiKey();
    m_validateBtn->setEnabled(false);
    setStatus(m_statusLabel, "Checking...", K4Styles::Dialog::StatusIdle);
    m_client->validate(RadioSettings::instance()->wrlApiKey());
}

void ExternalLoggersPage::onValidated(bool ok, const QString &message, const QVector<Wrl::Logbook> &logbooks) {
    m_validateBtn->setEnabled(true);
    if (!ok) {
        setStatus(m_statusLabel, message, "");
        return;
    }
    RadioSettings::instance()->setWrlLogbooks(logbooks); // the LOG dialog offers these too
    // A saved logbook that is no longer on the account must not stay selected: WRL would answer
    // NOT_FOUND on every contact.
    const QString savedId = RadioSettings::instance()->wrlLogbookId();
    const bool savedGone = !savedId.isEmpty() && std::none_of(logbooks.cbegin(), logbooks.cend(),
                                                              [&](const auto &b) { return b.id == savedId; });
    if (savedGone)
        RadioSettings::instance()->setWrlLogbook(QString(), QString());
    showLogbooks(logbooks);
    if (savedGone) {
        setStatus(m_statusLabel, message + " Your saved logbook is gone from WRL; using the account default.",
                  K4Styles::Dialog::StatusOk);
        return;
    }
    setStatus(m_statusLabel, message, K4Styles::Dialog::StatusOk);
}

void ExternalLoggersPage::showLogbooks(const QVector<Wrl::Logbook> &logbooks) {
    fillLogbookCombo(m_logbookCombo, logbooks, RadioSettings::instance()->wrlLogbookId(),
                     RadioSettings::instance()->wrlLogbookName());
}

void ExternalLoggersPage::fillLogbookCombo(QComboBox *combo, QVector<Wrl::Logbook> logbooks, const QString &selectedId,
                                           const QString &selectedName) {
    const bool listed =
        std::any_of(logbooks.cbegin(), logbooks.cend(), [&](const auto &b) { return b.id == selectedId; });
    if (!selectedId.isEmpty() && !listed)
        logbooks.append({selectedId, selectedName});
    combo->clear();
    combo->addItem(kDefaultLogbookText, QString());
    for (const Wrl::Logbook &book : logbooks)
        combo->addItem(book.name.isEmpty() ? book.id : book.name, book.id);
    const int index = combo->findData(selectedId);
    combo->setCurrentIndex(index >= 0 ? index : 0);
}
