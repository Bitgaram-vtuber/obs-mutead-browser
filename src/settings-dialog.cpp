// SPDX-License-Identifier: BlueOak-1.0.0 OR GPL-2.0-or-later

#include "settings-dialog.hpp"

#include "filter-service.hpp"
#include "util.hpp"
#include "webview-runtime.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <shellapi.h>

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QButtonGroup>
#include <QByteArray>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QEnterEvent>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLabel>
#include <QLayout>
#include <QLayoutItem>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPoint>
#include <QProgressBar>
#include <QRect>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef MUTEAD_VERSION
#define MUTEAD_VERSION "1.2.0"
#endif

namespace mutead {
namespace {

const char *Text(const char *key, const char *fallback)
{
	const char *value = obs_module_text(key);
	return (value && *value) ? value : fallback;
}

QString T(const char *key, const char *fallback)
{
	return QString::fromUtf8(Text(key, fallback));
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

bool ExtractJsonBool(const std::string &json, const char *key, bool &out)
{
	const std::string needle = std::string("\"") + key + "\":";
	const size_t pos = json.find(needle);
	if (pos == std::string::npos)
		return false;
	size_t i = pos + needle.size();
	while (i < json.size() && (json[i] == ' ' || json[i] == '\t'))
		++i;
	if (json.compare(i, 4, "true") == 0) {
		out = true;
		return true;
	}
	if (json.compare(i, 5, "false") == 0) {
		out = false;
		return true;
	}
	return false;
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

int CountActiveFilters(const GlobalFilterSettings &s)
{
	if (!s.block_ads)
		return 0;
	int count = 0;
	if (s.variant_enabled)
		++count;
	if (s.easylist)
		++count;
	if (s.easyprivacy)
		++count;
	if (s.badware)
		++count;
	if (s.crackle_enabled)
		++count;
	count += static_cast<int>(s.custom_urls.size());
	for (const auto &url : s.custom_urls) {
		if (std::find(s.disabled_custom_urls.begin(), s.disabled_custom_urls.end(), url) !=
		    s.disabled_custom_urls.end())
			--count;
	}
	for (const auto &entry : s.store_filters) {
		if (entry.enabled)
			++count;
	}
	return count;
}

QString VariantName(const std::string &variant)
{
	if (variant == "standard")
		return QStringLiteral("filterslists-KO Standard");
	if (variant == "classic")
		return QStringLiteral("filterslists-KO Classic");
	return QStringLiteral("filterslists-KO Unified");
}

bool IsRegionalName(const QString &name)
{
	static const char *kWords[] = {"german", "french",   "japanese", "chinese", "russian", "spanish",
				       "italian", "polish",  "turkish",  "vietnamese", "arabic", "korean",
				       "dutch",   "portuguese", "swedish", "czech", "romanian", "ukrainian"};
	const QString lower = name.toLower();
	for (const char *word : kWords) {
		if (lower.contains(QString::fromLatin1(word)))
			return true;
	}
	return false;
}

class ToggleSwitch : public QAbstractButton {
public:
	explicit ToggleSwitch(QWidget *parent = nullptr) : QAbstractButton(parent)
	{
		setCheckable(true);
		setCursor(Qt::PointingHandCursor);
		setFocusPolicy(Qt::StrongFocus);
		setFixedSize(38, 22);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	}

	QSize sizeHint() const override { return QSize(38, 22); }

protected:
	void enterEvent(QEnterEvent *event) override
	{
		QAbstractButton::enterEvent(event);
		update();
	}
	void leaveEvent(QEvent *event) override
	{
		QAbstractButton::leaveEvent(event);
		update();
	}
	void paintEvent(QPaintEvent *) override
	{
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);
		const QRectF track(0.5, 0.5, width() - 1.0, height() - 1.0);
		QColor fill;
		if (!isEnabled())
			fill = QColor("#3A3E46");
		else if (isChecked())
			fill = underMouse() ? QColor("#7487E0") : QColor("#6378D6");
		else
			fill = underMouse() ? QColor("#3A3E46") : QColor("#2B2E35");
		painter.setPen(QPen(QColor(255, 255, 255, 18), 1.0));
		painter.setBrush(fill);
		const qreal radius = track.height() / 2.0;
		painter.drawRoundedRect(track, radius, radius);
		const qreal knob = height() - 6.0;
		const qreal x = isChecked() ? width() - knob - 3.0 : 3.0;
		painter.setPen(Qt::NoPen);
		painter.setBrush(isEnabled() ? QColor("#F1F2F4") : QColor("#7A808A"));
		painter.drawEllipse(QRectF(x, 3.0, knob, knob));
	}
};

struct UpdateCheckState {
	std::mutex mutex;
	bool running = false;
	bool done = false;
	bool has_update = false;
	std::string version;
	std::string url;
};

std::mutex g_tools_menu_mutex;
std::function<void(bool)> g_tools_menu_update_callback;

void ReplaceAll(std::string &text, const std::string &needle, const std::string &value)
{
	if (needle.empty())
		return;
	size_t pos = 0;
	while ((pos = text.find(needle, pos)) != std::string::npos) {
		text.replace(pos, needle.size(), value);
		pos += value.size();
	}
}

std::string FormatUpdateLogNotice(const std::string &pattern, const std::string &new_version,
				  const std::string &current_version, const std::string &url)
{
	std::string text = pattern;
	ReplaceAll(text, "%1", new_version);
	ReplaceAll(text, "%2", current_version);
	ReplaceAll(text, "%3", url);
	return text;
}

std::shared_ptr<UpdateCheckState> UpdateState()
{
	static auto state = std::make_shared<UpdateCheckState>();
	return state;
}

bool ParseSemver(const std::string &text, int &major, int &minor, int &patch)
{
	std::string value = TrimCopy(text);
	if (!value.empty() && (value[0] == 'v' || value[0] == 'V'))
		value.erase(0, 1);
	int numbers[3] = {0, 0, 0};
	size_t pos = 0;
	for (int part = 0; part < 3; ++part) {
		if (pos >= value.size() || value[pos] < '0' || value[pos] > '9')
			return false;
		int number = 0;
		while (pos < value.size() && value[pos] >= '0' && value[pos] <= '9') {
			number = number * 10 + (value[pos] - '0');
			if (number > 1000000)
				return false;
			++pos;
		}
		numbers[part] = number;
		if (part < 2) {
			if (pos >= value.size() || value[pos] != '.')
				return false;
			++pos;
		}
	}
	major = numbers[0];
	minor = numbers[1];
	patch = numbers[2];
	return true;
}

bool IsNewerVersion(const std::string &candidate, const std::string &current)
{
	int cmajor = 0, cminor = 0, cpatch = 0;
	int nmajor = 0, nminor = 0, npatch = 0;
	if (!ParseSemver(candidate, cmajor, cminor, cpatch) || !ParseSemver(current, nmajor, nminor, npatch))
		return false;
	if (cmajor != nmajor)
		return cmajor > nmajor;
	if (cminor != nminor)
		return cminor > nminor;
	return cpatch > npatch;
}

class ClearBrowserDataDialog : public QDialog {
public:
	explicit ClearBrowserDataDialog(QWidget *parent) : QDialog(parent)
	{
		setObjectName(QStringLiteral("clearDataDialog"));
		setWindowTitle(T("MuteAd.Settings.ClearBrowserData", "Clear browser login & cookies"));
		setModal(true);
		setFixedWidth(420);
		applyStyle();

		auto *root = new QVBoxLayout(this);
		root->setContentsMargins(16, 16, 16, 16);
		root->setSpacing(0);
		stack_ = new QStackedWidget(this);
		stack_->addWidget(buildIntroPage());
		stack_->addWidget(buildConfirmPage());
		stack_->addWidget(buildResultPage());
		root->addWidget(stack_);

		clear_timer_ = new QTimer(this);
		clear_timer_->setInterval(100);
		connect(clear_timer_, &QTimer::timeout, this, [this] { PollClear(); });
		adjustSize();
	}

protected:
	void showEvent(QShowEvent *event) override
	{
		QDialog::showEvent(event);
		if (QWidget *p = parentWidget()) {
			QWidget *window = p->window();
			const QPoint center = window->geometry().center();
			QRect g = geometry();
			g.moveCenter(center);
			move(g.topLeft());
		}
	}

private:
	struct ClearState {
		std::mutex mutex;
		bool done = false;
		BrowsingDataClearResult result = BrowsingDataClearResult::Failed;
	};

	void applyStyle()
	{
		setStyleSheet(QString::fromUtf8(R"QSS(
			QDialog#clearDataDialog { background-color: #1C1D21; }
			QLabel { color: #F1F2F4; font-size: 13px; }
			QLabel#clearStepCount { color: #6E747E; font-size: 11px; }
			QLabel#clearStepDotsAccent { color: #6378D6; font-size: 12px; }
			QLabel#clearStepDotsWarning { color: #E06C75; font-size: 12px; }
			QLabel#clearTitle { font-size: 15px; font-weight: 600; color: #F1F2F4; }
			QLabel#clearBody { font-size: 12px; color: #9AA0A9; }
			QFrame#clearSummaryCard { background-color: #24262B; border: 1px solid #2B2E35; border-radius: 10px; }
			QFrame#clearWarningCard { background-color: #24262B; border: 1px solid #5C3238; border-radius: 10px; }
			QLabel#clearDotRose { background-color: #E06C75; border-radius: 4px; }
			QLabel#clearDotGreen { background-color: #5FB989; border-radius: 4px; }
			QLabel#clearSummaryLabel { font-size: 12px; font-weight: 600; color: #F1F2F4; }
			QLabel#clearSummaryValue { font-size: 12px; color: #9AA0A9; }
			QLabel#clearResultMessage { font-size: 13px; color: #F1F2F4; }
			QCheckBox { color: #F1F2F4; font-size: 12px; spacing: 8px; }
			QPushButton#clearNeutralButton { background-color: #2B2E35; color: #F1F2F4; border: 1px solid #3A3E46; border-radius: 7px; padding: 8px 14px; font-size: 12px; font-weight: 600; }
			QPushButton#clearNeutralButton:hover { background-color: #343842; }
			QPushButton#clearOutlineButton { background: transparent; color: #F1F2F4; border: 1px solid #3A3E46; border-radius: 7px; padding: 8px 14px; font-size: 12px; }
			QPushButton#clearOutlineButton:hover { background-color: #2B2E35; }
			QPushButton#clearDangerButton { background-color: #C94A53; color: #FFFFFF; border: none; border-radius: 7px; padding: 8px 14px; font-size: 12px; font-weight: 600; }
			QPushButton#clearDangerButton:hover { background-color: #D45B64; }
			QPushButton#clearDangerButton:pressed { background-color: #B14049; }
			QPushButton#clearDangerButton:disabled { background-color: #3A2A2E; color: #6E747E; }
		)QSS"));
	}

	void AddSummaryRow(QVBoxLayout *layout, const QString &dot_object, const QString &label,
			   const QString &value)
	{
		auto *row = new QHBoxLayout();
		row->setSpacing(8);
		auto *dot = new QLabel(this);
		dot->setObjectName(dot_object);
		dot->setFixedSize(8, 8);
		auto *name = new QLabel(label, this);
		name->setObjectName(QStringLiteral("clearSummaryLabel"));
		name->setMinimumWidth(84);
		auto *desc = new QLabel(value, this);
		desc->setObjectName(QStringLiteral("clearSummaryValue"));
		desc->setWordWrap(true);
		row->addWidget(dot, 0, Qt::AlignVCenter);
		row->addWidget(name, 0, Qt::AlignVCenter);
		row->addWidget(desc, 1, Qt::AlignVCenter);
		layout->addLayout(row);
	}

	QWidget *buildIntroPage()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(2, 2, 2, 2);
		layout->setSpacing(10);

		auto *steps = new QHBoxLayout();
		auto *count = new QLabel(QStringLiteral("1 / 2"), page);
		count->setObjectName(QStringLiteral("clearStepCount"));
		auto *dots = new QLabel(QString::fromUtf8("● ○"), page);
		dots->setObjectName(QStringLiteral("clearStepDotsAccent"));
		steps->addWidget(count);
		steps->addStretch(1);
		steps->addWidget(dots);
		layout->addLayout(steps);

		auto *title = new QLabel(
			T("MuteAd.ClearData.Title1", "Wait — please pause and double-check!"), page);
		title->setObjectName(QStringLiteral("clearTitle"));
		title->setWordWrap(true);
		layout->addWidget(title);

		auto *card = new QFrame(page);
		card->setObjectName(QStringLiteral("clearSummaryCard"));
		auto *card_layout = new QVBoxLayout(card);
		card_layout->setContentsMargins(12, 10, 12, 10);
		card_layout->setSpacing(8);
		AddSummaryRow(card_layout, QStringLiteral("clearDotRose"),
			      T("MuteAd.ClearData.ClearedLabel", "Cleared"),
			      T("MuteAd.ClearData.ClearedValue", "Logins, cookies & history"));
		AddSummaryRow(card_layout, QStringLiteral("clearDotGreen"),
			      T("MuteAd.ClearData.KeptLabel", "Kept safe"),
			      T("MuteAd.ClearData.KeptValue", "Filters, rules & block stats"));
		layout->addWidget(card);

		auto *body = new QLabel(
			T("MuteAd.ClearData.Body1",
			  "You'll need to sign in again to sites like YouTube or Twitch. Just making sure this wasn't an accidental click!"),
			page);
		body->setObjectName(QStringLiteral("clearBody"));
		body->setWordWrap(true);
		layout->addWidget(body);
		layout->addStretch(1);

		auto *buttons = new QHBoxLayout();
		buttons->setSpacing(8);
		buttons->addStretch(1);
		auto *cancel = new QPushButton(T("MuteAd.ClearData.Cancel", "Cancel"), page);
		cancel->setObjectName(QStringLiteral("clearNeutralButton"));
		cancel->setCursor(Qt::PointingHandCursor);
		cancel->setDefault(true);
		cancel->setAutoDefault(true);
		auto *next = new QPushButton(T("MuteAd.ClearData.Continue", "Continue"), page);
		next->setObjectName(QStringLiteral("clearOutlineButton"));
		next->setCursor(Qt::PointingHandCursor);
		buttons->addWidget(cancel);
		buttons->addWidget(next);
		layout->addLayout(buttons);
		connect(cancel, &QPushButton::clicked, this, [this] { reject(); });
		connect(next, &QPushButton::clicked, this, [this] {
			if (confirm_check_) {
				const QSignalBlocker blocker(confirm_check_);
				confirm_check_->setChecked(false);
			}
			if (clear_yes_button_)
				clear_yes_button_->setEnabled(false);
			stack_->setCurrentIndex(1);
			if (never_mind_button_)
				never_mind_button_->setFocus();
		});
		cancel->setFocus();
		return page;
	}

	QWidget *buildConfirmPage()
	{
		auto *page = new QWidget(this);
		auto *page_layout = new QVBoxLayout(page);
		page_layout->setContentsMargins(0, 0, 0, 0);
		page_layout->setSpacing(0);
		auto *card = new QFrame(page);
		card->setObjectName(QStringLiteral("clearWarningCard"));
		auto *layout = new QVBoxLayout(card);
		layout->setContentsMargins(16, 14, 16, 14);
		layout->setSpacing(10);

		auto *steps = new QHBoxLayout();
		auto *count = new QLabel(QStringLiteral("2 / 2"), card);
		count->setObjectName(QStringLiteral("clearStepCount"));
		auto *dots = new QLabel(QString::fromUtf8("● ●"), card);
		dots->setObjectName(QStringLiteral("clearStepDotsWarning"));
		steps->addWidget(count);
		steps->addStretch(1);
		steps->addWidget(dots);
		layout->addLayout(steps);

		auto *title = new QLabel(
			T("MuteAd.ClearData.Title2", "Are you really, truly sure?"), card);
		title->setObjectName(QStringLiteral("clearTitle"));
		title->setWordWrap(true);
		layout->addWidget(title);

		QString body_text = T("MuteAd.ClearData.Body2",
				      "Once cleared, your signed-in sessions can't be brought back.\\nMake sure you're not live or in a hurry to sign back in.");
		body_text.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
		auto *body = new QLabel(body_text, card);
		body->setObjectName(QStringLiteral("clearBody"));
		body->setWordWrap(true);
		layout->addWidget(body);

		confirm_check_ = new QCheckBox(
			T("MuteAd.ClearData.ConfirmCheckbox",
			  "I understand I'll need to sign in again"),
			card);
		confirm_check_->setChecked(false);
		layout->addWidget(confirm_check_);
		layout->addStretch(1);

		auto *buttons = new QHBoxLayout();
		buttons->setSpacing(8);
		buttons->addStretch(1);
		never_mind_button_ = new QPushButton(T("MuteAd.ClearData.NeverMind", "Never mind"), card);
		never_mind_button_->setObjectName(QStringLiteral("clearNeutralButton"));
		never_mind_button_->setCursor(Qt::PointingHandCursor);
		never_mind_button_->setDefault(true);
		never_mind_button_->setAutoDefault(true);
		clear_yes_button_ = new QPushButton(T("MuteAd.ClearData.YesClear", "Yes, clear it"), card);
		clear_yes_button_->setObjectName(QStringLiteral("clearDangerButton"));
		clear_yes_button_->setCursor(Qt::PointingHandCursor);
		clear_yes_button_->setEnabled(false);
		buttons->addWidget(never_mind_button_);
		buttons->addWidget(clear_yes_button_);
		layout->addLayout(buttons);
		connect(never_mind_button_, &QPushButton::clicked, this, [this] { reject(); });
		connect(confirm_check_, &QCheckBox::toggled, this, [this](bool checked) {
			if (clear_yes_button_)
				clear_yes_button_->setEnabled(checked);
		});
		connect(clear_yes_button_, &QPushButton::clicked, this, [this] { StartClear(); });
		page_layout->addWidget(card);
		return page;
	}

	QWidget *buildResultPage()
	{
		auto *page = new QWidget(this);
		auto *page_layout = new QVBoxLayout(page);
		page_layout->setContentsMargins(0, 0, 0, 0);
		page_layout->setSpacing(0);
		auto *card = new QFrame(page);
		card->setObjectName(QStringLiteral("clearSummaryCard"));
		auto *layout = new QVBoxLayout(card);
		layout->setContentsMargins(16, 18, 16, 14);
		layout->setSpacing(10);
		result_icon_ = new QLabel(card);
		result_icon_->setAlignment(Qt::AlignCenter);
		result_icon_->setStyleSheet(
			QStringLiteral("font-size: 28px; font-weight: 600; color: #9AA0A9;"));
		result_message_ = new QLabel(card);
		result_message_->setObjectName(QStringLiteral("clearResultMessage"));
		result_message_->setAlignment(Qt::AlignCenter);
		result_message_->setWordWrap(true);
		result_ok_button_ = new QPushButton(T("MuteAd.ClearData.Ok", "OK"), card);
		result_ok_button_->setObjectName(QStringLiteral("clearNeutralButton"));
		result_ok_button_->setCursor(Qt::PointingHandCursor);
		result_ok_button_->setDefault(true);
		result_ok_button_->setAutoDefault(true);
		result_ok_button_->setEnabled(false);
		layout->addWidget(result_icon_);
		layout->addWidget(result_message_);
		auto *buttons = new QHBoxLayout();
		buttons->addStretch(1);
		buttons->addWidget(result_ok_button_);
		layout->addLayout(buttons);
		connect(result_ok_button_, &QPushButton::clicked, this, [this] { accept(); });
		page_layout->addWidget(card);
		return page;
	}

	void StartClear()
	{
		clear_state_ = std::make_shared<ClearState>();
		auto state = clear_state_;
		stack_->setCurrentIndex(2);
		result_icon_->setText(QString::fromUtf8("…"));
		result_icon_->setStyleSheet(QStringLiteral("font-size: 28px; font-weight: 600; color: #9AA0A9;"));
		result_message_->setText(T("MuteAd.ClearData.Clearing", "Clearing..."));
		result_ok_button_->setEnabled(false);
		clear_timer_->start();
		WebViewRuntime::Instance().ClearBrowsingData(
			[state](BrowsingDataClearResult result) {
				std::lock_guard<std::mutex> lock(state->mutex);
				state->done = true;
				state->result = result;
			});
	}

	void PollClear()
	{
		if (!clear_state_)
			return;
		bool done = false;
		BrowsingDataClearResult result = BrowsingDataClearResult::Failed;
		{
			std::lock_guard<std::mutex> lock(clear_state_->mutex);
			done = clear_state_->done;
			result = clear_state_->result;
		}
		if (!done)
			return;
		clear_timer_->stop();
		if (result == BrowsingDataClearResult::Cleared) {
			result_icon_->setText(QString::fromUtf8("✓"));
			result_icon_->setStyleSheet(
				QStringLiteral("font-size: 28px; font-weight: 600; color: #5FB989;"));
			result_message_->setText(T(
				"MuteAd.ClearData.Success",
				"All cleared! You can sign in again whenever you're ready."));
		} else if (result == BrowsingDataClearResult::NoActiveSource) {
			result_icon_->setText(QStringLiteral("i"));
			result_icon_->setStyleSheet(
				QStringLiteral("font-size: 28px; font-weight: 600; color: #9AA0A9;"));
			result_message_->setText(T(
				"MuteAd.ClearData.NoActiveSource",
				"No active MuteAd source is currently open. Open one MuteAd source and try again."));
		} else {
			result_icon_->setText(QStringLiteral("!"));
			result_icon_->setStyleSheet(
				QStringLiteral("font-size: 28px; font-weight: 600; color: #E06C75;"));
			result_message_->setText(T(
				"MuteAd.ClearData.Failure",
				"Some files are still in use, so it couldn't be cleared. Please restart OBS and try again."));
		}
		result_ok_button_->setEnabled(true);
		result_ok_button_->setDefault(true);
		result_ok_button_->setFocus();
	}

	QStackedWidget *stack_ = nullptr;
	QCheckBox *confirm_check_ = nullptr;
	QPushButton *never_mind_button_ = nullptr;
	QPushButton *clear_yes_button_ = nullptr;
	QLabel *result_icon_ = nullptr;
	QLabel *result_message_ = nullptr;
	QPushButton *result_ok_button_ = nullptr;
	QTimer *clear_timer_ = nullptr;
	std::shared_ptr<ClearState> clear_state_;
};

struct CatalogItem {
	QString id;
	QString name;
	QString desc;
	QString kind; // "filter" | "script"
	QStringList urls;
	QString builtin_key; // "variant" | "easylist" | "easyprivacy" | "crackle" | ""
	bool recommended = false;
	bool region = false;
};

class SettingsDialog : public QDialog {
public:
	explicit SettingsDialog(QWidget *parent) : QDialog(parent)
	{
		setWindowTitle(T("MuteAd.Settings.Title", "MuteAd Settings"));
		setMinimumSize(760, 580);
		resize(800, 640);
		QFont app_font = font();
		app_font.setFamilies(QStringList() << QStringLiteral("Segoe UI") << QStringLiteral("Malgun Gothic"));
		app_font.setPixelSize(13);
		setFont(app_font);
		applyStyle();

		auto *root = new QVBoxLayout(this);
		root->setContentsMargins(0, 0, 0, 0);
		root->setSpacing(0);
		root->addWidget(buildHeader());
		root->addWidget(buildUpdateBanner());

		auto *nav_host = new QWidget(this);
		auto *nav_host_layout = new QHBoxLayout(nav_host);
		nav_host_layout->setContentsMargins(20, 2, 20, 10);
		nav_host_layout->setSpacing(0);
		auto *track = new QFrame(nav_host);
		track->setObjectName(QStringLiteral("segmentTrack"));
		auto *track_layout = new QHBoxLayout(track);
		track_layout->setContentsMargins(3, 3, 3, 3);
		track_layout->setSpacing(2);
		segment_group_ = new QButtonGroup(this);
		segment_group_->setExclusive(true);
		const std::pair<const char *, const char *> tabs[] = {
			{"MuteAd.Settings.Tab.Filters", "Ad blocking"},
			{"MuteAd.Settings.Tab.Store", "Filter store"},
			{"MuteAd.Settings.Tab.Advanced", "Advanced"},
			{"MuteAd.Settings.Tab.Stats", "Blocking stats"},
		};
		for (int i = 0; i < 4; ++i) {
			auto *button = new QPushButton(T(tabs[i].first, tabs[i].second), track);
			button->setObjectName(QStringLiteral("segmentButton"));
			button->setCheckable(true);
			button->setCursor(Qt::PointingHandCursor);
			button->setMinimumHeight(30);
			button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
			segment_group_->addButton(button, i);
			track_layout->addWidget(button, 1);
			connect(button, &QPushButton::clicked, this, [this, i] {
				stack_->setCurrentIndex(i);
				if (i == 1)
					EnsureStoreTab();
			});
		}
		segment_group_->button(0)->setChecked(true);
		nav_host_layout->addWidget(track);
		root->addWidget(nav_host);

		stack_ = new QStackedWidget(this);
		stack_->addWidget(buildFiltersTab());
		stack_->addWidget(buildStoreTab());
		stack_->addWidget(buildAdvancedTab());
		stack_->addWidget(buildStatsTab());
		root->addWidget(stack_, 1);

		auto *line = new QFrame(this);
		line->setObjectName(QStringLiteral("bottomLine"));
		line->setFixedHeight(1);
		root->addWidget(line);

		auto *bottom = new QWidget(this);
		auto *bottom_layout = new QHBoxLayout(bottom);
		bottom_layout->setContentsMargins(20, 10, 20, 14);
		bottom_layout->setSpacing(8);
		auto *meta_col = new QVBoxLayout();
		meta_col->setSpacing(2);
		update_status_ = new QLabel(bottom);
		update_status_->setObjectName(QStringLiteral("metaLabel"));
		save_status_ = new QLabel(bottom);
		save_status_->setObjectName(QStringLiteral("metaLabel"));
		save_status_->setVisible(false);
		meta_col->addWidget(update_status_);
		meta_col->addWidget(save_status_);
		bottom_layout->addLayout(meta_col);
		bottom_layout->addStretch(1);
		update_button_ = new QPushButton(T("MuteAd.Settings.UpdateNow", "Update now"), bottom);
		update_button_->setObjectName(QStringLiteral("ghostButton"));
		open_folder_button_ = new QPushButton(T("MuteAd.Settings.OpenFolder", "Open folder"), bottom);
		open_folder_button_->setObjectName(QStringLiteral("ghostButton"));
		close_button_ = new QPushButton(T("MuteAd.Settings.Close", "Close"), bottom);
		close_button_->setObjectName(QStringLiteral("secondaryButton"));
		save_button_ = new QPushButton(T("MuteAd.Settings.Save", "Save"), bottom);
		save_button_->setObjectName(QStringLiteral("saveButton"));
		save_button_->setDefault(true);
		bottom_layout->addWidget(update_button_);
		bottom_layout->addWidget(open_folder_button_);
		bottom_layout->addSpacing(4);
		bottom_layout->addWidget(close_button_);
		bottom_layout->addWidget(save_button_);
		root->addWidget(bottom);

		connect(save_button_, &QPushButton::clicked, this, [this] { Save(); });
		connect(close_button_, &QPushButton::clicked, this, [this] { accept(); });
		connect(update_button_, &QPushButton::clicked, this, [this] { UpdateNow(); });
		connect(open_folder_button_, &QPushButton::clicked, this, [this] { OpenFolder(); });

		presets_ = BuildPresets();
		LoadFromSettings();
		RefreshStats();

		auto *timer = new QTimer(this);
		connect(timer, &QTimer::timeout, this, [this] {
			RefreshStatus();
			RefreshStats();
			if (store_tab_opened_) {
				RefreshStoreStatus();
				const uint64_t serial = FilterService::Instance().CatalogSerial();
				if (serial != last_catalog_serial_) {
					last_catalog_serial_ = serial;
					LoadOfficialCatalog();
					if (stack_->currentIndex() == 1)
						RefreshStoreList();
				}
			}
		});
		timer->start(1500);

		update_timer_ = new QTimer(this);
		connect(update_timer_, &QTimer::timeout, this, [this] { PollUpdateCheck(); });
		update_timer_->start(200);
		StartUpdateCheck();
		PollUpdateCheck();
	}

private:
	void applyStyle()
	{
		setStyleSheet(QString::fromUtf8(R"QSS(
			QDialog { background-color: #1C1D21; }
			QLabel { color: #F1F2F4; font-size: 13px; }
			QLabel#headerTitle { font-size: 15px; font-weight: 600; color: #F1F2F4; }
			QFrame#updateBanner { background-color: #23283B; border: 1px solid #4F63B8; border-radius: 8px; }
			QLabel#updateBannerTitle { font-size: 13px; font-weight: 600; color: #E8ECF8; }
			QLabel#updateBannerSubtitle { font-size: 11px; color: #A9B1C6; }
			QPushButton#updateBannerButton { background-color: #6378D6; color: #FFFFFF; border: none; border-radius: 7px; padding: 7px 14px; font-size: 12px; font-weight: 600; }
			QPushButton#updateBannerButton:hover { background-color: #7488E3; }
			QPushButton#updateBannerButton:pressed { background-color: #5266C0; }
			QPushButton#updateBannerDismiss { background: transparent; color: #A9B1C6; border: none; border-radius: 6px; padding: 2px 6px; font-size: 16px; }
			QPushButton#updateBannerDismiss:hover { color: #E8ECF8; background-color: rgba(255,255,255,0.06); }
			QLabel#metaLabel { font-size: 11px; color: #6E747E; }
			QLabel#mutedLabel { font-size: 11px; color: #9AA0A9; }
			QLabel#sectionLabel { font-size: 12px; font-weight: 600; color: #F1F2F4; }
			QLabel#rowName { font-size: 13px; color: #F1F2F4; }
			QLabel#rowDesc { font-size: 11px; color: #9AA0A9; }
			QLabel#tagLabel { font-size: 10px; color: #9AA0A9; background-color: rgba(255,255,255,0.06); border-radius: 5px; padding: 2px 7px; }
			QLabel#statNumber { font-size: 22px; font-weight: 600; color: #F1F2F4; }
			QLabel#statTitle { font-size: 11px; color: #9AA0A9; }
			QLabel#dotOn { background-color: #3FB984; border-radius: 4px; }
			QLabel#dotOff { background-color: #5A606B; border-radius: 4px; }
			QFrame#segmentTrack { background-color: #151619; border-radius: 8px; }
			QPushButton#segmentButton { background: transparent; color: #9AA0A9; border: none; border-radius: 6px; padding: 5px 12px; font-size: 13px; }
			QPushButton#segmentButton:hover { color: #F1F2F4; }
			QPushButton#segmentButton:checked { background-color: #2B2E35; color: #F1F2F4; font-weight: 600; }
			QFrame#surface { background-color: #24262B; border: 1px solid rgba(255,255,255,0.06); border-radius: 10px; }
			QFrame#row { background-color: #24262B; border: 1px solid rgba(255,255,255,0.06); border-radius: 7px; }
			QFrame#row:hover { background-color: #2B2E35; }
			QFrame#statCard { background-color: #24262B; border: 1px solid rgba(255,255,255,0.06); border-radius: 10px; }
			QFrame#bottomLine { background-color: rgba(255,255,255,0.06); border: none; }
			QLineEdit, QPlainTextEdit, QComboBox {
				background-color: #24262B;
				color: #F1F2F4;
				border: 1px solid rgba(255,255,255,0.06);
				border-radius: 7px;
				padding: 6px 9px;
				font-size: 13px;
				selection-background-color: #5266C0;
			}
			QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus { border: 1px solid #6378D6; }
			QComboBox::drop-down { border: none; width: 22px; }
			QComboBox QAbstractItemView { background-color: #24262B; color: #F1F2F4; border: 1px solid rgba(255,255,255,0.10); selection-background-color: #2B2E35; }
			QPushButton#ghostButton { background: transparent; color: #9AA0A9; border: none; border-radius: 7px; padding: 6px 10px; font-size: 13px; }
			QPushButton#ghostButton:hover { background-color: #24262B; color: #F1F2F4; }
			QPushButton#ghostButton:pressed { background-color: #2B2E35; }
			QPushButton#secondaryButton { background-color: #24262B; color: #F1F2F4; border: 1px solid rgba(255,255,255,0.06); border-radius: 7px; padding: 6px 14px; font-size: 13px; }
			QPushButton#secondaryButton:hover { background-color: #2B2E35; }
			QPushButton#secondaryButton:pressed { background-color: #151619; }
			QPushButton#saveButton { background-color: #6378D6; color: #FFFFFF; border: none; border-radius: 7px; padding: 6px 16px; font-size: 13px; font-weight: 600; }
			QPushButton#saveButton:hover { background-color: #7487E0; }
			QPushButton#saveButton:pressed { background-color: #5266C0; }
			QPushButton#installButton { background-color: #2B2E35; color: #F1F2F4; border: 1px solid rgba(255,255,255,0.06); border-radius: 7px; padding: 5px 12px; font-size: 12px; }
			QPushButton#installButton:hover { background-color: #343842; }
			QPushButton#installButton:disabled { color: #6E747E; }
			QPushButton#ghostSmall { background: transparent; color: #9AA0A9; border: none; border-radius: 6px; padding: 4px 7px; font-size: 11px; }
			QPushButton#ghostSmall:hover { background-color: rgba(224,108,117,0.14); color: #E06C75; }
			QPushButton#chipButton { background-color: #24262B; color: #9AA0A9; border: 1px solid rgba(255,255,255,0.06); border-radius: 7px; padding: 3px 10px; font-size: 11px; }
			QPushButton#chipButton:hover { color: #F1F2F4; background-color: #2B2E35; }
			QPushButton#chipButton:checked { background-color: #2B2E35; color: #F1F2F4; border: 1px solid rgba(255,255,255,0.12); }
			QScrollArea { background: transparent; border: none; }
			QWidget#scrollContent { background: transparent; }
			QProgressBar#bar { background-color: #2B2E35; border: none; border-radius: 3px; }
			QProgressBar#bar::chunk { background-color: #6378D6; border-radius: 3px; }
			QScrollBar:vertical { background: transparent; width: 9px; margin: 0; }
			QScrollBar::handle:vertical { background: #343842; border-radius: 4px; min-height: 24px; }
			QScrollBar::handle:vertical:hover { background: #454A55; }
			QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
		)QSS"));
	}

	QWidget *buildHeader()
	{
		auto *header = new QWidget(this);
		auto *layout = new QHBoxLayout(header);
		layout->setContentsMargins(20, 12, 20, 8);
		layout->setSpacing(8);
		auto *title = new QLabel(T("MuteAd.Settings.Title", "MuteAd Settings"), header);
		title->setObjectName(QStringLiteral("headerTitle"));
		auto *version = new QLabel(QStringLiteral("v") + QString::fromLatin1(MUTEAD_VERSION), header);
		version->setObjectName(QStringLiteral("metaLabel"));
		layout->addWidget(title);
		layout->addStretch(1);
		layout->addWidget(version);
		return header;
	}

	QWidget *buildUpdateBanner()
	{
		auto *host = new QWidget(this);
		host->setVisible(false);
		auto *host_layout = new QHBoxLayout(host);
		host_layout->setContentsMargins(20, 0, 20, 8);
		host_layout->setSpacing(0);
		auto *card = new QFrame(host);
		card->setObjectName(QStringLiteral("updateBanner"));
		auto *layout = new QHBoxLayout(card);
		layout->setContentsMargins(14, 10, 14, 10);
		layout->setSpacing(10);
		auto *text_col = new QVBoxLayout();
		text_col->setSpacing(2);
		update_title_ = new QLabel(card);
		update_title_->setObjectName(QStringLiteral("updateBannerTitle"));
		update_subtitle_ = new QLabel(card);
		update_subtitle_->setObjectName(QStringLiteral("updateBannerSubtitle"));
		update_subtitle_->setWordWrap(true);
		text_col->addWidget(update_title_);
		text_col->addWidget(update_subtitle_);
		layout->addLayout(text_col, 1);
		update_banner_button_ =
			new QPushButton(T("MuteAd.Update.Get", "Get the update"), card);
		update_banner_button_->setObjectName(QStringLiteral("updateBannerButton"));
		update_banner_button_->setCursor(Qt::PointingHandCursor);
		update_dismiss_button_ = new QPushButton(QString::fromUtf8("\xC3\x97"), card);
		update_dismiss_button_->setObjectName(QStringLiteral("updateBannerDismiss"));
		update_dismiss_button_->setCursor(Qt::PointingHandCursor);
		update_dismiss_button_->setToolTip(
			T("MuteAd.Update.Dismiss", "Dismiss update notification"));
		layout->addWidget(update_banner_button_, 0, Qt::AlignVCenter);
		layout->addWidget(update_dismiss_button_, 0, Qt::AlignTop);
		host_layout->addWidget(card);
		connect(update_banner_button_, &QPushButton::clicked, this, [this] {
			if (!update_url_.isEmpty())
				QDesktopServices::openUrl(QUrl(update_url_));
		});
		connect(update_dismiss_button_, &QPushButton::clicked, this, [this] {
			banner_dismissed_ = true;
			if (update_banner_host_)
				update_banner_host_->setVisible(false);
		});
		update_banner_host_ = host;
		return host;
	}

	void StartUpdateCheck()
	{
		auto state = UpdateState();
		{
			std::lock_guard<std::mutex> lock(state->mutex);
			if (state->running || state->done)
				return;
			state->running = true;
		}
		const std::string user_agent = std::string("MuteAd/") + MUTEAD_VERSION;
		const std::string log_notice_pattern = obs_module_text("MuteAd.Update.LogNotice");
		std::thread([state, user_agent, log_notice_pattern] {
			std::string body;
			const bool ok = FilterService::Instance().HttpGetSmall(
				"https://api.github.com/repos/Bitgaram-vtuber/obs-mutead-browser/releases/latest",
				user_agent, 3000, 512 * 1024, body);
			bool has_update = false;
			std::string version;
			std::string html_url;
			if (ok && !body.empty()) {
				std::string tag_name;
				if (ExtractJsonStringField(body, "tag_name", tag_name) &&
				    ExtractJsonStringField(body, "html_url", html_url)) {
					tag_name = TrimCopy(tag_name);
					if (!tag_name.empty() && (tag_name[0] == 'v' || tag_name[0] == 'V'))
						tag_name.erase(0, 1);
					html_url = TrimCopy(html_url);
					if (IsNewerVersion(tag_name, MUTEAD_VERSION) &&
					    IsHttpOrHttpsUrl(html_url)) {
						has_update = true;
						version = tag_name;
					}
				}
			}
			{
				std::lock_guard<std::mutex> lock(state->mutex);
				state->running = false;
				state->done = true;
				state->has_update = has_update;
				state->version = version;
				state->url = html_url;
			}
			if (has_update) {
				const std::string notice = FormatUpdateLogNotice(log_notice_pattern, version,
										 MUTEAD_VERSION, html_url);
				blog(LOG_INFO, "%s", notice.c_str());
			} else if (!ok) {
				blog(LOG_DEBUG, "[MuteAd] Update check skipped or failed (offline/rate-limited).");
			} else {
				blog(LOG_DEBUG, "[MuteAd] Update check: up to date (v%s).", MUTEAD_VERSION);
			}
		}).detach();
	}

	void PollUpdateCheck()
	{
		auto state = UpdateState();
		bool done = false;
		bool has_update = false;
		std::string version;
		std::string url;
		{
			std::lock_guard<std::mutex> lock(state->mutex);
			done = state->done;
			has_update = state->has_update;
			version = state->version;
			url = state->url;
		}
		if (!done)
			return;
		if (update_timer_)
			update_timer_->stop();
		if (!has_update || version.empty() || !IsHttpOrHttpsUrl(url))
			return;
		{
			std::function<void(bool)> callback;
			{
				std::lock_guard<std::mutex> lock(g_tools_menu_mutex);
				callback = g_tools_menu_update_callback;
			}
			if (callback)
				callback(true);
		}
		if (banner_dismissed_)
			return;
		update_title_->setText(
			T("MuteAd.Update.Title", "MuteAd %1 is out!").arg(ToQString(version)));
		update_subtitle_->setText(T(
			"MuteAd.Update.Subtitle",
			"Close OBS and run the new installer (.exe) to keep all your settings and filters!"));
		update_url_ = ToQString(url);
		update_banner_host_->setVisible(true);
	}

	QScrollArea *makeScroll(QWidget *parent, QWidget *&content, QVBoxLayout *&layout)
	{
		auto *scroll = new QScrollArea(parent);
		scroll->setWidgetResizable(true);
		scroll->setFrameShape(QFrame::NoFrame);
		scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		scroll->viewport()->setAutoFillBackground(false);
		content = new QWidget(scroll);
		content->setObjectName(QStringLiteral("scrollContent"));
		layout = new QVBoxLayout(content);
		layout->setContentsMargins(0, 0, 6, 0);
		layout->setSpacing(6);
		scroll->setWidget(content);
		return scroll;
	}

	QWidget *buildFiltersTab()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(20, 8, 20, 10);
		layout->setSpacing(10);

		auto *top = new QFrame(page);
		top->setObjectName(QStringLiteral("surface"));
		auto *top_layout = new QVBoxLayout(top);
		top_layout->setContentsMargins(14, 12, 14, 12);
		top_layout->setSpacing(8);

		auto *variant_row = new QHBoxLayout();
		variant_row->setSpacing(10);
		auto *variant_label = new QLabel(T("MuteAd.Settings.Variant", "Filter list"), top);
		variant_label->setObjectName(QStringLiteral("mutedLabel"));
		variant_ = new QComboBox(top);
		variant_->addItem(T("MuteAdSource.Filter.Variant.Unified", "Korean + YouTube ads (recommended)"),
				  QStringLiteral("unified"));
		variant_->addItem(T("MuteAdSource.Filter.Variant.Standard", "Korean sites only"),
				  QStringLiteral("standard"));
		variant_->addItem(T("MuteAdSource.Filter.Variant.Classic", "Classic (legacy list)"),
				  QStringLiteral("classic"));
		variant_->setMinimumWidth(280);
		variant_row->addWidget(variant_label);
		variant_row->addWidget(variant_, 1);
		top_layout->addLayout(variant_row);

		auto make_toggle_row = [this, top, top_layout](const char *key, const char *fallback, ToggleSwitch *&sw) {
			auto *row = new QHBoxLayout();
			row->setSpacing(10);
			auto *label = new QLabel(T(key, fallback), top);
			sw = new ToggleSwitch(top);
			row->addWidget(label, 1);
			row->addWidget(sw);
			top_layout->addLayout(row);
		};
		make_toggle_row("MuteAd.Settings.CrackleEnabled", "Use Chzzk ad-removal script (crackle)",
				crackle_);
		auto *crackle_helper = new QLabel(
			T("MuteAd.Settings.Helper.Crackle",
			  "Only runs on Chzzk (chzzk.naver.com), NAVER's live streaming platform in Korea — safe to leave on or off, no effect on YouTube or Twitch."),
			top);
		crackle_helper->setObjectName(QStringLiteral("rowDesc"));
		crackle_helper->setWordWrap(true);
		top_layout->addWidget(crackle_helper);
		make_toggle_row("MuteAdSource.Filter.PopupBlock", "Block pop-up windows", popup_);
		make_toggle_row("MuteAdSource.Filter.Cosmetic", "Hide empty ad spaces cleanly", cosmetic_);
		layout->addWidget(top);

		auto *installed_title = new QLabel(T("MuteAd.Settings.InstalledTitle", "Installed filters & scripts"),
						   page);
		installed_title->setObjectName(QStringLiteral("sectionLabel"));
		layout->addWidget(installed_title);

		installed_scroll_ = makeScroll(page, installed_content_, installed_layout_);
		layout->addWidget(installed_scroll_, 1);

		connect(variant_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
			if (loading_)
				return;
			working_settings_.variant = ToStdString(variant_->currentData().toString());
			ApplyWorking();
		});
		connect(crackle_, &QAbstractButton::toggled, this, [this](bool checked) {
			if (loading_)
				return;
			working_settings_.crackle_enabled = checked;
			ApplyWorking();
		});
		connect(popup_, &QAbstractButton::toggled, this, [this](bool checked) {
			if (loading_)
				return;
			working_settings_.popup_block = checked;
			ApplyWorking();
		});
		connect(cosmetic_, &QAbstractButton::toggled, this, [this](bool checked) {
			if (loading_)
				return;
			working_settings_.cosmetic = checked;
			ApplyWorking();
		});
		return page;
	}

	QWidget *buildStoreTab()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(20, 8, 20, 10);
		layout->setSpacing(8);

		store_search_ = new QLineEdit(page);
		store_search_->setPlaceholderText(T("MuteAd.Settings.StoreSearch", "Search filters"));
		store_search_->setClearButtonEnabled(true);
		layout->addWidget(store_search_);

		auto *chips_row = new QHBoxLayout();
		chips_row->setSpacing(6);
		store_chip_group_ = new QButtonGroup(this);
		store_chip_group_->setExclusive(true);
		const std::pair<const char *, const char *> chips[] = {
			{"MuteAd.Settings.StoreChip.All", "All"},
			{"MuteAd.Settings.StoreChip.Recommended", "Recommended"},
			{"MuteAd.Settings.StoreChip.Filter", "Filters"},
			{"MuteAd.Settings.StoreChip.Script", "Scripts"},
			{"MuteAd.Settings.StoreChip.Region", "Regional"},
		};
		const char *chip_ids[] = {"all", "recommended", "filter", "script", "region"};
		for (int i = 0; i < 5; ++i) {
			auto *chip = new QPushButton(T(chips[i].first, chips[i].second), page);
			chip->setObjectName(QStringLiteral("chipButton"));
			chip->setCheckable(true);
			chip->setCursor(Qt::PointingHandCursor);
			store_chip_group_->addButton(chip, i);
			chips_row->addWidget(chip);
			const QString id = QString::fromLatin1(chip_ids[i]);
			connect(chip, &QPushButton::clicked, this, [this, id] {
				store_chip_ = id;
				RefreshStoreList();
			});
		}
		store_chip_group_->button(0)->setChecked(true);
		chips_row->addStretch(1);
		layout->addLayout(chips_row);

		auto *hint = new QLabel(
			T("MuteAd.Settings.StoreHint",
			  "The defaults are enough. Pick what fits your setup."),
			page);
		hint->setObjectName(QStringLiteral("mutedLabel"));
		hint->setWordWrap(true);
		layout->addWidget(hint);

		store_status_ = new QLabel(page);
		store_status_->setObjectName(QStringLiteral("mutedLabel"));
		store_status_->setWordWrap(true);
		store_status_->setVisible(false);
		layout->addWidget(store_status_);

		store_scroll_ = makeScroll(page, store_content_, store_layout_);
		layout->addWidget(store_scroll_, 1);

		connect(store_search_, &QLineEdit::textChanged, this, [this](const QString &) {
			if (store_tab_opened_)
				RefreshStoreList();
		});
		return page;
	}

	QWidget *buildAdvancedTab()
	{
		auto *page = new QWidget(this);
		auto *page_layout = new QVBoxLayout(page);
		page_layout->setContentsMargins(20, 8, 20, 10);
		page_layout->setSpacing(0);

		QWidget *content = nullptr;
		QVBoxLayout *layout = nullptr;
		auto *scroll = makeScroll(page, content, layout);
		layout->setSpacing(10);
		page_layout->addWidget(scroll, 1);

		auto make_section = [content, layout](const char *key, const char *fallback) {
			auto *card = new QFrame(content);
			card->setObjectName(QStringLiteral("surface"));
			auto *card_layout = new QVBoxLayout(card);
			card_layout->setContentsMargins(14, 12, 14, 12);
			card_layout->setSpacing(7);
			auto *title = new QLabel(T(key, fallback), card);
			title->setObjectName(QStringLiteral("sectionLabel"));
			card_layout->addWidget(title);
			layout->addWidget(card);
			return std::pair<QFrame *, QVBoxLayout *>(card, card_layout);
		};

		// Exception sites.
		{
			auto section = make_section("MuteAd.Settings.Advanced.WhitelistTitle", "Exception sites");
			whitelist_ = new QPlainTextEdit(section.first);
			whitelist_->setPlaceholderText(QStringLiteral("https://www.youtube.com/watch?v=..."));
			whitelist_->setMinimumHeight(86);
			section.second->addWidget(whitelist_);
			auto *hint = new QLabel(
				T("MuteAd.Settings.WhitelistHint",
				  "You can paste a full URL — only the site domain is saved. (e.g. youtube.com)"),
				section.first);
			hint->setObjectName(QStringLiteral("mutedLabel"));
			hint->setWordWrap(true);
			section.second->addWidget(hint);
		}

		// Custom filter URLs.
		{
			auto section = make_section("MuteAd.Settings.Advanced.CustomUrlsTitle", "Custom filter URLs");
			auto *url_row = new QHBoxLayout();
			url_row->setSpacing(6);
			external_input_ = new QLineEdit(section.first);
			external_input_->setPlaceholderText(
				T("MuteAd.Settings.Advanced.CustomUrlPlaceholder", "https://example.com/filter.txt"));
			external_add_button_ = new QPushButton(
				T("MuteAd.Settings.Advanced.Add", "Add"), section.first);
			external_add_button_->setObjectName(QStringLiteral("secondaryButton"));
			url_row->addWidget(external_input_, 1);
			url_row->addWidget(external_add_button_);
			section.second->addLayout(url_row);
			external_status_ = new QLabel(section.first);
			external_status_->setObjectName(QStringLiteral("mutedLabel"));
			external_status_->setWordWrap(true);
			external_status_->setVisible(false);
			section.second->addWidget(external_status_);
			external_rows_host_ = new QWidget(section.first);
			external_rows_layout_ = new QVBoxLayout(external_rows_host_);
			external_rows_layout_->setContentsMargins(0, 0, 0, 0);
			external_rows_layout_->setSpacing(6);
			section.second->addWidget(external_rows_host_);
		}

		// Custom rules.
		{
			auto section = make_section("MuteAdSource.Filter.CustomRules", "Custom filter rules");
			custom_rules_ = new QPlainTextEdit(section.first);
			custom_rules_->setMinimumHeight(96);
			section.second->addWidget(custom_rules_);
			auto *hint = new QLabel(
				T("MuteAd.Settings.Advanced.CustomRulesHint",
				  "Enter one rule per line."),
				section.first);
			hint->setObjectName(QStringLiteral("mutedLabel"));
			section.second->addWidget(hint);
		}

		// Browser login & cookies reset.
		{
			auto section = make_section("MuteAd.Settings.BrowserDataTitle", "Browser data");
			auto *hint = new QLabel(
				T("MuteAd.Settings.BrowserDataHint",
				  "Clears only logins, cookies and history — filters, rules and block stats stay intact."),
				section.first);
			hint->setObjectName(QStringLiteral("mutedLabel"));
			hint->setWordWrap(true);
			section.second->addWidget(hint);
			auto *row = new QHBoxLayout();
			row->setSpacing(8);
			clear_browser_data_button_ = new QPushButton(
				T("MuteAd.Settings.ClearBrowserData", "Clear browser login & cookies"),
				section.first);
			clear_browser_data_button_->setObjectName(QStringLiteral("secondaryButton"));
			clear_browser_data_button_->setCursor(Qt::PointingHandCursor);
			row->addWidget(clear_browser_data_button_);
			row->addStretch(1);
			section.second->addLayout(row);
			connect(clear_browser_data_button_, &QPushButton::clicked, this, [this] {
				ClearBrowserDataDialog dialog(this);
				dialog.exec();
			});
		}

		layout->addStretch(1);
		connect(external_add_button_, &QPushButton::clicked, this, [this] { AddExternalFilter(); });
		connect(external_input_, &QLineEdit::returnPressed, this, [this] { AddExternalFilter(); });
		return page;
	}

	QWidget *buildStatsTab()
	{
		auto *page = new QWidget(this);
		auto *layout = new QVBoxLayout(page);
		layout->setContentsMargins(20, 8, 20, 10);
		layout->setSpacing(10);

		auto *cards = new QHBoxLayout();
		cards->setSpacing(10);
		auto make_card = [page](const char *key, const char *fallback, QLabel *&number_label) {
			auto *card = new QFrame(page);
			card->setObjectName(QStringLiteral("statCard"));
			auto *card_layout = new QVBoxLayout(card);
			card_layout->setContentsMargins(14, 10, 14, 10);
			card_layout->setSpacing(2);
			number_label = new QLabel(QStringLiteral("0"), card);
			number_label->setObjectName(QStringLiteral("statNumber"));
			auto *title = new QLabel(T(key, fallback), card);
			title->setObjectName(QStringLiteral("statTitle"));
			card_layout->addWidget(number_label);
			card_layout->addWidget(title);
			return card;
		};
		cards->addWidget(make_card("MuteAd.Settings.StatsTotal", "Total blocked", stats_total_number_), 1);
		cards->addWidget(make_card("MuteAd.Settings.StatsToday", "Today", stats_today_number_), 1);
		cards->addWidget(make_card("MuteAd.Settings.Stats.ActiveFilters", "Active filters",
					   stats_active_number_),
				 1);
		layout->addLayout(cards);

		auto *top_title = new QLabel(T("MuteAd.Settings.TopTitle", "Top 10 sites blocked"), page);
		top_title->setObjectName(QStringLiteral("sectionLabel"));
		layout->addWidget(top_title);

		QWidget *content = nullptr;
		auto *scroll = makeScroll(page, content, stats_rows_layout_);
		stats_rows_layout_->setSpacing(7);
		layout->addWidget(scroll, 1);

		auto *stats_buttons = new QHBoxLayout();
		clear_stats_button_ = new QPushButton(T("MuteAd.Settings.ClearStats", "Clear stats"), page);
		clear_stats_button_->setObjectName(QStringLiteral("ghostButton"));
		stats_buttons->addWidget(clear_stats_button_);
		stats_buttons->addStretch(1);
		layout->addLayout(stats_buttons);
		connect(clear_stats_button_, &QPushButton::clicked, this, [this] { ClearStats(); });
		return page;
	}

	std::vector<CatalogItem> BuildPresets() const
	{
		auto make = [](const QString &id, const QString &name, const char *desc_key, const char *desc_fallback,
			       const QString &kind, const QStringList &urls, const QString &builtin_key,
			       bool recommended, bool region) {
			CatalogItem item;
			item.id = id;
			item.name = name;
			item.desc = T(desc_key, desc_fallback);
			item.kind = kind;
			item.urls = urls;
			item.builtin_key = builtin_key;
			item.recommended = recommended;
			item.region = region;
			return item;
		};
		const QString filter = QStringLiteral("filter");
		const QString script = QStringLiteral("script");
		std::vector<CatalogItem> items;
		items.push_back(make(
			QStringLiteral("filterslists-ko-unified"), QStringLiteral("filterslists-KO Unified"),
			"MuteAd.Settings.Preset.filterslists-ko-unified.Desc",
			"Recommended default list covering Korean sites and YouTube ads", filter,
			QStringList()
				<< QStringLiteral(
					   "https://cdn.jsdelivr.net/npm/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt")
				<< QStringLiteral(
					   "https://unpkg.com/@filteringdev/filterslists-ko@latest/dist/filterslist-uBlockOrigin-unified.txt"),
			QStringLiteral("variant"), true, false));
		items.push_back(make(
			QStringLiteral("easylist"), QStringLiteral("EasyList"),
			"MuteAd.Settings.Preset.easylist.Desc",
			"The standard ad-blocking list for major sites worldwide", filter,
			QStringList() << QStringLiteral("https://easylist.to/easylist/easylist.txt")
				      << QStringLiteral(
					 "https://ublockorigin.github.io/uAssetsCDN/thirdparties/easylist.txt"),
			QStringLiteral("easylist"), true, false));
		items.push_back(make(
			QStringLiteral("easyprivacy"), QStringLiteral("EasyPrivacy"),
			"MuteAd.Settings.Preset.easyprivacy.Desc",
			"Blocks privacy trackers and analytics scripts", filter,
			QStringList() << QStringLiteral("https://easylist.to/easylist/easyprivacy.txt")
				      << QStringLiteral(
					 "https://ublockorigin.github.io/uAssetsCDN/thirdparties/easyprivacy.txt"),
			QStringLiteral("easyprivacy"), true, false));
		items.push_back(make(
			QStringLiteral("crackle"), QStringLiteral("crackle (치지직)"),
			"MuteAd.Settings.Preset.crackle.Desc",
			"Userscript that skips Chzzk pre-roll and mid-roll ads", script,
			QStringList()
				<< QStringLiteral(
					   "https://cdn.jsdelivr.net/npm/@filteringdev/crackle@latest/dist/crackle.user.js")
				<< QStringLiteral(
					   "https://unpkg.com/@filteringdev/crackle@latest/dist/crackle.user.js"),
			QStringLiteral("crackle"), true, false));
		items.push_back(make(
			QStringLiteral("fanboy-annoyance"), QStringLiteral("Fanboy's Annoyance List"),
			"MuteAd.Settings.Preset.fanboy-annoyance.Desc",
			"Hides annoying in-page banners and nag elements", filter,
			QStringList()
				<< QStringLiteral("https://secure.fanboy.co.nz/fanboy-annoyance.txt")
				<< QStringLiteral(
					   "https://ublockorigin.github.io/uAssetsCDN/filters/annoyances.min.txt"),
			QString(), false, false));
		items.push_back(make(
			QStringLiteral("adguard-annoyances"), QStringLiteral("AdGuard Annoyances"),
			"MuteAd.Settings.Preset.adguard-annoyances.Desc",
			"Broadly removes cookie banners, popups and annoyances", filter,
			QStringList()
				<< QStringLiteral("https://filters.adtidy.org/extension/ublock/filters/14.txt"),
			QString(), false, false));
		items.push_back(make(
			QStringLiteral("ublock-filters"), QStringLiteral("uBlock filters"),
			"MuteAd.Settings.Preset.ublock-filters.Desc",
			"Official uBlock Origin ad-blocking filter", filter,
			QStringList()
				<< QStringLiteral("https://ublockorigin.github.io/uAssets/filters/filters.txt")
				<< QStringLiteral(
					   "https://ublockorigin.github.io/uAssetsCDN/filters/filters.min.txt"),
			QString(), false, false));
		items.push_back(make(
			QStringLiteral("adguard-base"), QStringLiteral("AdGuard Base"),
			"MuteAd.Settings.Preset.adguard-base.Desc",
			"Combines EasyList with AdGuard English ad blocking", filter,
			QStringList()
				<< QStringLiteral("https://filters.adtidy.org/extension/ublock/filters/2.txt"),
			QString(), false, false));
		items.push_back(make(
			QStringLiteral("legitimate-url-shortener"), QStringLiteral("Legitimate URL Shortener"),
			"MuteAd.Settings.Preset.legitimate-url-shortener.Desc",
			"Cleans tracking URL parameters for shorter links", filter,
			QStringList()
				<< QStringLiteral(
					   "https://raw.githubusercontent.com/DandelionSprout/adfilt/master/LegitimateURLShortener.txt")
				<< QStringLiteral(
					   "https://cdn.jsdelivr.net/gh/DandelionSprout/adfilt@master/LegitimateURLShortener.txt"),
			QString(), false, false));
		items.push_back(make(
			QStringLiteral("easylist-germany"), QStringLiteral("EasyList Germany"),
			"MuteAd.Settings.Preset.easylist-germany.Desc",
			"Ad blocking for German-language sites", filter,
			QStringList()
				<< QStringLiteral("https://easylist-downloads.adblockplus.org/easylistgermany.txt")
				<< QStringLiteral("https://filters.adtidy.org/extension/ublock/filters/107.txt"),
			QString(), false, true));
		items.push_back(make(
			QStringLiteral("liste-fr"), QStringLiteral("Liste FR"),
			"MuteAd.Settings.Preset.liste-fr.Desc", "Ad blocking for French-language sites", filter,
			QStringList()
				<< QStringLiteral("https://easylist-downloads.adblockplus.org/liste_fr.txt")
				<< QStringLiteral("https://filters.adtidy.org/extension/ublock/filters/16.txt"),
			QString(), false, true));
		items.push_back(make(
			QStringLiteral("adguard-japanese"), QStringLiteral("AdGuard Japanese"),
			"MuteAd.Settings.Preset.adguard-japanese.Desc",
			"Ad blocking for Japanese-language sites", filter,
			QStringList()
				<< QStringLiteral("https://filters.adtidy.org/extension/ublock/filters/7.txt"),
			QString(), false, true));
		items.push_back(make(
			QStringLiteral("easylist-china"), QStringLiteral("EasyList China"),
			"MuteAd.Settings.Preset.easylist-china.Desc",
			"Ad blocking for Chinese-language sites", filter,
			QStringList()
				<< QStringLiteral("https://easylist-downloads.adblockplus.org/easylistchina.txt")
				<< QStringLiteral("https://filters.adtidy.org/extension/ublock/filters/104.txt"),
			QString(), false, true));
		return items;
	}

	void ClearLayout(QLayout *layout)
	{
		while (layout && layout->count() > 0) {
			QLayoutItem *item = layout->takeAt(0);
			if (!item)
				break;
			if (QWidget *widget = item->widget()) {
				widget->hide();
				widget->deleteLater();
			} else if (QLayout *child = item->layout()) {
				ClearLayout(child);
			}
			delete item;
		}
	}

	void AddRow(QVBoxLayout *layout, QWidget *parent, const QString &name, const QString &tag, bool enabled,
		    bool removable, const QString &tooltip, std::function<void(bool)> on_toggle,
		    std::function<void()> on_remove, const QString &subtitle = QString())
	{
		auto *row = new QFrame(parent);
		row->setObjectName(QStringLiteral("row"));
		row->setMinimumHeight(46);
		auto *outer_layout = new QVBoxLayout(row);
		outer_layout->setContentsMargins(11, 7, 9, 7);
		outer_layout->setSpacing(4);
		auto *row_layout = new QHBoxLayout();
		row_layout->setSpacing(8);
		auto *dot = new QLabel(row);
		dot->setObjectName(enabled ? QStringLiteral("dotOn") : QStringLiteral("dotOff"));
		dot->setFixedSize(8, 8);
		auto *name_label = new QLabel(name, row);
		name_label->setObjectName(QStringLiteral("rowName"));
		name_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		if (!tooltip.isEmpty())
			name_label->setToolTip(tooltip);
		auto *tag_label = new QLabel(tag, row);
		tag_label->setObjectName(QStringLiteral("tagLabel"));
		auto *toggle = new ToggleSwitch(row);
		toggle->setChecked(enabled);
		row_layout->addWidget(dot);
		row_layout->addWidget(name_label, 1);
		row_layout->addWidget(tag_label);
		row_layout->addSpacing(4);
		row_layout->addWidget(toggle);
		if (removable) {
			auto *remove = new QPushButton(T("MuteAd.Settings.Remove", "Remove"), row);
			remove->setObjectName(QStringLiteral("ghostSmall"));
			remove->setCursor(Qt::PointingHandCursor);
			row_layout->addWidget(remove);
			connect(remove, &QPushButton::clicked, this, [on_remove] {
				if (on_remove)
					on_remove();
			});
		}
		connect(toggle, &QAbstractButton::toggled, this, [this, on_toggle](bool checked) {
			if (loading_)
				return;
			if (on_toggle)
				on_toggle(checked);
		});
		outer_layout->addLayout(row_layout);
		if (!subtitle.isEmpty()) {
			auto *subtitle_label = new QLabel(subtitle, row);
			subtitle_label->setObjectName(QStringLiteral("rowDesc"));
			subtitle_label->setWordWrap(true);
			outer_layout->addWidget(subtitle_label);
		}
		layout->addWidget(row);
	}

	void RefreshInstalledList()
	{
		if (!installed_layout_)
			return;
		ClearLayout(installed_layout_);
		const QString filter_tag = T("MuteAd.Settings.TagFilter", "Filter");
		const QString script_tag = T("MuteAd.Settings.TagScript", "Script");
		const QString protect_tag = T("MuteAd.Settings.TagProtection", "Protection");

		AddRow(installed_layout_, installed_content_,
		       T("MuteAd.Settings.BasicProtection", "Basic protection"), protect_tag,
		       working_settings_.block_ads, false, QString(),
		       [this](bool checked) {
			       working_settings_.block_ads = checked;
			       ApplyWorking();
		       },
		       nullptr);
		AddRow(installed_layout_, installed_content_, VariantName(working_settings_.variant), filter_tag,
		       working_settings_.variant_enabled, false, QString(),
		       [this](bool checked) {
			       working_settings_.variant_enabled = checked;
			       if (variant_)
				       variant_->setEnabled(checked);
			       ApplyWorking();
		       },
		       nullptr,
		       T("MuteAd.Settings.Helper.FilterslistsKo",
			 "Korean sites + major global sites like YouTube (safe to keep on)."));
		AddRow(installed_layout_, installed_content_, QStringLiteral("EasyList"), filter_tag,
		       working_settings_.easylist, false, QString(),
		       [this](bool checked) {
			       working_settings_.easylist = checked;
			       ApplyWorking();
		       },
		       nullptr);
		AddRow(installed_layout_, installed_content_, QStringLiteral("EasyPrivacy"), filter_tag,
		       working_settings_.easyprivacy, false, QString(),
		       [this](bool checked) {
			       working_settings_.easyprivacy = checked;
			       ApplyWorking();
		       },
		       nullptr);
		AddRow(installed_layout_, installed_content_, QStringLiteral("uBlock Filters / Badware"),
		       filter_tag, working_settings_.badware, false, QString(),
		       [this](bool checked) {
			       working_settings_.badware = checked;
			       ApplyWorking();
		       },
		       nullptr);
		AddRow(installed_layout_, installed_content_, QStringLiteral("crackle (치지직)"), script_tag,
		       working_settings_.crackle_enabled, false, QString(),
		       [this](bool checked) {
			       working_settings_.crackle_enabled = checked;
			       if (crackle_) {
				       const QSignalBlocker blocker(crackle_);
				       crackle_->setChecked(checked);
			       }
			       ApplyWorking();
		       },
		       nullptr,
		       T("MuteAd.Settings.Helper.Crackle",
			 "Only runs on Chzzk (chzzk.naver.com), NAVER's live streaming platform in Korea — safe to leave on or off, no effect on YouTube or Twitch."));

		for (const auto &entry : working_settings_.store_filters) {
			const std::string key = entry.key;
			const QString name = !entry.name.empty() ? ToQString(entry.name)
								 : ToQString(entry.installed_url);
			const QString tag = entry.kind == "script" ? script_tag : filter_tag;
			const QString tooltip = !entry.description.empty() ? ToQString(entry.description)
									   : ToQString(entry.installed_url);
			AddRow(installed_layout_, installed_content_, name, tag, entry.enabled, true, tooltip,
			       [this, key](bool checked) {
				       for (auto &sf : working_settings_.store_filters) {
					       if (sf.key == key) {
						       sf.enabled = checked;
						       break;
					       }
				       }
				       ApplyWorking();
			       },
			       [this, key] { RemoveStoreFilter(key); });
		}

		for (const auto &url : working_settings_.custom_urls) {
			const std::string raw = url;
			const bool enabled =
				std::find(working_settings_.disabled_custom_urls.begin(),
					  working_settings_.disabled_custom_urls.end(),
					  raw) == working_settings_.disabled_custom_urls.end();
			AddRow(installed_layout_, installed_content_, ToQString(url), filter_tag, enabled, true,
			       ToQString(url),
			       [this, raw](bool checked) {
				       auto &off = working_settings_.disabled_custom_urls;
				       auto it = std::find(off.begin(), off.end(), raw);
				       if (checked) {
					       if (it != off.end())
						       off.erase(it);
				       } else if (it == off.end()) {
					       off.push_back(raw);
				       }
				       ApplyWorking();
			       },
			       [this, raw] { RemoveCustomUrl(raw); });
		}
		installed_layout_->addStretch(1);
	}

	void RefreshExternalList()
	{
		if (!external_rows_layout_)
			return;
		ClearLayout(external_rows_layout_);
		if (working_settings_.custom_urls.empty()) {
			auto *empty = new QLabel(
				T("MuteAd.Settings.Advanced.Empty", "No custom filter URLs yet."),
				external_rows_host_);
			empty->setObjectName(QStringLiteral("mutedLabel"));
			external_rows_layout_->addWidget(empty);
			return;
		}
		for (const auto &url : working_settings_.custom_urls) {
			const std::string raw = url;
			auto *row = new QFrame(external_rows_host_);
			row->setObjectName(QStringLiteral("row"));
			auto *row_layout = new QHBoxLayout(row);
			row_layout->setContentsMargins(10, 5, 8, 5);
			row_layout->setSpacing(8);
			auto *label = new QLabel(ToQString(url), row);
			label->setObjectName(QStringLiteral("rowName"));
			label->setTextInteractionFlags(Qt::TextSelectableByMouse);
			label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
			label->setToolTip(ToQString(url));
			auto *remove = new QPushButton(T("MuteAd.Settings.Remove", "Remove"), row);
			remove->setObjectName(QStringLiteral("ghostSmall"));
			remove->setCursor(Qt::PointingHandCursor);
			row_layout->addWidget(label, 1);
			row_layout->addWidget(remove);
			connect(remove, &QPushButton::clicked, this, [this, raw] { RemoveCustomUrl(raw); });
			external_rows_layout_->addWidget(row);
		}
	}

	void RefreshStoreList()
	{
		if (!store_layout_)
			return;
		ClearLayout(store_layout_);
		const QString query = store_search_ ? store_search_->text().trimmed().toLower() : QString();
		std::vector<CatalogItem> all = presets_;
		all.insert(all.end(), official_items_.begin(), official_items_.end());
		int shown = 0;
		for (const auto &item : all) {
			if (store_chip_ == QStringLiteral("recommended") && !item.recommended)
				continue;
			if (store_chip_ == QStringLiteral("filter") && item.kind != QStringLiteral("filter"))
				continue;
			if (store_chip_ == QStringLiteral("script") && item.kind != QStringLiteral("script"))
				continue;
			if (store_chip_ == QStringLiteral("region") && !item.region)
				continue;
			if (!query.isEmpty()) {
				const bool match = item.name.toLower().contains(query) ||
						   item.desc.toLower().contains(query) ||
						   item.id.toLower().contains(query);
				if (!match)
					continue;
			}
			++shown;
			auto *row = new QFrame(store_content_);
			row->setObjectName(QStringLiteral("row"));
			row->setMinimumHeight(58);
			auto *row_layout = new QHBoxLayout(row);
			row_layout->setContentsMargins(12, 8, 10, 8);
			row_layout->setSpacing(10);
			auto *text_col = new QVBoxLayout();
			text_col->setSpacing(2);
			auto *name_label = new QLabel(item.name, row);
			name_label->setObjectName(QStringLiteral("rowName"));
			auto *desc_label = new QLabel(item.desc, row);
			desc_label->setObjectName(QStringLiteral("rowDesc"));
			desc_label->setWordWrap(true);
			text_col->addWidget(name_label);
			text_col->addWidget(desc_label);
			row_layout->addLayout(text_col, 1);
			auto *tag = new QLabel(item.kind == QStringLiteral("script")
						       ? T("MuteAd.Settings.TagScript", "Script")
						       : T("MuteAd.Settings.TagFilter", "Filter"),
					       row);
			tag->setObjectName(QStringLiteral("tagLabel"));
			row_layout->addWidget(tag);

			const bool installed = IsCatalogItemInstalled(item);
			const bool enabled = installed && IsCatalogItemEnabled(item);
			if (!installed) {
				auto *install = new QPushButton(
					store_busy_key_ == ToStdString(item.id)
						? T("MuteAd.Settings.StoreInstalling", "Installing...")
						: T("MuteAd.Settings.StoreInstall", "Install"),
					row);
				install->setObjectName(QStringLiteral("installButton"));
				install->setCursor(Qt::PointingHandCursor);
				if (store_busy_key_ == ToStdString(item.id))
					install->setEnabled(false);
				const CatalogItem captured = item;
				connect(install, &QPushButton::clicked, this,
					[this, captured] { InstallCatalogItem(captured); });
				row_layout->addWidget(install);
			} else {
				auto *toggle = new ToggleSwitch(row);
				toggle->setChecked(enabled);
				const CatalogItem captured = item;
				connect(toggle, &QAbstractButton::toggled, this, [this, captured](bool checked) {
					if (loading_)
						return;
					SetCatalogItemEnabled(captured, checked);
				});
				row_layout->addWidget(toggle);
				if (item.builtin_key.isEmpty()) {
					auto *remove = new QPushButton(T("MuteAd.Settings.Remove", "Remove"), row);
					remove->setObjectName(QStringLiteral("ghostSmall"));
					remove->setCursor(Qt::PointingHandCursor);
					connect(remove, &QPushButton::clicked, this,
						[this, captured] { RemoveCatalogItem(captured); });
					row_layout->addWidget(remove);
				}
			}
			store_layout_->addWidget(row);
		}
		if (shown == 0) {
			auto *empty = new QLabel(T("MuteAd.Settings.StoreEmpty", "No matching filters."),
						 store_content_);
			empty->setObjectName(QStringLiteral("mutedLabel"));
			empty->setAlignment(Qt::AlignCenter);
			empty->setMinimumHeight(60);
			store_layout_->addWidget(empty);
		}
		store_layout_->addStretch(1);
	}

	void EnsureStoreTab()
	{
		if (!store_tab_opened_) {
			store_tab_opened_ = true;
			LoadOfficialCatalog();
			RefreshStoreList();
			RefreshStoreStatus();
		}
		FilterService::Instance().RequestCatalogRefresh();
	}

	void LoadOfficialCatalog()
	{
		official_items_.clear();
		const std::string cache = FilterService::Instance().CatalogCacheJson();
		if (cache.empty())
			return;
		QJsonParseError outer_error{};
		const QJsonDocument outer = QJsonDocument::fromJson(QByteArray::fromStdString(cache), &outer_error);
		if (outer_error.error != QJsonParseError::NoError || !outer.isObject())
			return;
		const QJsonObject root = outer.object();

		auto add_url = [](QStringList &urls, const QJsonValue &value) {
			if (value.isString()) {
				const QString url = value.toString().trimmed();
				if (url.startsWith(QStringLiteral("https://")) || url.startsWith(QStringLiteral("http://")))
					if (!urls.contains(url))
						urls << url;
			} else if (value.isArray()) {
				const QJsonArray arr = value.toArray();
				for (const QJsonValue &entry : arr) {
					const QString url = entry.toString().trimmed();
					if (url.startsWith(QStringLiteral("https://")) ||
					    url.startsWith(QStringLiteral("http://")))
						if (!urls.contains(url))
							urls << url;
				}
			}
		};
		auto overlaps_presets = [this](const QStringList &urls) {
			for (const auto &preset : presets_) {
				for (const QString &url : urls) {
					if (preset.urls.contains(url))
						return true;
				}
			}
			return false;
		};

		const QString uasset_raw = root.value(QStringLiteral("uasset")).toString();
		if (!uasset_raw.isEmpty()) {
			const QJsonDocument doc = QJsonDocument::fromJson(uasset_raw.toUtf8());
			if (doc.isObject()) {
				const QJsonObject object = doc.object();
				for (auto it = object.begin(); it != object.end(); ++it) {
					if (!it.value().isObject())
						continue;
					const QJsonObject entry = it.value().toObject();
					const QString title = entry.value(QStringLiteral("title")).toString().trimmed();
					if (title.isEmpty())
						continue;
					QStringList urls;
					add_url(urls, entry.value(QStringLiteral("contentURL")));
					add_url(urls, entry.value(QStringLiteral("cdnURLs")));
					if (urls.isEmpty() || overlaps_presets(urls))
						continue;
					CatalogItem item;
					item.id = QStringLiteral("ublock:") + it.key();
					item.name = title;
					const QString group = entry.value(QStringLiteral("group")).toString();
					item.desc = group.isEmpty()
						    ? QStringLiteral("uBlock Origin")
						    : QStringLiteral("uBlock Origin · ") + group;
					item.kind = QStringLiteral("filter");
					item.urls = urls;
					item.region = IsRegionalName(title);
					official_items_.push_back(std::move(item));
				}
			}
		}

		const QString adguard_raw = root.value(QStringLiteral("adguard")).toString();
		if (!adguard_raw.isEmpty()) {
			const QJsonDocument doc = QJsonDocument::fromJson(adguard_raw.toUtf8());
			if (doc.isObject()) {
				const QJsonArray filters = doc.object().value(QStringLiteral("filters")).toArray();
				for (const QJsonValue &value : filters) {
					if (!value.isObject())
						continue;
					const QJsonObject entry = value.toObject();
					const QString name = entry.value(QStringLiteral("name")).toString().trimmed();
					QStringList urls;
					add_url(urls, entry.value(QStringLiteral("downloadUrl")));
					if (name.isEmpty() || urls.isEmpty() || overlaps_presets(urls))
						continue;
					CatalogItem item;
					const int filter_id = entry.value(QStringLiteral("filterId")).toInt();
					item.id = QStringLiteral("adguard:") + QString::number(filter_id);
					item.name = name;
					item.desc = entry.value(QStringLiteral("description")).toString().trimmed();
					if (item.desc.isEmpty())
						item.desc = QStringLiteral("AdGuard");
					item.kind = QStringLiteral("filter");
					item.urls = urls;
					item.region =
						!entry.value(QStringLiteral("language")).toString().isEmpty() ||
						IsRegionalName(name + QStringLiteral(" ") + item.desc);
					official_items_.push_back(std::move(item));
				}
			}
		}
		std::sort(official_items_.begin(), official_items_.end(),
		  [](const CatalogItem &a, const CatalogItem &b) {
			  return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
		  });
	}

	StoreFilter *FindStoreEntry(const CatalogItem &item)
	{
		const std::string key = ToStdString(item.id);
		for (auto &entry : working_settings_.store_filters) {
			if (entry.key == key)
				return &entry;
		}
		for (auto &entry : working_settings_.store_filters) {
			if (!entry.installed_url.empty() && item.urls.contains(ToQString(entry.installed_url)))
				return &entry;
			for (const QString &url : item.urls) {
				if (entry.installed_url == ToStdString(url))
					return &entry;
			}
		}
		return nullptr;
	}

	bool IsCatalogItemInstalled(const CatalogItem &item)
	{
		if (!item.builtin_key.isEmpty())
			return true;
		return FindStoreEntry(item) != nullptr;
	}

	bool IsCatalogItemEnabled(const CatalogItem &item)
	{
		if (item.builtin_key == QStringLiteral("variant"))
			return working_settings_.variant_enabled;
		if (item.builtin_key == QStringLiteral("easylist"))
			return working_settings_.easylist;
		if (item.builtin_key == QStringLiteral("easyprivacy"))
			return working_settings_.easyprivacy;
		if (item.builtin_key == QStringLiteral("crackle"))
			return working_settings_.crackle_enabled;
		StoreFilter *entry = FindStoreEntry(item);
		return entry && entry->enabled;
	}

	void SetCatalogItemEnabled(const CatalogItem &item, bool checked)
	{
		if (item.builtin_key == QStringLiteral("variant")) {
			working_settings_.variant_enabled = checked;
			if (checked)
				working_settings_.variant = QStringLiteral("unified").toStdString();
			ApplyWorking();
			return;
		}
		if (item.builtin_key == QStringLiteral("easylist")) {
			working_settings_.easylist = checked;
			ApplyWorking();
			return;
		}
		if (item.builtin_key == QStringLiteral("easyprivacy")) {
			working_settings_.easyprivacy = checked;
			ApplyWorking();
			return;
		}
		if (item.builtin_key == QStringLiteral("crackle")) {
			working_settings_.crackle_enabled = checked;
			ApplyWorking();
			return;
		}
		if (StoreFilter *entry = FindStoreEntry(item)) {
			entry->enabled = checked;
			ApplyWorking();
		}
	}

	void InstallCatalogItem(const CatalogItem &item)
	{
		if (item.builtin_key == QStringLiteral("variant")) {
			working_settings_.variant = QStringLiteral("unified").toStdString();
			working_settings_.variant_enabled = true;
			ApplyWorking();
			return;
		}
		if (item.builtin_key == QStringLiteral("easylist")) {
			working_settings_.easylist = true;
			ApplyWorking();
			return;
		}
		if (item.builtin_key == QStringLiteral("easyprivacy")) {
			working_settings_.easyprivacy = true;
			ApplyWorking();
			return;
		}
		if (item.builtin_key == QStringLiteral("crackle")) {
			working_settings_.crackle_enabled = true;
			ApplyWorking();
			return;
		}
		StoreFilter entry;
		entry.key = ToStdString(item.id);
		entry.name = ToStdString(item.name);
		entry.description = ToStdString(item.desc);
		entry.kind = item.kind == QStringLiteral("script") ? "script" : "filter";
		for (const QString &url : item.urls)
			entry.urls.push_back(ToStdString(url));
		entry.enabled = true;
		FilterService::Instance().RequestInstallStoreFilter(entry);
		store_busy_key_ = entry.key;
		store_status_->setText(T("MuteAd.Settings.StoreInstalling", "Installing..."));
		store_status_->setVisible(true);
		RefreshStoreList();
	}

	void RemoveCatalogItem(const CatalogItem &item)
	{
		StoreFilter *entry = FindStoreEntry(item);
		if (!entry)
			return;
		const std::string key = entry->key;
		RemoveStoreFilter(key);
	}

	void RefreshStoreStatus()
	{
		if (!store_status_)
			return;
		const std::string json = FilterService::Instance().StoreInstallStatusJson();
		bool busy = false;
		bool ok = false;
		std::string key;
		std::string message;
		uint64_t serial = 0;
		ExtractJsonBool(json, "busy", busy);
		ExtractJsonBool(json, "ok", ok);
		ExtractJsonStringField(json, "key", key);
		ExtractJsonStringField(json, "message", message);
		ExtractJsonU64(json, "serial", serial);
		if (serial == last_store_serial_) {
			if (!busy && !store_busy_key_.empty() && store_busy_key_ != key) {
				store_busy_key_.clear();
				RefreshStoreList();
			}
			return;
		}
		last_store_serial_ = serial;
		if (busy) {
			store_busy_key_ = key;
			store_status_->setText(T("MuteAd.Settings.StoreInstalling", "Installing..."));
			store_status_->setVisible(true);
			RefreshStoreList();
			return;
		}
		store_busy_key_.clear();
		if (ok) {
			working_settings_ = FilterService::Instance().Settings();
			store_status_->setText(T("MuteAd.Settings.StoreInstallDone",
						 "Installed. It is active right away."));
			store_status_->setVisible(true);
			RefreshInstalledList();
			RefreshExternalList();
			RefreshFilterCounts();
			RefreshStatus();
		} else {
			store_status_->setText(T("MuteAd.Settings.StoreUnavailable", "Temporarily unavailable"));
			store_status_->setVisible(true);
		}
		if (stack_->currentIndex() == 1)
			RefreshStoreList();
		else
			RefreshStoreList();
	}

	void AddExternalFilter()
	{
		const std::string url = TrimCopy(ToStdString(external_input_->text()));
		if (!IsHttpOrHttpsUrl(url)) {
			external_status_->setText(T("MuteAd.Settings.ExternalInvalid",
						    "Enter an address starting with http:// or https://."));
			external_status_->setVisible(true);
			return;
		}
		if (std::find(working_settings_.custom_urls.begin(), working_settings_.custom_urls.end(), url) !=
		    working_settings_.custom_urls.end()) {
			external_status_->setText(
				T("MuteAd.Settings.ExternalDuplicate", "That filter address is already added."));
			external_status_->setVisible(true);
			return;
		}
		working_settings_.custom_urls.push_back(url);
		{
			auto &off = working_settings_.disabled_custom_urls;
			off.erase(std::remove(off.begin(), off.end(), url), off.end());
		}
		external_input_->clear();
		external_status_->clear();
		external_status_->setVisible(false);
		ApplyWorking();
	}

	void RemoveCustomUrl(const std::string &url)
	{
		FilterService::Instance().ForgetList(url);
		auto &urls = working_settings_.custom_urls;
		urls.erase(std::remove(urls.begin(), urls.end(), url), urls.end());
		auto &off = working_settings_.disabled_custom_urls;
		off.erase(std::remove(off.begin(), off.end(), url), off.end());
		ApplyWorking();
	}

	void RemoveStoreFilter(const std::string &key)
	{
		auto &entries = working_settings_.store_filters;
		for (auto it = entries.begin(); it != entries.end(); ++it) {
			if (it->key != key)
				continue;
			if (!it->installed_url.empty())
				FilterService::Instance().ForgetList(it->installed_url);
			entries.erase(it);
			break;
		}
		ApplyWorking();
	}

	void ApplyWorking()
	{
		FilterService::Instance().ApplySettings(working_settings_);
		WebViewRuntime::Instance().RefreshAllFilters();
		working_settings_ = FilterService::Instance().Settings();
		if (variant_)
			variant_->setEnabled(working_settings_.variant_enabled);
		RefreshInstalledList();
		RefreshExternalList();
		RefreshFilterCounts();
		RefreshStatus();
		if (store_tab_opened_)
			RefreshStoreList();
	}

	void LoadFromSettings()
	{
		loading_ = true;
		working_settings_ = FilterService::Instance().Settings();
		const QString variant = ToQString(working_settings_.variant);
		int index = variant_->findData(variant);
		if (index < 0)
			index = 0;
		variant_->setCurrentIndex(index);
		variant_->setEnabled(working_settings_.variant_enabled);
		crackle_->setChecked(working_settings_.crackle_enabled);
		popup_->setChecked(working_settings_.popup_block);
		cosmetic_->setChecked(working_settings_.cosmetic);
		external_status_->clear();
		external_status_->setVisible(false);
		custom_rules_->setPlainText(ToQString(JoinLines(working_settings_.custom_rules)));
		whitelist_->setPlainText(ToQString(JoinLines(working_settings_.whitelist)));
		RefreshExternalList();
		RefreshInstalledList();
		RefreshFilterCounts();
		RefreshStatus();
		loading_ = false;
		const std::string status_json = FilterService::Instance().StoreInstallStatusJson();
		uint64_t serial = 0;
		ExtractJsonU64(status_json, "serial", serial);
		last_store_serial_ = serial;
		bool busy = false;
		ExtractJsonStringField(status_json, "key", store_busy_key_);
		ExtractJsonBool(status_json, "busy", busy);
		if (!busy)
			store_busy_key_.clear();
	}

	void Save()
	{
		const std::string pending = TrimCopy(ToStdString(external_input_->text()));
		if (!pending.empty())
			AddExternalFilter();
		GlobalFilterSettings next = working_settings_;
		next.variant = ToStdString(variant_->currentData().toString());
		next.crackle_enabled = crackle_->isChecked();
		next.popup_block = popup_->isChecked();
		next.cosmetic = cosmetic_->isChecked();
		next.custom_rules = SplitNonEmptyLines(custom_rules_->toPlainText());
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
		save_status_->setText(
			T("MuteAd.Settings.Saved", "Saved. All open MuteAd sources were updated immediately."));
		save_status_->setVisible(true);
	}

	void UpdateNow()
	{
		FilterService::Instance().UpdateNow();
		update_status_->setText(T("MuteAd.Settings.Updating", "Updating filters..."));
	}

	void OpenFolder()
	{
		std::string dir = FilterService::Instance().ConfigDir();
		if (dir.empty())
			dir = WideToUtf8(LocalAppDataMuteAd(L""));
		if (dir.empty()) {
			save_status_->setText(T("MuteAd.Settings.FolderUnavailable", "Folder path is not available."));
			save_status_->setVisible(true);
			return;
		}
		const std::wstring wide = Utf8ToWide(dir);
		ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	}

	void ClearStats()
	{
		const auto answer = QMessageBox::question(
			this, T("MuteAd.Settings.ClearStats", "Clear stats"),
			T("MuteAd.Settings.ClearStatsConfirm", "Clear all blocking statistics?"),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
		if (answer != QMessageBox::Yes)
			return;
		FilterService::Instance().ClearBlockStats();
		RefreshStats();
	}

	void RefreshStatus()
	{
		if (update_status_)
			update_status_->setText(ToQString(FilterService::Instance().LastUpdateSummary()));
	}

	void RefreshFilterCounts()
	{
		if (stats_active_number_)
			stats_active_number_->setText(QString::number(CountActiveFilters(working_settings_)));
	}

	void RefreshStats()
	{
		if (!stats_total_number_)
			return;
		const std::string json = FilterService::Instance().BlockStatsJson();
		uint64_t total = 0;
		uint64_t today = 0;
		ExtractJsonU64(json, "total", total);
		ExtractJsonU64(json, "today", today);
		stats_total_number_->setText(QString::number(static_cast<qulonglong>(total)));
		stats_today_number_->setText(QString::number(static_cast<qulonglong>(today)));
		RefreshFilterCounts();

		const auto top = ExtractTopDomains(json);
		std::string signature;
		for (const auto &entry : top) {
			signature += entry.first;
			signature += ":";
			signature += std::to_string(entry.second);
			signature += ";";
		}
		if (signature == last_stats_signature_)
			return;
		last_stats_signature_ = signature;
		ClearLayout(stats_rows_layout_);
		QWidget *container = stats_rows_layout_->parentWidget();
		if (top.empty()) {
			auto *empty = new QLabel(
				T("MuteAd.Settings.Stats.EmptyTop", "No blocking history yet."), container);
			empty->setObjectName(QStringLiteral("mutedLabel"));
			empty->setAlignment(Qt::AlignCenter);
			empty->setMinimumHeight(60);
			stats_rows_layout_->addWidget(empty);
			stats_rows_layout_->addStretch(1);
			return;
		}
		uint64_t max_count = 1;
		for (const auto &entry : top)
			max_count = std::max(max_count, entry.second);
		for (size_t i = 0; i < top.size(); ++i) {
			auto *row = new QWidget(container);
			auto *row_layout = new QHBoxLayout(row);
			row_layout->setContentsMargins(0, 0, 0, 0);
			row_layout->setSpacing(10);
			row->setMinimumHeight(24);
			auto *rank = new QLabel(QString::number(static_cast<int>(i) + 1), row);
			rank->setObjectName(QStringLiteral("mutedLabel"));
			rank->setFixedWidth(18);
			rank->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
			const QString full_domain = ToQString(top[i].first);
			auto *site = new QLabel(row);
			site->setFixedWidth(200);
			site->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
			site->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
			site->setText(QFontMetrics(site->font())
					      .elidedText(full_domain, Qt::ElideMiddle, 196));
			site->setToolTip(full_domain);
			auto *bar = new QProgressBar(row);
			bar->setObjectName(QStringLiteral("bar"));
			bar->setTextVisible(false);
			bar->setFixedHeight(6);
			bar->setRange(0, static_cast<int>(std::min<uint64_t>(max_count, 1000000)));
			bar->setValue(static_cast<int>(std::min<uint64_t>(top[i].second, 1000000)));
			bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
			auto *count = new QLabel(
				QString::number(static_cast<qulonglong>(top[i].second)), row);
			count->setObjectName(QStringLiteral("mutedLabel"));
			count->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
			count->setFixedWidth(52);
			row_layout->addWidget(rank, 0);
			row_layout->addWidget(site, 0);
			row_layout->addWidget(bar, 1);
			row_layout->addWidget(count, 0);
			stats_rows_layout_->addWidget(row);
		}
		stats_rows_layout_->addStretch(1);
	}

	QButtonGroup *segment_group_ = nullptr;
	QStackedWidget *stack_ = nullptr;
	QWidget *update_banner_host_ = nullptr;
	QLabel *update_title_ = nullptr;
	QLabel *update_subtitle_ = nullptr;
	QPushButton *update_banner_button_ = nullptr;
	QPushButton *update_dismiss_button_ = nullptr;
	QTimer *update_timer_ = nullptr;
	QString update_url_;
	bool banner_dismissed_ = false;
	QComboBox *variant_ = nullptr;
	ToggleSwitch *crackle_ = nullptr;
	ToggleSwitch *popup_ = nullptr;
	ToggleSwitch *cosmetic_ = nullptr;
	QScrollArea *installed_scroll_ = nullptr;
	QWidget *installed_content_ = nullptr;
	QVBoxLayout *installed_layout_ = nullptr;
	QLineEdit *store_search_ = nullptr;
	QButtonGroup *store_chip_group_ = nullptr;
	QString store_chip_ = QStringLiteral("all");
	QLabel *store_status_ = nullptr;
	QScrollArea *store_scroll_ = nullptr;
	QWidget *store_content_ = nullptr;
	QVBoxLayout *store_layout_ = nullptr;
	QLineEdit *external_input_ = nullptr;
	QPushButton *external_add_button_ = nullptr;
	QLabel *external_status_ = nullptr;
	QWidget *external_rows_host_ = nullptr;
	QVBoxLayout *external_rows_layout_ = nullptr;
	QPlainTextEdit *custom_rules_ = nullptr;
	QPlainTextEdit *whitelist_ = nullptr;
	QPushButton *clear_browser_data_button_ = nullptr;
	QLabel *stats_total_number_ = nullptr;
	QLabel *stats_today_number_ = nullptr;
	QLabel *stats_active_number_ = nullptr;
	QVBoxLayout *stats_rows_layout_ = nullptr;
	QPushButton *clear_stats_button_ = nullptr;
	QLabel *update_status_ = nullptr;
	QLabel *save_status_ = nullptr;
	QPushButton *update_button_ = nullptr;
	QPushButton *open_folder_button_ = nullptr;
	QPushButton *save_button_ = nullptr;
	QPushButton *close_button_ = nullptr;
	bool loading_ = true;
	bool store_tab_opened_ = false;
	GlobalFilterSettings working_settings_;
	std::vector<CatalogItem> presets_;
	std::vector<CatalogItem> official_items_;
	uint64_t last_catalog_serial_ = 0;
	uint64_t last_store_serial_ = 0;
	std::string store_busy_key_;
	std::string last_stats_signature_;
};

} // namespace

void SetToolsMenuUpdateHint(std::function<void(bool available)> callback)
{
	std::lock_guard<std::mutex> lock(g_tools_menu_mutex);
	g_tools_menu_update_callback = std::move(callback);
}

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
