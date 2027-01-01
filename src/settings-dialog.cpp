// SPDX-License-Identifier: BlueOak-1.0.0

#include "settings-dialog.hpp"

#include "filter-service.hpp"
#include "util.hpp"
#include "webview-runtime.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <shellapi.h>

#include <QAbstractItemView>
#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#ifndef MUTEAD_VERSION
#define MUTEAD_VERSION "0.2.0"
#endif

namespace mutead {
namespace {

const char *Text(const char *key, const char *fallback)
{
	const char *value = obs_module_text(key);
	return (value && *value) ? value : fallback;
}

QString ToQString(const std::string &value)
{
	return QString::fromUtf8(value.c_str(), static_cast<int>(value.size()));
}

std::string ToStdString(const QString &value)
{
	const QByteArray utf8 = value.toUtf8();
	return std::string(utf8.constData(), static_cast<size_t>(utf8.size()));
}

std::vector<std::string> SplitNonEmptyLines(const QString &text)
{
	std::vector<std::string> out;
	const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
	for (const QString &line : lines) {
		const std::string value = TrimCopy(ToStdString(line));
		if (!value.empty())
			out.push_back(value);
	}
	return out;
}

std::string JoinLines(const std::vector<std::string> &lines)
{
	std::string out;
	for (const auto &line : lines) {
		out += line;
		out += '\n';
	}
	return out;
}

bool IsHttpOrHttpsUrl(const std::string &url)
{
	if (url.empty() || url.size() > 2048)
		return false;
	std::string lower = url;
	std::transform(lower.begin(), lower.end(), lower.begin(),
		       [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
	return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
}

bool ExtractJsonU64(const std::string &json, const char *key, uint64_t &out)
{
	const std::string needle = std::string("\"") + key + "\":";
	const size_t pos = json.find(needle);
	if (pos == std::string::npos)
		return false;
	size_t i = pos + needle.size();
	while (i < json.size() && (json[i] == ' ' || json[i] == '\t'))
		++i;
	if (i >= json.size() || json[i] < '0' || json[i] > '9')
		return false;
	uint64_t value = 0;
	while (i < json.size() && json[i] >= '0' && json[i] <= '9') {
		value = value * 10 + static_cast<uint64_t>(json[i] - '0');
		++i;
	}
	out = value;
	return true;
}

std::vector<std::pair<std::string, uint64_t>> ExtractTopDomains(const std::string &json)
{
	std::vector<std::pair<std::string, uint64_t>> top;
	const size_t pos = json.find("\"top\":[");
	if (pos == std::string::npos)
		return top;
	size_t i = pos + 7;
	while (i < json.size() && top.size() < 10) {
		const size_t open = json.find('[', i);
		if (open == std::string::npos)
			break;
		const size_t close = json.find(']', open);
		if (close == std::string::npos)
			break;
		const std::string item = json.substr(open + 1, close - open - 1);
		const size_t q1 = item.find('"');
		const size_t q2 = q1 == std::string::npos ? std::string::npos : item.find('"', q1 + 1);
		if (q1 == std::string::npos || q2 == std::string::npos)
			break;
		const std::string domain = item.substr(q1 + 1, q2 - q1 - 1);
		const size_t comma = item.find(',', q2);
		if (comma == std::string::npos)
			break;
		uint64_t count = 0;
		for (size_t k = comma + 1; k < item.size(); ++k) {
			if (item[k] >= '0' && item[k] <= '9')
				count = count * 10 + static_cast<uint64_t>(item[k] - '0');
		}
		if (!domain.empty())
			top.emplace_back(domain, count);
		i = close + 1;
	}
	return top;
}

class SettingsDialog : public QDialog {
public:
	explicit SettingsDialog(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(ToQString(Text("MuteAd.Settings.Title", "MuteAd Settings")));
		setMinimumSize(680, 620);
		applyStyle();

		auto *root = new QVBoxLayout(this);
		root->setContentsMargins(16, 16, 16, 16);
		root->setSpacing(12);
		root->addWidget(buildHeader());

		tabs_ = new QTabWidget(this);
		tabs_->addTab(buildFiltersTab(), ToQString(Text("MuteAd.Settings.Tab.Filters", "Ad blocking")));
		tabs_->addTab(buildAdvancedTab(), ToQString(Text("MuteAd.Settings.Tab.Advanced", "Advanced")));
		tabs_->addTab(buildStatsTab(), ToQString(Text("MuteAd.Settings.Tab.Stats", "Blocking stats")));
		root->addWidget(tabs_, 1);

		// Fixed common bottom area outside the tabs: status + actions.
		auto *bottom = new QVBoxLayout();
		bottom->setSpacing(6);
		update_status_ = new QLabel(this);
		update_status_->setWordWrap(true);
		bottom->addWidget(update_status_);
		save_status_ = new QLabel(this);
		save_status_->setWordWrap(true);
		bottom->addWidget(save_status_);

		auto *actions = new QHBoxLayout();
		update_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.UpdateNow", "Update filters now")), this);
		open_folder_button_ = new QPushButton(
			ToQString(Text("MuteAd.Settings.OpenFolder", "Open settings/cache folder")), this);
		save_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.Save", "Save")), this);
		save_button_->setObjectName(QStringLiteral("saveButton"));
		save_button_->setDefault(true);
		close_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.Close", "Close")), this);
		actions->addWidget(update_button_);
		actions->addWidget(open_folder_button_);
		actions->addStretch(1);
		actions->addWidget(save_button_);
		actions->addWidget(close_button_);
		bottom->addLayout(actions);
		root->addLayout(bottom);

		connect(save_button_, &QPushButton::clicked, this, [this] { Save(); });
		connect(close_button_, &QPushButton::clicked, this, [this] { accept(); });
		connect(update_button_, &QPushButton::clicked, this, [this] { UpdateNow(); });
		connect(open_folder_button_, &QPushButton::clicked, this, [this] { OpenFolder(); });
		connect(clear_stats_button_, &QPushButton::clicked, this, [this] { ClearStats(); });

		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this] { RefreshStatus(); });
		timer->start(1500);

		LoadFromSettings();
		RefreshStatus();
		RefreshStats();
	}

private:
	void applyStyle()
	{
		setStyleSheet(QString::fromUtf8(R"(
			QFrame#headerBar {
				background-color: rgba(127, 127, 127, 24);
				border: 1px solid rgba(127, 127, 127, 60);
				border-radius: 12px;
			}
			QLabel#headerTitle { font-size: 22px; font-weight: 800; }
			QLabel#versionBadge {
				background-color: rgba(59, 130, 246, 210);
				color: #ffffff;
				border-radius: 9px;
				padding: 2px 8px;
				font-size: 11px;
				font-weight: 700;
			}
			QLabel#headerDesc { font-size: 12px; color: rgba(145, 145, 145, 255); }
			QTabWidget::pane {
				border: 1px solid rgba(127, 127, 127, 70);
				border-radius: 10px;
				top: -1px;
			}
			QTabBar::tab {
				padding: 8px 18px;
				margin-right: 4px;
				border-top-left-radius: 8px;
				border-top-right-radius: 8px;
			}
			QTabBar::tab:selected {
				background-color: rgba(59, 130, 246, 48);
				font-weight: 700;
			}
			QFrame#card {
				border: 1px solid rgba(127, 127, 127, 60);
				border-radius: 10px;
				background-color: rgba(127, 127, 127, 14);
			}
			QFrame#summaryCard {
				border: 1px solid rgba(127, 127, 127, 60);
				border-radius: 12px;
				background-color: rgba(127, 127, 127, 20);
			}
			QLabel#statNumber { font-size: 26px; font-weight: 800; }
			QLabel#statTitle { font-size: 12px; color: rgba(145, 145, 145, 255); }
			QPushButton#saveButton {
				background-color: #3b82f6;
				color: #ffffff;
				font-weight: 700;
				padding: 7px 18px;
				border-radius: 7px;
				border: none;
			}
			QPushButton#saveButton:hover { background-color: #2563eb; }
			QPushButton#saveButton:pressed { background-color: #1d4ed8; }
		)"));
	}

	QWidget *buildHeader()
	{
		auto *header = new QFrame(this);
		header->setObjectName(QStringLiteral("headerBar"));
		auto *layout = new QVBoxLayout(header);
		layout->setContentsMargins(16, 12, 16, 12);
		layout->setSpacing(4);

		auto *top_row = new QHBoxLayout();
		auto *title = new QLabel(QStringLiteral("MuteAd"), header);
		title->setObjectName(QStringLiteral("headerTitle"));
		auto *badge = new QLabel(QStringLiteral("v") + QString::fromLatin1(MUTEAD_VERSION), header);
		badge->setObjectName(QStringLiteral("versionBadge"));
		top_row->addWidget(title);
		top_row->addWidget(badge);
		top_row->addStretch(1);
		layout->addLayout(top_row);

		auto *desc = new QLabel(
			ToQString(Text("MuteAd.Settings.HeaderDesc", "A light, clean ad-blocking browser for OBS")),
			header);
		desc->setObjectName(QStringLiteral("headerDesc"));
		layout->addWidget(desc);
		return header;
	}

	QWidget *buildFiltersTab()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(14, 14, 14, 14);
		layout->setSpacing(10);

		auto *card = new QFrame(page);
		card->setObjectName(QStringLiteral("card"));
		auto *card_layout = new QVBoxLayout(card);
		card_layout->setContentsMargins(14, 12, 14, 12);
		card_layout->setSpacing(8);

		auto *variant_row = new QHBoxLayout();
		variant_row->addWidget(new QLabel(ToQString(Text("MuteAd.Settings.Variant", "Filter list")), card));
		variant_ = new QComboBox(card);
		variant_->addItem(ToQString(Text("MuteAdSource.Filter.Variant.Unified",
						 "Korean + YouTube ads (recommended)")),
				  QStringLiteral("unified"));
		variant_->addItem(ToQString(Text("MuteAdSource.Filter.Variant.Standard", "Korean sites only")),
				  QStringLiteral("standard"));
		variant_->addItem(ToQString(Text("MuteAdSource.Filter.Variant.Classic", "Classic (legacy list)")),
				  QStringLiteral("classic"));
		variant_row->addWidget(variant_, 1);
		card_layout->addLayout(variant_row);

		easylist_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.EasyList", "EasyList")), card);
		easyprivacy_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.EasyPrivacy", "EasyPrivacy")), card);
		badware_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.Badware", "uBlock Filters / Badware")),
					 card);
		popup_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.PopupBlock", "Block pop-ups")), card);
		cosmetic_ = new QCheckBox(
			ToQString(Text("MuteAdSource.Filter.Cosmetic", "Hide empty ad spaces cleanly")), card);
		card_layout->addWidget(easylist_);
		card_layout->addWidget(easyprivacy_);
		card_layout->addWidget(badware_);
		card_layout->addWidget(popup_);
		card_layout->addWidget(cosmetic_);
		layout->addWidget(card);
		layout->addStretch(1);
		return page;
	}

	QWidget *buildAdvancedTab()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(14, 14, 14, 14);
		layout->setSpacing(12);

		// --- External filter install/list card --------------------------------
		auto *install_card = new QFrame(page);
		install_card->setObjectName(QStringLiteral("card"));
		auto *install_layout = new QVBoxLayout(install_card);
		install_layout->setContentsMargins(14, 12, 14, 12);
		install_layout->setSpacing(8);
		install_layout->addWidget(new QLabel(
			ToQString(Text("MuteAd.Settings.ExternalTitle", "Install external filter")), install_card));

		auto *url_row = new QHBoxLayout();
		external_input_ = new QLineEdit(install_card);
		external_input_->setPlaceholderText(QStringLiteral("https://example.com/filter.txt"));
		external_add_button_ = new QPushButton(
			ToQString(Text("MuteAd.Settings.ExternalAdd", "+ Add (install)")), install_card);
		url_row->addWidget(external_input_, 1);
		url_row->addWidget(external_add_button_);
		install_layout->addLayout(url_row);

		external_status_ = new QLabel(install_card);
		external_status_->setWordWrap(true);
		install_layout->addWidget(external_status_);

		external_list_ = new QListWidget(install_card);
		external_list_->setMinimumHeight(90);
		external_list_->setMaximumHeight(150);
		external_list_->setSelectionMode(QAbstractItemView::NoSelection);
		install_layout->addWidget(external_list_);

		external_empty_ = new QLabel(
			ToQString(Text("MuteAd.Settings.ExternalEmpty", "No external filters added yet")),
			install_card);
		external_empty_->setAlignment(Qt::AlignCenter);
		install_layout->addWidget(external_empty_);
		layout->addWidget(install_card);

		connect(external_add_button_, &QPushButton::clicked, this, [this] { AddExternalFilter(); });
		connect(external_input_, &QLineEdit::returnPressed, this, [this] { AddExternalFilter(); });

		// --- Custom rules / exception sites card ------------------------------
		auto *rules_card = new QFrame(page);
		rules_card->setObjectName(QStringLiteral("card"));
		auto *rules_layout = new QVBoxLayout(rules_card);
		rules_layout->setContentsMargins(14, 12, 14, 12);
		rules_layout->setSpacing(6);

		rules_layout->addWidget(new QLabel(
			ToQString(Text("MuteAdSource.Filter.CustomRules", "Custom filter rules")), rules_card));
		custom_rules_ = new QPlainTextEdit(rules_card);
		custom_rules_->setFixedHeight(86);
		rules_layout->addWidget(custom_rules_);

		rules_layout->addWidget(new QLabel(
			ToQString(Text("MuteAdSource.Filter.Whitelist", "Sites where ads are not blocked")),
			rules_card));
		whitelist_ = new QPlainTextEdit(rules_card);
		whitelist_->setPlaceholderText(QStringLiteral("https://www.youtube.com/watch?v=..."));
		whitelist_->setFixedHeight(86);
		rules_layout->addWidget(whitelist_);
		auto *hint = new QLabel(
			ToQString(Text("MuteAd.Settings.WhitelistHint",
				       "You can paste a full URL — only the site domain is saved. (e.g. youtube.com)")),
			rules_card);
		hint->setWordWrap(true);
		rules_layout->addWidget(hint);
		crackle_ = new QCheckBox(
			ToQString(Text("MuteAd.Settings.CrackleEnabled", "Use Chzzk ad-removal script (crackle)")),
			rules_card);
		rules_layout->addWidget(crackle_);
		layout->addWidget(rules_card, 1);

		return page;
	}

	QWidget *buildStatsTab()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(14, 14, 14, 14);
		layout->setSpacing(12);

		// Two summary cards side by side: total + today.
		auto *cards = new QHBoxLayout();
		cards->setSpacing(12);
		auto make_card = [&](const char *title_key, const char *fallback, QLabel *&number_label) {
			auto *card = new QFrame(page);
			card->setObjectName(QStringLiteral("summaryCard"));
			auto *card_layout = new QVBoxLayout(card);
			card_layout->setContentsMargins(16, 12, 16, 12);
			card_layout->setSpacing(2);
			number_label = new QLabel(QStringLiteral("0"), card);
			number_label->setObjectName(QStringLiteral("statNumber"));
			auto *title = new QLabel(ToQString(Text(title_key, fallback)), card);
			title->setObjectName(QStringLiteral("statTitle"));
			card_layout->addWidget(number_label);
			card_layout->addWidget(title);
			return card;
		};
		cards->addWidget(make_card("MuteAd.Settings.StatsTotal", "Total blocked", stats_total_number_), 1);
		cards->addWidget(make_card("MuteAd.Settings.StatsToday", "Today", stats_today_number_), 1);
		layout->addLayout(cards);

		// Rank | Site | Blocked count table.
		auto *table_card = new QFrame(page);
		table_card->setObjectName(QStringLiteral("card"));
		auto *table_layout = new QVBoxLayout(table_card);
		table_layout->setContentsMargins(12, 12, 12, 12);
		table_layout->setSpacing(8);
		auto *title = new QLabel(ToQString(Text("MuteAd.Settings.TopTitle", "Top 10 sites blocked")),
					 table_card);
		table_layout->addWidget(title);

		stats_table_ = new QTableWidget(0, 3, table_card);
		stats_table_->setHorizontalHeaderLabels(
			QStringList{QString(ToQString(Text("MuteAd.Settings.ColRank", "Rank"))),
				    QString(ToQString(Text("MuteAd.Settings.ColSite", "Site"))),
				    QString(ToQString(Text("MuteAd.Settings.ColCount", "Blocked")))});
		stats_table_->verticalHeader()->setVisible(false);
		stats_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
		stats_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
		stats_table_->setSelectionMode(QAbstractItemView::NoSelection);
		stats_table_->setShowGrid(false);
		stats_table_->setAlternatingRowColors(true);
		stats_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
		stats_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
		stats_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
		stats_table_->setMinimumHeight(220);
		table_layout->addWidget(stats_table_);
		layout->addWidget(table_card, 1);

		auto *stats_buttons = new QHBoxLayout();
		clear_stats_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.ClearStats", "Clear stats")),
						     page);
		stats_buttons->addWidget(clear_stats_button_);
		stats_buttons->addStretch(1);
		layout->addLayout(stats_buttons);
		return page;
	}

	void RefreshExternalList()
	{
		external_list_->clear();
		const bool empty = external_urls_.empty();
		external_list_->setVisible(!empty);
		external_empty_->setVisible(empty);
		for (size_t i = 0; i < external_urls_.size(); ++i) {
			const std::string url = external_urls_[i];
			auto *item = new QListWidgetItem(external_list_);
			auto *row = new QWidget(external_list_);
			auto *row_layout = new QHBoxLayout(row);
			row_layout->setContentsMargins(8, 4, 8, 4);
			auto *label = new QLabel(ToQString(url), row);
			label->setTextInteractionFlags(Qt::TextSelectableByMouse);
			label->setWordWrap(true);
			auto *remove = new QPushButton(
				ToQString(Text("MuteAd.Settings.ExternalRemove", "Remove")), row);
			connect(remove, &QPushButton::clicked, this, [this, url] {
				external_urls_.erase(
					std::remove(external_urls_.begin(), external_urls_.end(), url),
					external_urls_.end());
				RefreshExternalList();
			});
			row_layout->addWidget(label, 1);
			row_layout->addWidget(remove);
			item->setSizeHint(row->sizeHint());
			external_list_->setItemWidget(item, row);
		}
	}

	void AddExternalFilter()
	{
		const std::string url = TrimCopy(ToStdString(external_input_->text()));
		if (!IsHttpOrHttpsUrl(url)) {
			external_status_->setText(ToQString(Text(
				"MuteAd.Settings.ExternalInvalid",
				"Enter an address starting with http:// or https://.")));
			return;
		}
		if (std::find(external_urls_.begin(), external_urls_.end(), url) != external_urls_.end()) {
			external_status_->setText(ToQString(Text("MuteAd.Settings.ExternalDuplicate",
								 "That filter address is already added.")));
			return;
		}
		external_urls_.push_back(url);
		external_input_->clear();
		external_status_->clear();
		RefreshExternalList();
	}

	void LoadFromSettings()
	{
		const GlobalFilterSettings settings = FilterService::Instance().Settings();
		const QString variant = ToQString(settings.variant);
		int index = variant_->findData(variant);
		if (index < 0)
			index = 0;
		variant_->setCurrentIndex(index);
		easylist_->setChecked(settings.easylist);
		easyprivacy_->setChecked(settings.easyprivacy);
		badware_->setChecked(settings.badware);
		popup_->setChecked(settings.popup_block);
		cosmetic_->setChecked(settings.cosmetic);
		external_urls_ = settings.custom_urls;
		external_status_->clear();
		RefreshExternalList();
		custom_rules_->setPlainText(ToQString(JoinLines(settings.custom_rules)));
		whitelist_->setPlainText(ToQString(JoinLines(settings.whitelist)));
		crackle_->setChecked(settings.crackle_enabled);
	}

	void Save()
	{
		// Pick up a URL typed in the install field but not yet added with the Add button.
		const std::string pending = TrimCopy(ToStdString(external_input_->text()));
		if (!pending.empty())
			AddExternalFilter();

		GlobalFilterSettings next = FilterService::Instance().Settings();
		next.variant = ToStdString(variant_->currentData().toString());
		next.easylist = easylist_->isChecked();
		next.easyprivacy = easyprivacy_->isChecked();
		next.badware = badware_->isChecked();
		next.popup_block = popup_->isChecked();
		next.cosmetic = cosmetic_->isChecked();
		next.custom_urls = external_urls_;
		next.custom_rules = SplitNonEmptyLines(custom_rules_->toPlainText());
		next.crackle_enabled = crackle_->isChecked();

		// Normalize pasted full URLs to bare domains right away (youtube.com etc.).
		next.whitelist.clear();
		std::set<std::string> seen;
		for (const std::string &raw : SplitNonEmptyLines(whitelist_->toPlainText())) {
			const std::string domain = NormalizeDomainEntry(raw);
			if (!domain.empty() && seen.insert(domain).second)
				next.whitelist.push_back(domain);
		}
		FilterService::Instance().ApplySettings(next);
		WebViewRuntime::Instance().RefreshAllFilters();
		LoadFromSettings();
		RefreshStatus();
		save_status_->setText(
			ToQString(Text("MuteAd.Settings.Saved", "Saved. All open MuteAd sources were updated immediately.")));
	}

	void UpdateNow()
	{
		FilterService::Instance().UpdateNow();
		update_status_->setText(ToQString(Text("MuteAd.Settings.Updating", "Updating filters...")));
	}

	void OpenFolder()
	{
		std::string dir = FilterService::Instance().ConfigDir();
		if (dir.empty())
			dir = WideToUtf8(LocalAppDataMuteAd(L""));
		if (dir.empty()) {
			save_status_->setText(
				ToQString(Text("MuteAd.Settings.FolderUnavailable", "Folder path is not available.")));
			return;
		}
		const std::wstring wide = Utf8ToWide(dir);
		ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	void ClearStats()
	{
		const auto answer = QMessageBox::question(
			this, ToQString(Text("MuteAd.Settings.ClearStats", "Clear stats")),
			ToQString(Text("MuteAd.Settings.ClearStatsConfirm", "Clear all blocking statistics?")),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
		if (answer != QMessageBox::Yes)
			return;
		FilterService::Instance().ClearBlockStats();
		RefreshStats();
	}

	void RefreshStatus()
	{
		update_status_->setText(ToQString(FilterService::Instance().LastUpdateSummary()));
	}

	void RefreshStats()
	{
		const std::string json = FilterService::Instance().BlockStatsJson();
		uint64_t total = 0;
		uint64_t today = 0;
		ExtractJsonU64(json, "total", total);
		ExtractJsonU64(json, "today", today);
		stats_total_number_->setText(QString::number(static_cast<qulonglong>(total)));
		stats_today_number_->setText(QString::number(static_cast<qulonglong>(today)));

		const auto top = ExtractTopDomains(json);
		stats_table_->setRowCount(static_cast<int>(top.size()));
		for (int row = 0; row < static_cast<int>(top.size()); ++row) {
			auto *rank = new QTableWidgetItem(QString::number(row + 1));
			rank->setTextAlignment(Qt::AlignCenter);
			auto *site = new QTableWidgetItem(ToQString(top[static_cast<size_t>(row)].first));
			auto *count = new QTableWidgetItem(
				QString::number(static_cast<qulonglong>(top[static_cast<size_t>(row)].second)));
			count->setTextAlignment(static_cast<int>(Qt::AlignCenter | Qt::AlignVCenter));
			stats_table_->setItem(row, 0, rank);
			stats_table_->setItem(row, 1, site);
			stats_table_->setItem(row, 2, count);
		}
	}

	QTabWidget *tabs_ = nullptr;
	QComboBox *variant_ = nullptr;
	QCheckBox *easylist_ = nullptr;
	QCheckBox *easyprivacy_ = nullptr;
	QCheckBox *badware_ = nullptr;
	QCheckBox *popup_ = nullptr;
	QCheckBox *cosmetic_ = nullptr;
	QLineEdit *external_input_ = nullptr;
	QPushButton *external_add_button_ = nullptr;
	QLabel *external_status_ = nullptr;
	QListWidget *external_list_ = nullptr;
	QLabel *external_empty_ = nullptr;
	std::vector<std::string> external_urls_;
	QPlainTextEdit *custom_rules_ = nullptr;
	QPlainTextEdit *whitelist_ = nullptr;
	QCheckBox *crackle_ = nullptr;
	QLabel *stats_total_number_ = nullptr;
	QLabel *stats_today_number_ = nullptr;
	QTableWidget *stats_table_ = nullptr;
	QPushButton *clear_stats_button_ = nullptr;
	QLabel *update_status_ = nullptr;
	QLabel *save_status_ = nullptr;
	QPushButton *update_button_ = nullptr;
	QPushButton *open_folder_button_ = nullptr;
	QPushButton *save_button_ = nullptr;
	QPushButton *close_button_ = nullptr;
};

} // namespace

