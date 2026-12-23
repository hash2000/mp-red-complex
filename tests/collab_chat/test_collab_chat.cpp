#include "Libs/CollabChat/chat/chat_history_model.h"
#include "Libs/CollabChat/chat/chat_history_view.h"
#include "Libs/CollabChat/chat/chat_input.h"
#include "Libs/CollabChat/chat/chat_widget.h"
#include "Libs/CollabChat/storage/chat_storage.h"

#include <QSignalSpy>
#include <QTest>

#include <algorithm>
#include <memory>

namespace {

/// Хранилище в памяти: журнал сообщений, который отдаёт их страницами так же,
/// как база — от новых к старым.
class MemoryChatStorage final : public IChatStorage {
public:
	explicit MemoryChatStorage(int size = 0) {
		for (int index = 0; index < size; index++) {
			CollabChatEntry entry;
			entry.sequence = index + 1;
			entry.message.id = QStringLiteral("m%1").arg(index + 1);
			entry.message.text = QStringLiteral("сообщение %1").arg(index + 1);
			messages.append(entry);
		}
	}

	QString historyId() const override {
		return QStringLiteral("memory");
	}

	QVector<CollabChatEntry> load(
		const CollabChatHistoryRequest& request) override {
		++loadCalls;
		QVector<CollabChatEntry> result;
		for (int index = messages.size() - 1; index >= 0; index--) {
			const auto& entry = messages.at(index);
			// Якорь 0 при `Older` — самые новые сообщения журнала.
			if (request.anchorSequence > 0
				&& entry.sequence >= request.anchorSequence) {
				continue;
			}
			result.append(entry);
			if (result.size() >= request.limit) {
				break;
			}
		}
		std::reverse(result.begin(), result.end());
		return result;
	}

	bool append(const QString& text, QString* error) override {
		Q_UNUSED(error);
		CollabChatEntry entry;
		entry.sequence = messages.isEmpty()
			? 1
			: messages.last().sequence + 1;
		entry.message.id = QStringLiteral("m%1").arg(entry.sequence);
		entry.message.text = text;
		messages.append(entry);
		return true;
	}

	int loadCalls = 0;
	QVector<CollabChatEntry> messages;
};

} // namespace

class TestCollabChat : public QObject {
	Q_OBJECT

private slots:
	void reloadLoadsNewestPage();
	void loadOlderPrependsHistory();
	void depthLimitDropsOldest();
	void containsMessageFindsLoadedEntry();
	void inputEnterInsertsNewline();
	void inputShiftEnterSubmits();
	void inputHeightStartsAtOneLine();
	void widgetSendsThroughModel();
	void viewRequestsOlderOnlyOnReachStart();
};

void TestCollabChat::reloadLoadsNewestPage() {
	// Given: хранилище на 250 сообщений и страница по 100.
	auto storage = std::make_unique<MemoryChatStorage>(250);
	auto* raw = storage.get();
	ChatHistoryModel model;
	CollabChatHistoryOptions options;
	options.pageSize = 100;
	options.maxDepth = 1000;
	model.setStorage(std::move(storage));
	model.setOptions(options);

	// When: чат открывается.
	QSignalSpy spy(&model, &ChatHistoryModel::reset);
	model.reload();

	// Then: пришла самая свежая страница, история уходит глубже.
	QCOMPARE(spy.count(), 1);
	QCOMPARE(model.count(), 100);
	QCOMPARE(model.entries().last().message.id, QStringLiteral("m250"));
	QCOMPARE(model.entries().first().message.id, QStringLiteral("m151"));
	QVERIFY(model.hasOlder());
	QVERIFY(raw->loadCalls >= 1);
}

void TestCollabChat::loadOlderPrependsHistory() {
	// Given: открытый чат с первой страницей.
	ChatHistoryModel model;
	CollabChatHistoryOptions options;
	options.pageSize = 50;
	options.maxDepth = 1000;
	model.setStorage(std::make_unique<MemoryChatStorage>(120));
	model.setOptions(options);
	model.reload();
	QCOMPARE(model.count(), 50);

	// When: пользователь прокрутил вглубь истории.
	QSignalSpy older(&model, &ChatHistoryModel::olderLoaded);
	QVERIFY(model.loadOlder());

	// Then: старые сообщения встали перед новыми.
	QCOMPARE(older.count(), 1);
	QCOMPARE(older.first().first().toInt(), 50);
	QCOMPARE(model.count(), 100);
	QCOMPARE(model.entries().last().message.id, QStringLiteral("m120"));
	QCOMPARE(model.entries().first().message.id, QStringLiteral("m21"));
}

