#include "ui/pages/externalloggerspage.h"

#include "network/wrlclient.h"
#include "settings/radiosettings.h"
#include "ui/pages/optionspagelayout.h"
#include "ui/styling/k4styles.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
const QString kDefaultLogbookText = QStringLiteral("Account default");
}

ExternalLoggersPage::ExternalLoggersPage(QWidget *parent) : QWidget(parent) {
    namespace D = K4Styles::Dimensions;
    RadioSettings *settings = RadioSettings::instance();
    m_client = new WrlClient(this);

    auto *layout = OptionsPageLayout::createPage(this);
    OptionsPageLayout::addTitle(layout, this, "External Loggers");
    auto *form = OptionsPageLayout::addForm(layout);

    OptionsPageLayout::addSection(form, this, "World Radio League");

    m_enabledCheck = new QCheckBox("Enable World Radio League", this);
    m_enabledCheck->setStyleSheet(K4Styles::Dialog::checkBox());
    m_enabledCheck->setChecked(settings->wrlEnabled());
    form->addRow(QString(), m_enabledCheck);
    OptionsPageLayout::addFieldHelp(
        form, this,
        "Adds a Log... button to the left side panel. It sends one contact at a time: the "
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
    OptionsPageLayout::addRow(form, this, "Status", m_statusLabel);
    setStatus(settings->wrlApiKey().isEmpty() ? "No API key" : "Not checked", K4Styles::Dialog::StatusIdle);

    m_logbookCombo = new QComboBox(this);
    m_logbookCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    OptionsPageLayout::fitDeviceCombo(m_logbookCombo);
    OptionsPageLayout::addRow(form, this, "Logbook", m_logbookCombo);
    // Until Validate lists them, show the saved choice, so the page is honest about what is used.
    QVector<Wrl::Logbook> saved;
    if (!settings->wrlLogbookId().isEmpty())
        saved.append({settings->wrlLogbookId(), settings->wrlLogbookName()});
    showLogbooks(saved);
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Validate lists your logbooks. \"Account default\" lets WRL choose; it refuses "
                                    "the contact if you have several logbooks and no default.");

    layout->addStretch();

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

void ExternalLoggersPage::setStatus(const QString &text, const char *state) {
    m_statusLabel->setText(text);
    K4Styles::setStyleState(m_statusLabel, K4Styles::StateProperty, QString::fromLatin1(state));
}

void ExternalLoggersPage::commitApiKey() {
    const QString before = RadioSettings::instance()->wrlApiKey();
    RadioSettings::instance()->setWrlApiKey(m_apiKeyEdit->text());
    if (RadioSettings::instance()->wrlApiKey() == before)
        return;
    // The key changed, so the logbook choice was forgotten and nothing is checked yet.
    showLogbooks({});
    setStatus(RadioSettings::instance()->wrlApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);
}

void ExternalLoggersPage::onValidateClicked() {
    commitApiKey();
    m_validateBtn->setEnabled(false);
    setStatus("Checking...", K4Styles::Dialog::StatusIdle);
    m_client->validate(RadioSettings::instance()->wrlApiKey());
}

void ExternalLoggersPage::onValidated(bool ok, const QString &message, const QVector<Wrl::Logbook> &logbooks) {
    m_validateBtn->setEnabled(true);
    if (!ok) {
        setStatus(message, "");
        return;
    }
    showLogbooks(logbooks);
    // A saved logbook that is no longer on the account must not stay selected: WRL would answer
    // NOT_FOUND on every contact.
    const QString savedId = RadioSettings::instance()->wrlLogbookId();
    if (!savedId.isEmpty() && m_logbookCombo->findData(savedId) < 0) {
        RadioSettings::instance()->setWrlLogbook(QString(), QString());
        showLogbooks(logbooks);
        setStatus(message + " Your saved logbook is gone from WRL; using the account default.",
                  K4Styles::Dialog::StatusOk);
        return;
    }
    setStatus(message, K4Styles::Dialog::StatusOk);
}

void ExternalLoggersPage::showLogbooks(const QVector<Wrl::Logbook> &logbooks) {
    m_logbookCombo->clear();
    m_logbookCombo->addItem(kDefaultLogbookText, QString());
    for (const Wrl::Logbook &book : logbooks)
        m_logbookCombo->addItem(book.name.isEmpty() ? book.id : book.name, book.id);
    const int index = m_logbookCombo->findData(RadioSettings::instance()->wrlLogbookId());
    m_logbookCombo->setCurrentIndex(index >= 0 ? index : 0);
}
