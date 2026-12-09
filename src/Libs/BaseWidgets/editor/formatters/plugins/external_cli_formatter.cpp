#include "Libs/BaseWidgets/editor/formatters/plugins/external_cli_formatter.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"

#include <QDebug>
#include <QFileInfo>
#include <QProcess>

namespace {

/// Первая попытка: программа запускается напрямую, PATH разрешает сам запуск.
constexpr int kDirectAttempt = 0;

#if defined(Q_OS_WIN)
/// Попытка запуска через командную строку.
constexpr int kCommandLineAttempt = 1;

/// CreateProcess не умеет запускать пакетные файлы и не учитывает PATHEXT,
/// поэтому `prettier` из PATH, установленный npm, — это `prettier.cmd`,
/// который запускается только командной строкой, как это делает консоль.
bool needsCommandLine(const QString& program) {
	const QString suffix = QFileInfo(program).suffix().toLower();
	if (suffix == QLatin1String("cmd") || suffix == QLatin1String("bat")) {
		return true;
	}

	// Имя без разделителей каталогов — программа из PATH: она может оказаться
	// пакетным файлом.
	return !program.contains(QLatin1Char('/'))
		&& !program.contains(QLatin1Char('\\'));
}

/// Аргумент командной строки cmd.exe: пробелы и пустое значение — в кавычках.
QString quoteForCommandLine(const QString& argument) {
	if (!argument.isEmpty()
		&& !argument.contains(QLatin1Char(' '))
		&& !argument.contains(QLatin1Char('\t'))
		&& !argument.contains(QLatin1Char('"'))) {
		return argument;
	}

	return QLatin1Char('"') + argument + QLatin1Char('"');
}

/// Команда так, как её набрали бы в консоли.
QString commandLine(const QString& program, const QStringList& arguments) {
	QStringList parts;
	parts << quoteForCommandLine(program);
	for (const auto& argument : arguments) {
		parts << quoteForCommandLine(argument);
	}

	return parts.join(QLatin1Char(' '));
}

QString commandInterpreter() {
	const QString shell = qEnvironmentVariable("ComSpec");
	return shell.isEmpty() ? QStringLiteral("cmd.exe") : shell;
}
#endif

} // namespace

class ExternalCliFormatterPlugin::Private {
public:
	Private(ExternalCliFormatterPlugin* parent) : q(parent) {}
	ExternalCliFormatterPlugin* q;

	QProcess* process = nullptr;
	QString formatterProgram;
	QString mimeType;
	QStringList leadingArguments;
	QMap<QString, QString> arguments;

	/// Текст, который отправляется форматтеру: он нужен ещё раз, если первая
	/// попытка запуска не удалась.
	QString text;
	/// Номер испробованной попытки запуска.
	int attempt = kDirectAttempt;
};

ExternalCliFormatterPlugin::ExternalCliFormatterPlugin(
	const QString& mimeType,
	const QString& formatterProgram,
	const QMap<QString, QString>& arguments,
	const QStringList& leadingArguments)
	: d(std::make_unique<Private>(this)) {
	d->arguments = arguments;
	d->leadingArguments = leadingArguments;
	d->formatterProgram = formatterProgram;
	d->mimeType = mimeType;
}

ExternalCliFormatterPlugin::~ExternalCliFormatterPlugin() {
	stop();
}

QString ExternalCliFormatterPlugin::mimeType() const {
	return d->mimeType;
}

void ExternalCliFormatterPlugin::formatAsync(const QString& text) {
	stop();

	d->text = text;
	d->attempt = kDirectAttempt;
	startAttempt();
}

bool ExternalCliFormatterPlugin::canRetry() const {
#if defined(Q_OS_WIN)
	return d->attempt == kDirectAttempt && needsCommandLine(d->formatterProgram);
#else
	return false;
#endif
}