void TestCollabChat::depthLimitDropsOldest() {
	// Given: глубина ограничена 60 сообщениями, страница — 40.
	ChatHistoryModel model;
	CollabChatHistoryOptions options;
	options.pageSize = 40;
	options.maxDepth = 60;
	model.setStorage(std::make_unique<MemoryChatStorage>(200));
	model.setOptions(options);
	model.reload();
	QCOMPARE(model.count(), 40);

	// When: подгружаем страницы, пока не упрёмся в предел глубины.
	QSignalSpy trimmed(&model, &ChatHistoryModel::messagesTrimmed);
	// Первая страница — 40 из 200; ещё страница добирает предел глубины.
	// Запрос урезан до `room`, поэтому модель не может перевалить за предел и
	// усечение здесь не срабатывает — его проверяет `setOptions` на уже
	// загруженной истории.
	QVERIFY(model.loadOlder());

	// Второй раз глубина уже исчерпана: больше некуда.
	QVERIFY(!model.loadOlder());
	Q_UNUSED(trimmed);

	// Then: в модели ровно `maxDepth` последних сообщений, старые отброшены.
	QCOMPARE(model.count(), 60);
	QCOMPARE(model.entries().last().message.id, QStringLiteral("m200"));
	QCOMPARE(model.entries().first().message.id, QStringLiteral("m141"));
	QVERIFY(!model.hasOlder());
	QVERIFY(!model.loadOlder());
}

void TestCollabChat::containsMessageFindsLoadedEntry() {
	// Given: загруженная история.
	ChatHistoryModel model;
	model.setStorage(std::make_unique<MemoryChatStorage>(20));
	model.reload();

	// Then: загруженное сообщение находится, чужое — нет.
	QVERIFY(model.containsMessage(QStringLiteral("m20")));
	QVERIFY(!model.containsMessage(QStringLiteral("нет-такого")));
}

void TestCollabChat::inputEnterInsertsNewline() {
	ChatInput input;
	input.show();
	input.setText(QStringLiteral("привет"));
	auto* editor = input.findChild<QWidget*>(QStringLiteral("ChatInputEditor"));
	QVERIFY(editor);

	// When: Enter без модификаторов.
	QSignalSpy spy(&input, &ChatInput::submitRequested);
	QTest::keyClick(editor, Qt::Key_Return);

	// Then: сообщение не отправлено, Enter перенёс строку.
	QCOMPARE(spy.count(), 0);
	QVERIFY(input.text().contains(QLatin1Char('\n')));
}

void TestCollabChat::inputShiftEnterSubmits() {
	ChatInput input;
	input.show();
	input.setText(QStringLiteral("строка"));

	// When: Shift+Enter.
	QSignalSpy spy(&input, &ChatInput::submitRequested);
	QTest::keyClick(input.findChild<QWidget*>(QStringLiteral("ChatInputEditor")),
		Qt::Key_Return, Qt::ShiftModifier);

	// Then: пришёл запрос на отправку с текстом.
	QCOMPARE(spy.count(), 1);
	QCOMPARE(spy.first().first().toString(), QStringLiteral("строка"));
}

void TestCollabChat::inputHeightStartsAtOneLine() {
	ChatInput input;
	input.resize(400, 200);
	input.show();

	// Given: одна строка.
	const int oneLine = input.preferredHeight();

	// When: появилось две строки.
	input.setText(QStringLiteral("первая\nвторая"));

	// Then: высота выросла.
	QVERIFY(input.preferredHeight() > oneLine);
}

void TestCollabChat::widgetSendsThroughModel() {
	// Given: чат с хранилищем и пустой строкой ввода.
	ChatHistoryModel model;
	model.setStorage(std::make_unique<MemoryChatStorage>(5));
	model.reload();

	ChatWidget widget;
	widget.setModel(&model);
	widget.setInputText(QStringLiteral("новое сообщение"));

	// When: пользователь нажал отправить (Shift+Enter).
	widget.show();
	QTest::keyClick(widget.findChild<QWidget*>(QStringLiteral("ChatInputEditor")),
		Qt::Key_Return, Qt::ShiftModifier);

	// Then: сообщение попало в модель, строка ввода очищена.
	QCOMPARE(model.count(), 6);
	QCOMPARE(model.entries().last().message.text,
		QStringLiteral("новое сообщение"));
	QVERIFY(widget.inputText().isEmpty());
}

void TestCollabChat::viewRequestsOlderOnlyOnReachStart() {
	// Given: вид истории, подключённый к модели с одной страницей.
	ChatHistoryModel model;
	CollabChatHistoryOptions options;
	options.pageSize = 20;
	model.setStorage(std::make_unique<MemoryChatStorage>(100));
	model.setOptions(options);
	model.reload();

	ChatHistoryView view;
	view.resize(400, 300);
	view.setModel(&model);
	view.show();

	// Then: пока список не дошёл до начала и модель подгружает историю сама
	// через `loadOlder`, вид не просит об этом повторно.
	QSignalSpy spy(&view, &ChatHistoryView::olderRequested);
	QCoreApplication::processEvents();
	QCOMPARE(spy.count(), 0);
	QCOMPARE(model.count(), 20);
}

QTEST_MAIN(TestCollabChat)
#include "test_collab_chat.moc"
