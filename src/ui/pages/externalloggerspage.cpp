#include "ui/pages/externalloggerspage.h"

#include "network/cloudlogclient.h"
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
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {
const QString kDefaultLogbookText = QStringLiteral("Account default");
const QString kNoStationText = QStringLiteral("Choose a station location");

// WHY not capped at the width of the fields above it: QFormLayout sets the row's height from the
// column's width and ignores a field's maximum, so a capped label wrapped into more lines than the row
// had and was cut off. Expanding, as helpText() is, or a wrapped label takes a narrow width; editing the
// existing policy keeps the height-for-width that wrapping set.
QLabel *statusText(QWidget *parent) {
    auto *label = new QLabel(parent);
    label->setStyleSheet(K4Styles::Dialog::statusLabelByState());
    label->setWordWrap(true);
    QSizePolicy policy = label->sizePolicy();
    policy.setHorizontalPolicy(QSizePolicy::Expanding);
    label->setSizePolicy(policy);
    return label;
}
} // namespace

ExternalLoggersPage::ExternalLoggersPage(QWidget *parent) : QWidget(parent) {
    namespace D = K4Styles::Dimensions;
    RadioSettings *settings = RadioSettings::instance();
    m_client = new WrlClient(this);
    m_qrzClient = new QrzClient(this);
    m_cloudlogClient = new CloudlogClient(this);

    auto *layout = OptionsPageLayout::createPage(this);
    OptionsPageLayout::addTitle(layout, this, "External Loggers");

    // One logger is active at a time; the radio buttons choose which frame is shown.
    auto *choiceRow = new QHBoxLayout();
    const ExternalLog::Service active = settings->activeExternalLogger();
    auto *group = new QButtonGroup(this); // exclusive: one logger is active
    const auto addChoice = [&](const QString &text, ExternalLog::Service service) {
        auto *radio = new QPushButton(text, this);
        radio->setCheckable(true);
        radio->setCursor(Qt::PointingHandCursor);
        radio->setStyleSheet(K4Styles::radioButton());
        group->addButton(radio, static_cast<int>(service));
        choiceRow->addWidget(radio);
        radio->setChecked(service == active);
    };
    addChoice("World Radio League", ExternalLog::Service::Wrl);
    addChoice("QRZ Logbook", ExternalLog::Service::Qrz);
    addChoice("Cloudlog / Wavelog", ExternalLog::Service::Cloudlog);
    choiceRow->addStretch();
    layout->addLayout(choiceRow);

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
                                    "kept in this computer's credential store.");

    m_validateBtn = new QPushButton("Validate", this);
    m_validateBtn->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
    m_validateBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_validateBtn->setCursor(Qt::PointingHandCursor);
    form->addRow(QString(), m_validateBtn);

    m_statusLabel = statusText(this);
    OptionsPageLayout::addRow(form, this, "Status", m_statusLabel);
    setStatus(m_statusLabel, settings->wrlApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);

    m_logbookCombo = new QComboBox(this);
    m_logbookCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    OptionsPageLayout::fitDeviceCombo(m_logbookCombo);
    OptionsPageLayout::addRow(form, this, "Logbook", m_logbookCombo);
    showLogbooks(settings->wrlLogbooks());
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Validate lists your logbooks. \"Account default\" lets WRL choose; it refuses "
                                    "the contact if you have several logbooks and no default.");

    buildQrzFrame(layout);
    buildCloudlogFrame(layout);
    layout->addStretch();
    m_siteLink = OptionsPageLayout::addLink(layout, this);
    showLogger(active);

    connect(group, &QButtonGroup::idToggled, this, [this](int id, bool on) {
        // Two buttons toggle on a switch; the one that turned on names the new service.
        if (!on)
            return;
        const auto service = static_cast<ExternalLog::Service>(id);
        RadioSettings::instance()->setActiveExternalLogger(service);
        showLogger(service);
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
                                    "logbook (your callsign's), so there is none to choose. It is kept in this "
                                    "computer's credential store.");

    m_qrzValidateBtn = new QPushButton("Validate", this);
    m_qrzValidateBtn->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
    m_qrzValidateBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_qrzValidateBtn->setCursor(Qt::PointingHandCursor);
    form->addRow(QString(), m_qrzValidateBtn);

    m_qrzStatusLabel = statusText(this);
    OptionsPageLayout::addRow(form, this, "Status", m_qrzStatusLabel);
    setStatus(m_qrzStatusLabel, settings->qrzApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);

    connect(m_qrzEnabledCheck, &QCheckBox::toggled, this,
            [](bool on) { RadioSettings::instance()->setQrzEnabled(on); });
    connect(m_qrzKeyEdit, &QLineEdit::editingFinished, this, &ExternalLoggersPage::commitQrzKey);
    connect(m_qrzValidateBtn, &QPushButton::clicked, this, &ExternalLoggersPage::onQrzValidateClicked);
    connect(m_qrzClient, &QrzClient::validated, this, [this](bool ok, const QString &message) {
        m_qrzValidateBtn->setEnabled(true);
        setStatus(m_qrzStatusLabel, message, ok ? K4Styles::Dialog::StatusOk : "");
    });
}