void OpenSettingsDialog()
{
	QWidget *parent = static_cast<QWidget *>(obs_frontend_get_main_window());
	SettingsDialog dialog(parent);
	dialog.exec();
}

void ShowWebView2MissingGuide()
{
	QWidget *parent = static_cast<QWidget *>(obs_frontend_get_main_window());
	QMessageBox box(parent);
	box.setIcon(QMessageBox::Information);
	box.setWindowTitle(ToQString(Text("MuteAd.WebView2.Missing.Title", "MuteAd — WebView2 setup")));
	box.setText(ToQString(Text("MuteAd.WebView2.Missing.Message",
				   "This PC doesn't have Microsoft WebView2 (the component that displays web pages) yet.\n\n"
				   "Please install it for free from the official page below, then restart OBS!")));
	QPushButton *open_button =
		box.addButton(ToQString(Text("MuteAd.WebView2.Missing.Open", "Open official download page")),
			      QMessageBox::AcceptRole);
	box.addButton(ToQString(Text("MuteAd.Settings.Close", "Close")), QMessageBox::RejectRole);
	box.exec();
	if (box.clickedButton() == open_button)
		QDesktopServices::openUrl(QUrl(QStringLiteral("https://developer.microsoft.com/microsoft-edge/webview2/")));
}

} // namespace mutead
