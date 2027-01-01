// SPDX-License-Identifier: BlueOak-1.0.0

#include "settings-dialog.hpp"

#include "filter-service.hpp"
#include "util.hpp"
#include "webview-runtime.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <shellapi.h>

#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStringList>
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
		setMinimumWidth(560);

		auto *root = new QVBoxLayout(this);

		// --- Filter lists -------------------------------------------------------
		auto *filter_group = new QGroupBox(ToQString(Text("MuteAd.Settings.FilterGroup", "Ad blocking")), this);
		auto *filter_layout = new QVBoxLayout(filter_group);

		auto *variant_row = new QHBoxLayout();
		variant_row->addWidget(new QLabel(ToQString(Text("MuteAd.Settings.Variant", "Filter list")), filter_group));
		variant_ = new QComboBox(filter_group);
		variant_->addItem(ToQString(Text("MuteAdSource.Filter.Variant.Unified",
						 "Korean + YouTube ads (recommended)")),
				  QStringLiteral("unified"));
		variant_->addItem(ToQString(Text("MuteAdSource.Filter.Variant.Standard", "Korean sites only")),
				  QStringLiteral("standard"));
		variant_->addItem(ToQString(Text("MuteAdSource.Filter.Variant.Classic", "Classic (legacy list)")),
				  QStringLiteral("classic"));
		variant_row->addWidget(variant_, 1);
		filter_layout->addLayout(variant_row);

		easylist_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.EasyList", "EasyList")), filter_group);
		easyprivacy_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.EasyPrivacy", "EasyPrivacy")), filter_group);
		badware_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.Badware", "uBlock Filters / Badware")),
					 filter_group);
		popup_ = new QCheckBox(ToQString(Text("MuteAdSource.Filter.PopupBlock", "Block pop-ups")), filter_group);
		cosmetic_ = new QCheckBox(
			ToQString(Text("MuteAdSource.Filter.Cosmetic", "Hide empty ad spaces cleanly")), filter_group);
		filter_layout->addWidget(easylist_);
		filter_layout->addWidget(easyprivacy_);
		filter_layout->addWidget(badware_);
		filter_layout->addWidget(popup_);
		filter_layout->addWidget(cosmetic_);
		root->addWidget(filter_group);

		// --- Advanced -----------------------------------------------------------
		auto *advanced_group =
			new QGroupBox(ToQString(Text("MuteAd.Settings.AdvancedGroup", "Advanced")), this);
		auto *advanced_layout = new QVBoxLayout(advanced_group);
		advanced_layout->addWidget(new QLabel(
			ToQString(Text("MuteAdSource.Filter.CustomUrls", "Add external filter addresses (advanced)")),
			advanced_group));
		custom_urls_ = new QPlainTextEdit(advanced_group);
		custom_urls_->setPlaceholderText(QStringLiteral("https://example.com/filter.txt"));
		custom_urls_->setFixedHeight(58);
		advanced_layout->addWidget(custom_urls_);
		advanced_layout->addWidget(new QLabel(
			ToQString(Text("MuteAdSource.Filter.CustomRules", "Custom filter rules")), advanced_group));
		custom_rules_ = new QPlainTextEdit(advanced_group);
		custom_rules_->setFixedHeight(58);
		advanced_layout->addWidget(custom_rules_);
		advanced_layout->addWidget(new QLabel(
			ToQString(Text("MuteAdSource.Filter.Whitelist", "Sites where ads are not blocked")),
			advanced_group));
		whitelist_ = new QPlainTextEdit(advanced_group);
		whitelist_->setPlaceholderText(QStringLiteral("https://www.youtube.com/watch?v=..."));
		whitelist_->setFixedHeight(58);
		advanced_layout->addWidget(whitelist_);
		advanced_layout->addWidget(new QLabel(
			ToQString(Text("MuteAd.Settings.WhitelistHint",
				       "You can paste a full URL — only the site domain (e.g. youtube.com) is saved.")),
			advanced_group));
		root->addWidget(advanced_group);

		// --- Statistics ---------------------------------------------------------
		auto *stats_group = new QGroupBox(ToQString(Text("MuteAd.Settings.StatsGroup", "Blocking stats")), this);
		auto *stats_layout = new QVBoxLayout(stats_group);
		stats_summary_ = new QLabel(stats_group);
		stats_layout->addWidget(stats_summary_);
		top_title_ = new QLabel(ToQString(Text("MuteAd.Settings.TopTitle", "Top 10 sites blocked")), stats_group);
		stats_layout->addWidget(top_title_);
		top_list_ = new QListWidget(stats_group);
		top_list_->setFixedHeight(150);
		stats_layout->addWidget(top_list_);
		auto *stats_buttons = new QHBoxLayout();
		clear_stats_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.ClearStats", "Clear stats")),
						     stats_group);
		stats_buttons->addWidget(clear_stats_button_);
		stats_buttons->addStretch(1);
		stats_layout->addLayout(stats_buttons);
		root->addWidget(stats_group);

		// --- Status + actions ---------------------------------------------------
		update_status_ = new QLabel(this);
		update_status_->setWordWrap(true);
		root->addWidget(update_status_);
		save_status_ = new QLabel(this);
		save_status_->setWordWrap(true);
		root->addWidget(save_status_);

		auto *actions = new QHBoxLayout();
		update_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.UpdateNow", "Update filters now")), this);
		open_folder_button_ = new QPushButton(
			ToQString(Text("MuteAd.Settings.OpenFolder", "Open settings/cache folder")), this);
		save_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.Save", "Save")), this);
		close_button_ = new QPushButton(ToQString(Text("MuteAd.Settings.Close", "Close")), this);
		actions->addWidget(update_button_);
		actions->addWidget(open_folder_button_);
		actions->addStretch(1);
		actions->addWidget(save_button_);
		actions->addWidget(close_button_);
		root->addLayout(actions);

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
		custom_urls_->setPlainText(ToQString(JoinLines(settings.custom_urls)));
		custom_rules_->setPlainText(ToQString(JoinLines(settings.custom_rules)));
		whitelist_->setPlainText(ToQString(JoinLines(settings.whitelist)));
	}

	void Save()
	{
		GlobalFilterSettings next = FilterService::Instance().Settings();
		next.variant = ToStdString(variant_->currentData().toString());
		next.easylist = easylist_->isChecked();
		next.easyprivacy = easyprivacy_->isChecked();
		next.badware = badware_->isChecked();
		next.popup_block = popup_->isChecked();
		next.cosmetic = cosmetic_->isChecked();
		next.custom_urls = SplitNonEmptyLines(custom_urls_->toPlainText());
		next.custom_rules = SplitNonEmptyLines(custom_rules_->toPlainText());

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
		const QString summary = ToQString(Text("MuteAd.Settings.StatsSummary", "Total blocked: %1   |   Today: %2"))
						.arg(static_cast<qulonglong>(total))
						.arg(static_cast<qulonglong>(today));
		stats_summary_->setText(summary);
		top_list_->clear();
		for (const auto &entry : ExtractTopDomains(json)) {
			const QString item =
				ToQString(Text("MuteAd.Settings.TopItem", "%1 — %2 blocks"))
					.arg(ToQString(entry.first))
					.arg(static_cast<qulonglong>(entry.second));
			top_list_->addItem(item);
		}
	}

	QComboBox *variant_ = nullptr;
	QCheckBox *easylist_ = nullptr;
	QCheckBox *easyprivacy_ = nullptr;
	QCheckBox *badware_ = nullptr;
	QCheckBox *popup_ = nullptr;
	QCheckBox *cosmetic_ = nullptr;
	QPlainTextEdit *custom_urls_ = nullptr;
	QPlainTextEdit *custom_rules_ = nullptr;
	QPlainTextEdit *whitelist_ = nullptr;
	QLabel *update_status_ = nullptr;
	QLabel *save_status_ = nullptr;
	QLabel *stats_summary_ = nullptr;
	QLabel *top_title_ = nullptr;
	QListWidget *top_list_ = nullptr;
	QPushButton *update_button_ = nullptr;
	QPushButton *open_folder_button_ = nullptr;
	QPushButton *clear_stats_button_ = nullptr;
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