void ExternalLoggersPage::showLogger(ExternalLog::Service service) {
    // Hide first: two frames shown at once, even briefly, would stretch the page.
    const std::pair<QWidget *, ExternalLog::Service> frames[] = {{m_wrlFrame, ExternalLog::Service::Wrl},
                                                                 {m_qrzFrame, ExternalLog::Service::Qrz},
                                                                 {m_cloudlogFrame, ExternalLog::Service::Cloudlog}};
    for (const auto &[frame, owner] : frames)
        if (owner != service)
            frame->hide();
    for (const auto &[frame, owner] : frames)
        if (owner == service)
            frame->show();
    showSiteLink(service);
}

void ExternalLoggersPage::showSiteLink(ExternalLog::Service service) {
    QUrl url;
    switch (service) {
    case ExternalLog::Service::Wrl:
        url = QUrl(QStringLiteral("https://app.worldradioleague.com"));
        break;
    case ExternalLog::Service::Qrz:
        url = QUrl(QStringLiteral("https://logbook.qrz.com"));
        break;
    case ExternalLog::Service::Cloudlog: // the operator's own server; no link until it is entered
        url = Cloudlog::siteUrl(RadioSettings::instance()->cloudlogAddress());
        break;
    }
    OptionsPageLayout::setLink(m_siteLink, url);
}