void ExternalCliFormatterPlugin::startAttempt() {
	d->process = new QProcess(this);
	QProcess* process = d->process;

	connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
		if (d->process != process) {
			return;
		}

		if (error == QProcess::FailedToStart && canRetry()) {
			// Программа не запустилась напрямую (например, это пакетный файл
			// из PATH): пробуем следующий способ, о неудаче не сообщаем.
			d->process = nullptr;
			d->attempt++;
			process->disconnect(this);
			process->deleteLater();
			startAttempt();
			return;
		}

		QStringList message;
		message << tr("Не удалось запустить программу форматирования.");

		switch (error) {
		case QProcess::FailedToStart:
			message << tr("Программа не найдена или не может быть запущена.");
			break;
		case QProcess::Crashed: message << tr("Программа завершилась аварийно."); break;
		case QProcess::Timedout: message << tr("Истекло время ожидания."); break;
		case QProcess::WriteError: message << tr("Ошибка записи в программу."); break;
		case QProcess::ReadError: message << tr("Ошибка чтения из программы."); break;
		default: message << tr("Неизвестная ошибка."); break;
		}

		message << process->errorString();
		message << tr("Команда: %1").arg(d->formatterProgram);
		if (error == QProcess::FailedToStart) {
			message << tr("Установите prettier (например, npm install -g prettier) "
				"или укажите путь к нему в переменных "
				"Resources.Tools.Formatter.Executable/Script.");
		}

		const QString errorMessage = message.join(QLatin1Char(' '));
		qWarning() << d->mimeType << errorMessage;

		d->text.clear();
		emit formattingFailed(errorMessage);
	});

	connect(process, &QProcess::finished, this,
		[this, process](int exitCode, QProcess::ExitStatus status) {
			// Процесс мог быть остановлен (stop()) и уже не быть текущим.
			if (d->process != process) {
				return;
			}

			d->process = nullptr;

			if (status == QProcess::NormalExit && exitCode == 0) {
				emit formattingFinished(QString::fromUtf8(process->readAllStandardOutput()));
			}
			else {
				// Поток ошибок читается только здесь: сообщение cmd.exe
				// «не является внутренней или внешней командой» и разбор
				// ошибок prettier приходят именно в него.
				QString error = QString::fromUtf8(process->readAllStandardError()).trimmed();
				if (error.isEmpty()) {
					error = tr("Программа форматирования завершилась с кодом %1: %2")
						.arg(exitCode).arg(d->formatterProgram);
				}
				emit formattingFailed(error);
			}

			process->deleteLater();
		});

	// Текст отправляется сразу после успешного запуска: дальше копия нужна
	// только ради повтора запуска, которого уже не будет.
	connect(process, &QProcess::started, this, [this, process]() {
		if (d->process != process) {
			return;
		}

		process->write(d->text.toUtf8());
		process->closeWriteChannel();
		d->text.clear();
	});

	QString program = d->formatterProgram;
	QStringList argsList = d->leadingArguments;
	for (auto it = d->arguments.begin(); it != d->arguments.end(); it++) {
		argsList << it.key();
		argsList << it.value();
	}

#if defined(Q_OS_WIN)
	if (d->attempt == kCommandLineAttempt) {
		// Повторяем запуск так, как команду выполняет консоль: строку
		// разбирает cmd.exe. /d отключает автозапуск из реестра, /s снимает
		// внешние кавычки, /c выполняет команду.
		process->setNativeArguments(QStringLiteral("/d /s /c \"")
			+ commandLine(program, argsList) + QLatin1Char('"'));
		program = commandInterpreter();
		argsList.clear();
	}
#endif

	// Устанавливаем переменные окружения (отключить цвета)
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.insert("NO_COLOR", "1");
	env.insert("FORCE_COLOR", "0");
	process->setProcessEnvironment(env);

	process->start(program, argsList);
}

void ExternalCliFormatterPlugin::stop() {
	d->text.clear();

	if (!d->process) {
		return;
	}

	// Отключаем сигналы до kill(): finished придёт асинхронно, когда
	// указатель на процесс уже сброшен.
	QProcess* process = d->process;
	d->process = nullptr;
	process->disconnect(this);
	process->kill();
	process->deleteLater();
}
