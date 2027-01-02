#include "Content/TextEditorModule/documents/text_document_options.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"

namespace {

QVariant optionValue(const std::shared_ptr<CommandContext>& context,
	const char* name, const QVariant& fallback) {
	if (!context) {
		return fallback;
	}

	// В режиме Lazy документ видит переменные глобального контекста, если
	// не переопределил их у себя.
	return context->variable(QString::fromLatin1(name), fallback);
}

} // namespace

TextDocumentOptions TextDocumentOptions::fromContext(
	const std::shared_ptr<CommandContext>& context) {
	TextDocumentOptions options;
	options.fontFamily = optionValue(context,
		SystemOptions::kDocumentsTextFontFamily, QString()).toString();
	options.fontSize = qMax(0, optionValue(context,
		SystemOptions::kDocumentsTextFontSize, 0).toInt());
	options.wordWrap = optionValue(context,
		SystemOptions::kDocumentsTextWordWrap, false).toBool();
	options.readingMode = optionValue(context,
		SystemOptions::kDocumentsTextReadingMode, false).toBool();
	options.folding = optionValue(context,
		SystemOptions::kDocumentsTextFolding, true).toBool();
	options.nestedFolding = optionValue(context,
		SystemOptions::kDocumentsTextNestedFolding, true).toBool();
	options.embeddedFolding = optionValue(context,
		SystemOptions::kDocumentsTextEmbeddedFolding, true).toBool();
	options.blockHighlight = optionValue(context,
		SystemOptions::kDocumentsTextBlockHighlight, true).toBool();
	options.encoding = optionValue(context,
		SystemOptions::kDocumentsTextEncoding,
		QString::fromLatin1(SystemOptions::kDocumentsTextEncodingDefault)).toString();
	options.bufferLimitMb = qMax(0, optionValue(context,
		SystemOptions::kDocumentsTextBufferLimit,
		SystemOptions::kDocumentsTextBufferLimitDefaultMb).toInt());
	options.tabSpaces = qMax(1, optionValue(context,
		SystemOptions::kDocumentsTextTabSpaces,
		SystemOptions::kDocumentsTextTabSpacesDefault).toInt());
	options.tabEdit = Extensions::TextEdit::tabModeFromString(optionValue(context,
		SystemOptions::kDocumentsTextTabEdit,
		QString::fromLatin1(SystemOptions::kDocumentsTextTabModeSpaces)).toString());
	options.tabSave = Extensions::TextEdit::tabModeFromString(optionValue(context,
		SystemOptions::kDocumentsTextTabSave,
		QString::fromLatin1(SystemOptions::kDocumentsTextTabModeSpaces)).toString());
	options.navigation = optionValue(context,
		SystemOptions::kDocumentsTextNavigation,
		QString::fromLatin1(SystemOptions::kDocumentsTextNavigationDefault)).toString();
	return options;
}