void ExternalLoggersPage::buildCloudlogFrame(QVBoxLayout *layout) {
    namespace D = K4Styles::Dimensions;
    RadioSettings *settings = RadioSettings::instance();

    m_cloudlogFrame = new QWidget(this);
    auto *frameLayout = new QVBoxLayout(m_cloudlogFrame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    auto *form = OptionsPageLayout::addForm(frameLayout);
    layout->addWidget(m_cloudlogFrame);

    OptionsPageLayout::addSection(form, this, "Cloudlog / Wavelog");

    m_cloudlogEnabledCheck = new QCheckBox("Enable Cloudlog / Wavelog", this);
    m_cloudlogEnabledCheck->setStyleSheet(K4Styles::Dialog::checkBox());
    m_cloudlogEnabledCheck->setChecked(settings->cloudlogEnabled());
    form->addRow(QString(), m_cloudlogEnabledCheck);
    OptionsPageLayout::addFieldHelp(
        form, this,
        "Adds a LOG key to the bottom bar once a station location is chosen below. It sends one contact at a "
        "time: the callsign and note you type, with the frequency, mode and UTC time from the radio.");

    m_cloudlogAddressEdit = new QLineEdit(this);
    m_cloudlogAddressEdit->setStyleSheet(K4Styles::Dialog::lineEdit());
    m_cloudlogAddressEdit->setPlaceholderText("https://log.example.com");
    m_cloudlogAddressEdit->setInputMethodHints(Qt::ImhUrlCharactersOnly | Qt::ImhNoPredictiveText);
    m_cloudlogAddressEdit->setText(settings->cloudlogAddress());
    OptionsPageLayout::capWidth(m_cloudlogAddressEdit, D::OptionsFieldMaxWidth);
    OptionsPageLayout::addRow(form, this, "Address", m_cloudlogAddressEdit);
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Your server's address as the browser shows it. Some sites need /index.php at "
                                    "the end.");

    m_cloudlogHttpCheck = new QCheckBox("Allow unencrypted http", this);
    m_cloudlogHttpCheck->setStyleSheet(K4Styles::Dialog::checkBox());
    m_cloudlogHttpCheck->setChecked(settings->cloudlogAllowHttp());
    form->addRow(QString(), m_cloudlogHttpCheck);
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Only for a server on your own network: anyone on the way can read the API key.");

    m_cloudlogKeyEdit = new QLineEdit(this);
    m_cloudlogKeyEdit->setStyleSheet(K4Styles::Dialog::lineEdit());
    m_cloudlogKeyEdit->setEchoMode(QLineEdit::Password);
    m_cloudlogKeyEdit->setPlaceholderText("Read and write API key");
    m_cloudlogKeyEdit->setText(settings->cloudlogApiKey());
    OptionsPageLayout::capWidth(m_cloudlogKeyEdit, D::OptionsFieldMaxWidth);
    OptionsPageLayout::addRow(form, this, "API Key", m_cloudlogKeyEdit);
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Create a read and write key on your server's API page. A read-only key passes "
                                    "Validate but cannot log. It is kept in this computer's credential store.");

    m_cloudlogValidateBtn = new QPushButton("Validate", this);
    m_cloudlogValidateBtn->setStyleSheet(K4Styles::Dialog::actionButtonSmall());
    m_cloudlogValidateBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_cloudlogValidateBtn->setCursor(Qt::PointingHandCursor);
    form->addRow(QString(), m_cloudlogValidateBtn);

    m_cloudlogStatusLabel = statusText(this);
    OptionsPageLayout::addRow(form, this, "Status", m_cloudlogStatusLabel);
    setStatus(m_cloudlogStatusLabel, settings->cloudlogApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);

    m_cloudlogStationCombo = new QComboBox(this);
    m_cloudlogStationCombo->setStyleSheet(K4Styles::Dialog::comboBox());
    OptionsPageLayout::fitDeviceCombo(m_cloudlogStationCombo);
    OptionsPageLayout::addRow(form, this, "Station", m_cloudlogStationCombo);
    showCloudlogStations({});
    OptionsPageLayout::addFieldHelp(form, this,
                                    "Validate lists your station locations. The server takes your callsign and grid "
                                    "from the one chosen here, not from the Station page.");

    connect(m_cloudlogEnabledCheck, &QCheckBox::toggled, this,
            [](bool on) { RadioSettings::instance()->setCloudlogEnabled(on); });
    connect(m_cloudlogHttpCheck, &QCheckBox::toggled, this,
            [](bool on) { RadioSettings::instance()->setCloudlogAllowHttp(on); });
    connect(m_cloudlogAddressEdit, &QLineEdit::editingFinished, this, &ExternalLoggersPage::commitCloudlogServer);
    connect(m_cloudlogKeyEdit, &QLineEdit::editingFinished, this, &ExternalLoggersPage::commitCloudlogServer);
    connect(m_cloudlogValidateBtn, &QPushButton::clicked, this, &ExternalLoggersPage::onCloudlogValidateClicked);
    connect(m_cloudlogClient, &CloudlogClient::validated, this, &ExternalLoggersPage::onCloudlogValidated);
    // activated: only the operator's own choice, not showCloudlogStations() refilling the box.
    connect(m_cloudlogStationCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        const QString id = m_cloudlogStationCombo->itemData(index).toString();
        RadioSettings::instance()->setCloudlogStation(id, id.isEmpty() ? QString()
                                                                       : m_cloudlogStationCombo->itemText(index));
    });
}

void ExternalLoggersPage::commitCloudlogServer() {
    RadioSettings *settings = RadioSettings::instance();
    const QString addressBefore = settings->cloudlogAddress();
    const QString keyBefore = settings->cloudlogApiKey();
    settings->setCloudlogAddress(m_cloudlogAddressEdit->text());
    settings->setCloudlogApiKey(m_cloudlogKeyEdit->text());
    if (settings->cloudlogAddress() == addressBefore && settings->cloudlogApiKey() == keyBefore)
        return;
    showSiteLink(ExternalLog::Service::Cloudlog);
    // Another server or account: the station choice was forgotten and nothing is checked yet.
    showCloudlogStations({});
    setStatus(m_cloudlogStatusLabel, settings->cloudlogApiKey().isEmpty() ? "No API key" : "Not checked",
              K4Styles::Dialog::StatusIdle);
}

void ExternalLoggersPage::setCloudlogChecking(bool checking) {
    // Locked while checking, so the list that comes back belongs to the address and key shown.
    m_cloudlogValidateBtn->setEnabled(!checking);
    m_cloudlogAddressEdit->setEnabled(!checking);
    m_cloudlogKeyEdit->setEnabled(!checking);
}

void ExternalLoggersPage::onCloudlogValidateClicked() {
    commitCloudlogServer();
    setCloudlogChecking(true);
    setStatus(m_cloudlogStatusLabel, "Checking...", K4Styles::Dialog::StatusIdle);
    const RadioSettings *settings = RadioSettings::instance();
    m_cloudlogClient->validate(
        {settings->cloudlogAddress(), settings->cloudlogAllowHttp(), settings->cloudlogApiKey()});
}

void ExternalLoggersPage::onCloudlogValidated(bool ok, const QString &message,
                                              const QVector<Cloudlog::Station> &stations) {
    setCloudlogChecking(false);
    if (!ok) {
        setStatus(m_cloudlogStatusLabel, message, "");
        return;
    }
    RadioSettings *settings = RadioSettings::instance();
    const QString savedId = settings->cloudlogStationId();
    const auto saved = std::find_if(stations.cbegin(), stations.cend(), [&](const auto &s) { return s.id == savedId; });
    if (saved != stations.cend())
        settings->setCloudlogStation(saved->id, saved->label()); // it may have been renamed
    else if (stations.size() == 1)
        settings->setCloudlogStation(stations.first().id, stations.first().label());
    else
        settings->setCloudlogStation(QString(), QString()); // gone from the server, or never chosen
    showCloudlogStations(stations);
    QString text = message;
    if (settings->cloudlogStationId().isEmpty())
        text += savedId.isEmpty() ? " Choose one below."
                                  : " The one you had chosen is gone from the server; choose another below.";
    setStatus(m_cloudlogStatusLabel, text, K4Styles::Dialog::StatusOk);
}

void ExternalLoggersPage::showCloudlogStations(QVector<Cloudlog::Station> stations) {
    const QString selectedId = RadioSettings::instance()->cloudlogStationId();
    if (stations.isEmpty() && !selectedId.isEmpty()) // not listed yet: show what will be used
        stations.append({selectedId, RadioSettings::instance()->cloudlogStationName(), QString()});
    m_cloudlogStationCombo->clear();
    m_cloudlogStationCombo->addItem(kNoStationText, QString());
    for (const Cloudlog::Station &station : std::as_const(stations))
        m_cloudlogStationCombo->addItem(station.label(), station.id);
    m_cloudlogStationCombo->setCurrentIndex(std::max(0, m_cloudlogStationCombo->findData(selectedId)));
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
